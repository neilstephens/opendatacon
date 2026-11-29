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
#include "../ThreadPool.h"
#include <opendatacon/Transform.h>
#include <opendatacon/Platform.h>
#include <catch.hpp>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

TEST_CASE("LuaTransform UI snapshot")
{
	ThreadPool pool(1); // Queries must work when they occupy the only I/O worker.
	const auto file = std::filesystem::temp_directory_path() /
	                  ("odc_tx_state_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".lua");
	struct FileGuard { std::filesystem::path path; ~FileGuard() { std::error_code ec; std::filesystem::remove(path,ec); } } guard{file};
	std::ofstream(file) << R"lua(
local count = 0
local shared = { value = 5 }
function GetCurrentState()
  return {
    count = count,
    nested = { ok = true },
    values = { 1, 2, 3 },
    empty = {},
    nullfield = 'Json::nullValue',
    mixed = { [1] = 'a', name = 'b' },
    func = function() end,
    first = shared,
    second = shared
  }
end
function GetStatistics()
  return { events = count }
end
function Event(event, allow)
  count = count + 1
  allow(event)
end
)lua";
	auto lib = LoadModule(GetLibFileName("LuaTransform"));
	REQUIRE(lib);
	struct LibGuard { module_ptr lib; ~LibGuard() { UnLoadModule(lib); } } lib_guard{lib};
	auto make = reinterpret_cast<odc::Transform*(*)(const std::string&,const Json::Value&)>(LoadSymbol(lib,"new_LuaTransform"));
	auto destroy = reinterpret_cast<void (*)(odc::Transform*)>(LoadSymbol(lib,"delete_LuaTransform"));
	REQUIRE(make);
	REQUIRE(destroy);
	Json::Value params;
	params["LuaFile"] = file.string();
	std::unique_ptr<odc::Transform,decltype(destroy)> tx(make("Snapshot",params),destroy);
	REQUIRE(tx);
	const auto initial = tx->GetCurrentState();
	CHECK(initial["count"] == 0);
	CHECK(initial["nullfield"].isNull());
	CHECK(initial["mixed"]["1"] == "a");
	CHECK(initial["mixed"]["name"] == "b");
	CHECK(initial["func"].asString().find("LUA_TFUNCTION_") == 0);
	CHECK(initial["first"]["value"] == 5);
	CHECK(initial["second"]["value"] == 5);
	CHECK(tx->GetStatistics()["events"] == 0);
	std::atomic<int> completed{0};
	auto allow = std::make_shared<std::function<void(std::shared_ptr<odc::EventInfo>)>>([&](auto){ ++completed; });
	auto send = [&](int i)
			{
				auto event = std::make_shared<odc::EventInfo>(odc::EventType::Analog);
				event->SetPayload<odc::EventType::Analog>(static_cast<double>(i));
				tx->Event(event,allow);
			};
	send(0);
	const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
	while(completed < 1 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();
	REQUIRE(completed == 1);
	CHECK(tx->GetCurrentState()["count"] == 1);
	std::atomic_bool stop_reader{false}, inconsistent{false};
	std::thread reader([&]
		{
			while(!stop_reader)
			{
				auto state = tx->GetCurrentState();
				if(!state.isNull() && (!state["count"].isInt() || !state["nested"]["ok"].asBool() || state["values"].size() != 3))
					inconsistent = true;
			}
		});
	for(int i = 1; i < 100; ++i)
		send(i);
	while(completed < 100 && std::chrono::steady_clock::now() < deadline)
	{
		auto state = tx->ExecuteCommand("CurrentState",{});
		if(!state.isNull())
		{
			CHECK(state["nested"]["ok"].asBool());
			CHECK(state["values"].size() == 3);
			CHECK(state["empty"].isObject());
		}
	}
	stop_reader = true;
	reader.join();
	CHECK_FALSE(inconsistent);
	REQUIRE(completed == 100);
	CHECK(tx->GetCurrentState()["count"] == 100);
	CHECK(tx->GetStatistics()["events"] == 100);
	tx->Disable();
}
