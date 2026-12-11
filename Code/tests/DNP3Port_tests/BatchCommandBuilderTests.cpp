/*	opendatacon
 *
 *	Copyright (c) 2014:
 *
 *		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
 *		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
 *
 *	Licensed under the Apache License, Version 2.0 (the "License");
 *	you may not use this file except in compliance with the License.
 *	You may obtain a copy of the License at
 *
 *		http://www.apache.org/licenses/LICENSE-2.0
 *
 *	Unless required by applicable law or agreed to in writing, software
 *	distributed under the License is distributed on an "AS IS" BASIS,
 *	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *	See the License for the specific language governing permissions and
 *	limitations under the License.
 */
/*
 * BatchCommandBuilderTests.cpp
 *
 *  Created on: 11/12/2026
 *      Author: Neil Stephens <dearknarl@gmail.com>
 *
 * The batch timing (EMA window, count ceiling, stale timer guard) is shared
 * with BatchUpdateBuilder via AdaptiveBatcher and covered by
 * BatchUpdateBuilderTests. These tests cover what's specific to commands:
 * flush triggers for type changes and repeated points, routing results back
 * to each command's callback, and Flush/Cancel/destruction.
 *
 * Most tests seed a hot EMA rate so the batch window is long (MAX_PERIOD_MS),
 * and nothing is sent until a count/type/point trigger, Flush() or the timer.
 */

#include "TestDNP3Helpers.h"
#include "../ThreadPool.h"
#include <opendatacon/asio.h>
#include <opendatacon/IOTypes.h>
#include <catch.hpp>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <variant>
#include <vector>

// The DNP3Port plugin, loaded by other tests in this binary, has its own definitions of these
// classes built against the real opendnp3. Include the mocked versions in an anonymous namespace
namespace
{
#include "../Code/Ports/DNP3Port/BatchCommandBuilder.h"
}

using namespace std::chrono_literals;
using odc::CommandStatus;
using opendnp3::CommandPointResult;
using opendnp3::CommandPointState;
using opendnp3::ICommandTaskResult;
using opendnp3::TaskCompletion;

#define SUITE(name) "BatchCommandBuilderTests - " name

namespace
{

struct BatchCommandBuilderTest
{
	static void Sync(const BatchCommandBuilder& bb)
	{
		std::promise<void> p;
		bb.pSyncStrand->post([&p]{ p.set_value(); });
		p.get_future().wait();
	}

	// Hold a high rate so the batch window stays at the max period for the test
	static void SeedRate(BatchCommandBuilder& bb, double rate)
	{
		std::promise<void> p;
		bb.pSyncStrand->post([&bb, &p, rate]
			{
				bb.smoothedArrivalRate = rate;
				bb.instantRate = rate;
				bb.lastArrivalTime = std::chrono::steady_clock::now();
				if(!bb.samplingActive)
				{
					bb.samplingActive = true;
					bb.emaSample();
				}
				p.set_value();
			});
		p.get_future().wait();
	}

	static size_t Pending(const BatchCommandBuilder& bb)
	{
		std::promise<size_t> p;
		bb.pSyncStrand->post([&bb, &p]{ p.set_value(bb.callbacks.size()); });
		return p.get_future().get();
	}
};

constexpr size_t MAX_PERIOD_MS = 2000;
constexpr size_t MAX_COUNT     = 5;
constexpr double EMA_WEIGHT    = 0.1;
constexpr double HOT_RATE      = 1e9;
constexpr auto TIMEOUT         = std::chrono::milliseconds(5000);

struct TestLifecycle
{
	TestLifecycle()  { TestSetup(); }
	~TestLifecycle() { TestTearDown(); }
};

// Records each CommandSet sent, and answers with a configurable result
class MockMaster: public opendnp3::ICommandProcessor
{
public:
	using Responder = std::function<ICommandTaskResult (const opendnp3::CommandSet&)>;

	mutable std::mutex mtx;
	mutable std::condition_variable cv;
	std::vector<std::vector<opendnp3::CommandSet::Header>> sets;
	Responder responder = AllSucceed;

	static ICommandTaskResult AllSucceed(const opendnp3::CommandSet& set)
	{
		std::vector<CommandPointResult> points;
		for(uint32_t h = 0; h < set.headers.size(); h++)
			for(auto idx : set.headers[h].indexes)
				points.emplace_back(h, idx, CommandPointState::SUCCESS, opendnp3::CommandStatus::SUCCESS);
		return ICommandTaskResult(TaskCompletion::SUCCESS, points);
	}

	void DirectOperate(opendnp3::CommandSet&& commands, const opendnp3::CommandResultCallbackT& callback, const opendnp3::TaskConfig&) override
	{
		auto result = responder(commands);
		{
			std::lock_guard lock(mtx);
			sets.push_back(commands.headers);
		}
		callback(result);
		cv.notify_all();
	}

	bool WaitForSets(size_t n) const
	{
		std::unique_lock lock(mtx);
		return cv.wait_for(lock, TIMEOUT, [&]{ return sets.size() >= n; });
	}
	std::vector<std::vector<opendnp3::CommandSet::Header>> Sets() const
	{
		std::lock_guard lock(mtx);
		return sets;
	}
};

// Collects the status reported for each command, keyed by a caller-chosen id
class Results
{
public:
	BatchCommandBuilder::ResultCallback For(int id)
	{
		return [this,id](CommandStatus status)
			 {
				 std::lock_guard lock(mtx);
				 statuses[id] = status;
				 cv.notify_all();
			 };
	}
	bool WaitFor(size_t n)
	{
		std::unique_lock lock(mtx);
		return cv.wait_for(lock, TIMEOUT, [&]{ return statuses.size() >= n; });
	}
	std::optional<CommandStatus> Get(int id)
	{
		std::lock_guard lock(mtx);
		auto it = statuses.find(id);
		if(it == statuses.end()) return std::nullopt;
		return it->second;
	}
	size_t Count()
	{
		std::lock_guard lock(mtx);
		return statuses.size();
	}
private:
	std::mutex mtx;
	std::condition_variable cv;
	std::map<int,CommandStatus> statuses;
};

struct Fixture
{
	std::shared_ptr<MockMaster> master;
	std::shared_ptr<BatchCommandBuilder> bb;
	Results results;

	Fixture(size_t maxCount = MAX_COUNT):
		master(std::make_shared<MockMaster>()),
		bb(std::make_shared<BatchCommandBuilder>(master, MAX_PERIOD_MS, maxCount, EMA_WEIGHT))
	{}
	~Fixture()
	{
		// callbacks refer to results, so make sure they're all done
		bb.reset();
	}

	void Hot() { BatchCommandBuilderTest::SeedRate(*bb, HOT_RATE); }
	void Sync() { BatchCommandBuilderTest::Sync(*bb); }

	void CROB(uint16_t index, int id) { bb->DirectOperate(opendnp3::ControlRelayOutputBlock(), index, results.For(id)); }
	void AO16(uint16_t index, int id) { bb->DirectOperate(opendnp3::AnalogOutputInt16(), index, results.For(id)); }
	void AOF32(uint16_t index, int id) { bb->DirectOperate(opendnp3::AnalogOutputFloat32(), index, results.For(id)); }
};

} // namespace

TEST_CASE(SUITE("ColdSingleCommandSentPromptly"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;

	f.CROB(7, 1);

	REQUIRE(f.master->WaitForSets(1));
	REQUIRE(f.results.WaitFor(1));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 1);
	REQUIRE(sets[0].size() == 1);
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{7});
	CHECK(f.results.Get(1) == CommandStatus::SUCCESS);
}

TEST_CASE(SUITE("BurstSentAsOneCommandSet"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.CROB(2, 2);
	f.CROB(3, 3);
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(3));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 1);
	REQUIRE(sets[0].size() == 1); // one header
	CHECK(std::string(sets[0][0].type) == "CROB");
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{1,2,3});
	for(int id = 1; id <= 3; id++)
		CHECK(f.results.Get(id) == CommandStatus::SUCCESS);
}

TEST_CASE(SUITE("TimerFlushesPartialBatch"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.AO16(1, 1);
	f.AO16(2, 2);

	// No Flush() - the batch window timer has to send it
	REQUIRE(f.results.WaitFor(2));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 1);
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{1,2});
}

TEST_CASE(SUITE("CountCeilingFlushes"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	for(int i = 0; i < int(MAX_COUNT); i++)
		f.CROB(uint16_t(i), i);

	// Ceiling reached - sent without waiting for the window
	REQUIRE(f.master->WaitForSets(1));
	f.Sync();
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 1);
	CHECK(sets[0][0].indexes.size() == MAX_COUNT);
	CHECK(BatchCommandBuilderTest::Pending(*f.bb) == 0);
}

TEST_CASE(SUITE("RepeatedPointFlushesEarly"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.CROB(2, 2);
	f.CROB(1, 3); // same point again - previous batch must go first
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(3));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 2);
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{1,2});
	CHECK(sets[1][0].indexes == std::vector<uint16_t>{1});
}

TEST_CASE(SUITE("TypeChangeFlushes"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.CROB(2, 2);
	f.AO16(3, 3);
	f.AO16(4, 4);
	f.AOF32(5, 5); // analog, but a different object type
	f.CROB(6, 6);
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(6));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 4);
	for(auto& set : sets)
		CHECK(set.size() == 1); // never more than one header
	CHECK(std::string(sets[0][0].type) == "CROB");
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{1,2});
	CHECK(std::string(sets[1][0].type) == "AO16");
	CHECK(sets[1][0].indexes == std::vector<uint16_t>{3,4});
	CHECK(std::string(sets[2][0].type) == "AOF32");
	CHECK(sets[2][0].indexes == std::vector<uint16_t>{5});
	CHECK(std::string(sets[3][0].type) == "CROB");
	CHECK(sets[3][0].indexes == std::vector<uint16_t>{6});
}

TEST_CASE(SUITE("SameIndexDifferentTypeIsTypeChange"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.AO16(1, 2);
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(2));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 2);
	CHECK(std::string(sets[0][0].type) == "CROB");
	CHECK(std::string(sets[1][0].type) == "AO16");
}

TEST_CASE(SUITE("PerPointResultsRouted"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.master->responder = [](const opendnp3::CommandSet&)
				    {
					    return ICommandTaskResult(TaskCompletion::SUCCESS, {
			CommandPointResult(0, 1, CommandPointState::SUCCESS, opendnp3::CommandStatus::SUCCESS),
			CommandPointResult(0, 2, CommandPointState::SUCCESS, opendnp3::CommandStatus::NOT_SUPPORTED),
			CommandPointResult(0, 3, CommandPointState::OPERATE_FAIL, opendnp3::CommandStatus::SUCCESS),
			CommandPointResult(0, 4, CommandPointState::SUCCESS, opendnp3::CommandStatus::TOO_MANY_OPS)
			//no result for index 5
		});
				    };
	f.Hot();

	for(int i = 1; i <= 5; i++)
		f.CROB(uint16_t(i), i);

	REQUIRE(f.results.WaitFor(5));
	CHECK(f.results.Get(1) == CommandStatus::SUCCESS);
	CHECK(f.results.Get(2) == CommandStatus::NOT_SUPPORTED);
	CHECK(f.results.Get(3) == CommandStatus::UNDEFINED);
	CHECK(f.results.Get(4) == CommandStatus::TOO_MANY_OPS);
	CHECK(f.results.Get(5) == CommandStatus::UNDEFINED);
}

TEST_CASE(SUITE("TaskFailureReportedToAll"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.master->responder = [](const opendnp3::CommandSet&)
				    {
					    return ICommandTaskResult(TaskCompletion::FAILURE_RESPONSE_TIMEOUT);
				    };
	f.Hot();

	f.AO16(1, 1);
	f.AO16(2, 2);
	f.AO16(3, 3);
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(3));
	for(int id = 1; id <= 3; id++)
		CHECK(f.results.Get(id) == CommandStatus::TIMEOUT);

	f.master->responder = [](const opendnp3::CommandSet&)
				    {
					    return ICommandTaskResult(TaskCompletion::FAILURE_NO_COMMS);
				    };
	f.AO16(4, 4);
	f.bb->Flush();
	REQUIRE(f.results.WaitFor(4));
	CHECK(f.results.Get(4) == CommandStatus::UNDEFINED);
}

TEST_CASE(SUITE("CancelDropsPending"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.CROB(2, 2);
	f.bb->Cancel();

	REQUIRE(f.results.WaitFor(2));
	CHECK(f.results.Get(1) == CommandStatus::CANCELLED);
	CHECK(f.results.Get(2) == CommandStatus::CANCELLED);
	CHECK(BatchCommandBuilderTest::Pending(*f.bb) == 0);

	// The cancelled batch's timer must not send anything later,
	// and the builder keeps working afterwards
	f.CROB(3, 3);
	f.bb->Flush();
	REQUIRE(f.results.WaitFor(3));
	auto sets = f.master->Sets();
	REQUIRE(sets.size() == 1);
	CHECK(sets[0][0].indexes == std::vector<uint16_t>{3});
}

TEST_CASE(SUITE("DestructionCancelsPending"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.CROB(2, 2);
	f.Sync();
	f.bb.reset();

	CHECK(f.results.Count() == 2);
	CHECK(f.results.Get(1) == CommandStatus::CANCELLED);
	CHECK(f.results.Get(2) == CommandStatus::CANCELLED);
	CHECK(f.master->Sets().empty());
}

TEST_CASE(SUITE("MasterGoneReportsUndefined"))
{
	TestLifecycle lifecycle;
	ThreadPool thread_pool(4);
	Fixture f;
	f.Hot();

	f.CROB(1, 1);
	f.Sync();
	f.master.reset(); // gone with a command pending
	f.CROB(2, 2);     // and one arriving after
	f.bb->Flush();

	REQUIRE(f.results.WaitFor(2));
	CHECK(f.results.Get(1) == CommandStatus::UNDEFINED);
	CHECK(f.results.Get(2) == CommandStatus::UNDEFINED);
}

TEST_CASE(SUITE("MaxCommandsPerFragment"))
{
	// 9 bytes of response and object header overhead, then 2 byte index + object
	CHECK(MaxCommandsPerFragment(2048, CommandObjectSize<opendnp3::ControlRelayOutputBlock>::value) == (2048-9)/13);
	CHECK(MaxCommandsPerFragment(2048, CommandObjectSize<opendnp3::AnalogOutputInt16>::value) == (2048-9)/5);
	CHECK(MaxCommandsPerFragment(249, CommandObjectSize<opendnp3::AnalogOutputDouble64>::value) == 21);
	CHECK(MaxCommandsPerFragment(9, 11) == 0);
	CHECK(MaxCommandsPerFragment(0, 11) == 0);
}
