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
 * PortTranslationTests.cpp
 *
 *  Author: Neil Stephens
 */

#include "../TranslationTestHelpers.h"
#include <opendatacon/PortTranslation.h>
#include <catch.hpp>
#include <atomic>
#include <thread>

using namespace odc;
using namespace odctest;

#define SUITE(name) "PortTranslationTestSuite - " name

namespace
{
const char* const Config = R"json(
{
	"DefaultChannel" : "chan",
	"Codecs" : { "value" : {"Type" : "Template", "Template" : "<PAYLOAD>"}, "key" : {"Type" : "Template", "Template" : "pt/<EVENTTYPE>/<INDEX>"} },
	"DefaultPayloadCodec" : "value",
	"DefaultKeyCodec" : "key",
	"PointTranslationMap" : { "Analog" : [ {"Range" : {"Start" : 1, "Stop" : 3}} ] }
}
)json";

struct Collected
{
	std::mutex Mutex;
	std::vector<TranslationEngine::Message> Messages;
	std::vector<EventsOut> Events;
	std::vector<std::string> Errors;
	PortTranslation::Outputs Outputs(bool messages = true, bool events = true, bool errors = true)
	{
		PortTranslation::Outputs out;
		if(messages)
			out.Messages = [this](TranslationEngine::Message&& m) { std::scoped_lock lck(Mutex); Messages.push_back(std::move(m)); }
		;
		if(events)
			out.Events = [this](EventsOut&& e) { std::scoped_lock lck(Mutex); Events.push_back(std::move(e)); }
		;
		if(errors)
			out.Errors = [this](const std::string& e) { std::scoped_lock lck(Mutex); Errors.push_back(e); }
		;
		return out;
	}
};
}

TEST_CASE(SUITE("There's an engine if there's translation config, and the outputs say which way"))
{
	Collected got;
	CHECK_FALSE(PortTranslation::HasConfig(ParseJSON(R"({"Address" : "x", "OctetStringFormat" : "Hex", "DefaultChannel" : "c"})")));
	CHECK(PortTranslation::Create(ParseJSON(R"({"Address" : "x"})"), got.Outputs()) == nullptr);
	CHECK(PortTranslation::Create(ParseJSON(R"({})"), PortTranslation::Outputs()) == nullptr);
	//config, but nothing to give the results to
	CHECK_THROWS_AS(PortTranslation::Create(ParseJSON(Config), PortTranslation::Outputs()), TranslationError);

	auto forward = PortTranslation::Create(ParseJSON(Config), got.Outputs(true, false));
	REQUIRE(forward);
	CHECK(forward->GetDirection() == PortTranslation::Direction::Forward);
	CHECK(forward->IsMapped(MakeAnalog(2, 1.0, ""), ""));
	CHECK_THROWS_AS(forward->FeedPayload("chan", nullptr, 0, nullptr, 0), TranslationError);

	auto reverse = PortTranslation::Create(ParseJSON(Config), got.Outputs(false, true));
	REQUIRE(reverse);
	CHECK(reverse->GetDirection() == PortTranslation::Direction::Reverse);
	CHECK_THROWS_AS(reverse->Feed(MakeAnalog(2, 1.0, ""), ""), TranslationError);
	CHECK(*forward->Channels().begin() == "chan");

	auto both = PortTranslation::Create(ParseJSON(Config), got.Outputs());
	REQUIRE(both);
	CHECK(both->GetDirection() == PortTranslation::Direction::Both);
}

TEST_CASE(SUITE("Events to messages and back, and the drain"))
{
	auto threads = AcquireIoThreads();
	Collected got;
	auto pt = PortTranslation::Create(ParseJSON(Config), got.Outputs());
	REQUIRE(pt);

	auto cookie = std::make_shared<int>(1);
	DoneWaiter fed;
	pt->Feed(MakeAnalog(2, 12.5, ""), "snd", {}, "", cookie, fed.Callback());
	CHECK(fed.Wait());
	TranslationEngine::Message msg;
	{
		std::scoped_lock lck(got.Mutex);
		REQUIRE(got.Messages.size() == 1);
		msg = got.Messages[0];
	}
	CHECK(msg.Channel == "chan");
	CHECK(Str(msg.Key) == "pt/Analog/2");
	CHECK(Str(msg.Value) == "12.5");
	CHECK(msg.Cookie == cookie);

	DoneWaiter read;
	CHECK(pt->FeedPayload(msg.Channel, msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), "", nullptr, read.Callback()));
	CHECK(read.Wait());
	DoneWaiter drained;
	pt->Drain(drained.Callback());
	CHECK(drained.Wait());
	std::scoped_lock lck(got.Mutex);
	REQUIRE(got.Events.size() == 1);
	REQUIRE(got.Events[0].Items.size() == 1);
	CHECK(got.Events[0].Items[0].Event->GetIndex() == 2);
	CHECK(got.Events[0].Items[0].Event->GetPayload<EventType::Analog>() == 12.5);
}

TEST_CASE(SUITE("With a strand, the outputs are posted to it and stop when closed"))
{
	auto threads = AcquireIoThreads();
	auto ios = asio_service::Get();
	std::shared_ptr<strand_t> strand = ios->make_strand();
	auto tracker = std::make_shared<char>();
	Collected got;
	std::atomic<int> off_strand = 0;
	auto out = got.Outputs();
	auto handler = out.Messages;
	out.Messages = [&,handler](TranslationEngine::Message&& m)
			   {
				   if(!strand->running_in_this_thread())
					   ++off_strand;
				   handler(std::move(m));
			   };
	auto pt = PortTranslation::Create(ParseJSON(Config), out, strand, tracker);
	REQUIRE(pt);

	DoneWaiter fed;
	pt->Feed(MakeAnalog(1, 1.0, ""), "", {}, "", nullptr, fed.Callback());
	CHECK(fed.Wait());
	//the posts are in order: this one is after the output
	std::promise<void> reached;
	strand->post([&]{ reached.set_value(); });
	REQUIRE(reached.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
	{
		std::scoped_lock lck(got.Mutex);
		CHECK(got.Messages.size() == 1);
	}
	CHECK(off_strand == 0);

	//what's been posted isn't called once closed, and then there's no input
	DoneWaiter fed2;
	pt->Feed(MakeAnalog(2, 1.0, ""), "", {}, "", nullptr, fed2.Callback());
	fed2.Wait();
	pt->Close();
	std::promise<void> after;
	strand->post([&]{ after.set_value(); });
	REQUIRE(after.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
	CHECK_THROWS_AS(pt->Feed(MakeAnalog(3, 1.0, ""), ""), TranslationError);
	CHECK_THROWS_AS(pt->IsMapped(MakeAnalog(3, 1.0, ""), ""), TranslationError);
}
