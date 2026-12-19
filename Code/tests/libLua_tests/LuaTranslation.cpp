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
 * LuaTranslation.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * LuaTranslation.cpp
 *
 *  Tests for the Lua codec type (the LuaCodecs plugin). A script runs on its own strand, so the results
 *  of a Lua codec arrive at the engine's outputs some time after Feed(), and are waited for here.
 */

#include "../PluginHelpers.h"
#include "../TranslationTestHelpers.h"
#include <opendatacon/TranslationEngine.h>
#include <opendatacon/asio.h>
#include <catch.hpp>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <future>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>

using namespace odc;
using namespace odctest;

#define SUITE(name) "LuaTranslationTestSuite - " name

namespace
{
//An engine, and everything that comes out of it
struct AsyncEngine
{
	explicit AsyncEngine(const TranslationSettings& s, TranslationEngine::Direction d = TranslationEngine::Direction::Both, const PointTranslationMap& ptm = {}):
		Engine(TranslationEngine::Create(s, ptm, d))
	{
		Engine->SetOutputs(
			[this](TranslationEngine::Message&& m){ Add(Messages, std::move(m)); },
			[this](EventsOut&& e){ Add(Events, std::move(e)); },
			[this](const std::string& e){ Add(Errors, e); });
	}
	~AsyncEngine()
	{
		Engine.reset();
	}

	template <typename V, typename T>
	void Add(V& v, T&& t)
	{
		std::scoped_lock lck(mtx);
		v.push_back(std::forward<T>(t));
		cv.notify_all();
	}
	template <typename V>
	bool Wait(const V& v, size_t n, int ms = 5000)
	{
		std::unique_lock lck(mtx);
		return cv.wait_for(lck, std::chrono::milliseconds(ms), [&]{ return v.size() >= n; });
	}
	//Waits for the done callback too
	void Feed(const std::shared_ptr<const EventInfo>& event, const std::string& sender, const DynamicFields& dyn = {}, const std::string& variant = {})
	{
		auto done = std::make_shared<std::promise<bool>>();
		auto result = done->get_future();
		Engine->Feed(event, sender, dyn, variant, nullptr, [done](bool ok){ done->set_value(ok); });
		REQUIRE(result.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
		last_ok = result.get();
	}
	bool FeedPayload(const std::string& channel, const std::string& key, const std::string& value)
	{
		auto done = std::make_shared<std::promise<bool>>();
		auto result = done->get_future();
		bool matched = Engine->FeedPayload(channel, RawBytes(key), key.size(), RawBytes(value), value.size(), {}, nullptr, [done](bool ok){ done->set_value(ok); });
		REQUIRE(result.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
		last_ok = result.get();
		return matched;
	}

	std::unique_ptr<TranslationEngine> Engine;
	std::mutex mtx;
	std::condition_variable cv;
	std::vector<TranslationEngine::Message> Messages;
	std::vector<EventsOut> Events;
	std::vector<std::string> Errors;
	bool last_ok = false;
};

TranslationSettings LuaSettings(const std::string& code, const std::string& key_code = "")
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	Json::Value payload(Json::objectValue);
	payload["Type"] = "Lua";
	payload["Code"] = code;
	s.DefaultPayloadCodec = payload;
	if(!key_code.empty())
	{
		Json::Value key(Json::objectValue);
		key["Type"] = "Lua";
		key["Code"] = key_code;
		s.DefaultKeyCodec = key;
	}
	return s;
}

const std::string payload_script = R"lua(
function serialise(context)
	odc.emit_message{payload = "idx=" .. context.event.Index .. ";val=" .. context.event.Payload .. ";by=" .. context.sender .. ";tag=" .. (context.point_fields.Tag or "none")}
end
function deserialise(payload, key)
	local idx, val = string.match(payload, "idx=(%d+);val=([%d%.%-]+)")
	if idx == nil then return end
	odc.emit_events{items = {{event = { EventType = odc.EventType.Analog, Index = math.tointeger(tonumber(idx)), Payload = tonumber(val),
		QualityFlags = odc.QualityFlag.ONLINE, Timestamp = 12345 }}}}
end
)lua";
}

TEST_CASE(SUITE("Serialise and deserialise"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(payload_script);

	PointTranslationMap ptm;
	PointTranslationEntry pte;
	pte.ExtraFields["Tag"] = "special";
	ptm[{"",2,EventType::Analog}] = pte;

	AsyncEngine engine(s, TranslationEngine::Direction::Both, ptm);

	engine.Feed(MakeAnalog(1, 2.5), "snd");
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(engine.last_ok);
	CHECK(Str(engine.Messages[0].Value) == "idx=1;val=2.5;by=snd;tag=none");
	CHECK(engine.Messages[0].Channel == "c");
	engine.Feed(MakeAnalog(2, 2.5), "snd");
	REQUIRE(engine.Wait(engine.Messages, 2));
	CHECK(Str(engine.Messages[1].Value) == "idx=2;val=2.5;by=snd;tag=special");

	//literal (empty) default key, so the reverse lookup works
	const auto msg = engine.Messages[1];
	CHECK(engine.FeedPayload("c", Str(msg.Key), Str(msg.Value)));
	REQUIRE(engine.Wait(engine.Events, 1));
	REQUIRE(engine.Events[0].Items.size() == 1);
	auto event = engine.Events[0].Items[0].Event;
	CHECK(event->GetIndex() == 2);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetPayload<EventType::Analog>() == 2.5);
	CHECK(event->GetTimestamp() == 12345);

	//script returns nil for garbage: nothing comes out, but the input is done
	CHECK(engine.FeedPayload("c", Str(msg.Key), "garbage"));
	CHECK(engine.last_ok);
	CHECK(engine.Events.size() == 1);
}

TEST_CASE(SUITE("The cookie and the route come back with a message"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	AsyncEngine engine(LuaSettings(payload_script), TranslationEngine::Direction::Forward);
	auto cookie = std::make_shared<int>(7);
	engine.Engine->Feed(MakeAnalog(1, 2.5), "snd", {}, "", cookie);
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(engine.Messages[0].Cookie == cookie);
}

TEST_CASE(SUITE("Per point scripts"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(payload_script);
	PointTranslationMap ptm;
	PointTranslationEntry pte;
	pte.PayloadCodec = ParseJSON(R"({"Type": "Lua", "Code": "function serialise(context) odc.emit_message{payload = 'special'} end"})");
	ptm[{"",2,EventType::Analog}] = pte;
	AsyncEngine engine(s, TranslationEngine::Direction::Forward, ptm);
	engine.Feed(MakeAnalog(2, 1), "");
	engine.Feed(MakeAnalog(3, 1), "");
	REQUIRE(engine.Wait(engine.Messages, 2));
	CHECK(Str(engine.Messages[0].Value) == "special");
	CHECK(Str(engine.Messages[1].Value) == "idx=3;val=1.0;by=;tag=none");
}

TEST_CASE(SUITE("Lua key with hint"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(R"lua(
		function serialise(context) odc.emit_message{payload = tostring(context.event.Payload)} end
		function deserialise(payload, key)
			-- the key says which point it is
			local hint = key.hint
			odc.emit_events{items = {{event = { EventType = hint.EventType, Index = hint.Index + 1000, SourcePort = "wrong", Payload = tonumber(payload) }}}}
		end
	)lua", R"lua(
		function serialise_key(context) return "pt/" .. context.event.Index .. "/" .. context.event.EventType end
	)lua");

	PointTranslationMap ptm;
	for(size_t i : {1,2,3})
		ptm[{"",i,EventType::Analog}] = PointTranslationEntry();

	AsyncEngine engine(s, TranslationEngine::Direction::Both, ptm);

	engine.Feed(MakeAnalog(2, 4.5), "");
	REQUIRE(engine.Wait(engine.Messages, 1));
	const auto msg = engine.Messages[0];
	CHECK(Str(msg.Key) == "pt/2/"+std::to_string(static_cast<int>(EventType::Analog)));

	CHECK(engine.FeedPayload("c", Str(msg.Key), Str(msg.Value)));
	REQUIRE(engine.Wait(engine.Events, 1));
	auto event = engine.Events[0].Items[0].Event;
	CHECK(event->GetIndex() == 2); //the key wins over what the script returned
	CHECK(event->GetPayload<EventType::Analog>() == 4.5);
}

TEST_CASE(SUITE("Wrapper functions in scripts"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	{
		AsyncEngine engine(LuaSettings(R"lua(
			function serialise(context)
				odc.emit_message{payload = odc.FillTemplate("<INDEX>/<EVENTTYPE>/<PAYLOAD>/<SENDERNAME>/<POINT:x>", context.event, context.sender, {x = "ex"})}
			end
		)lua"), TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(4, 1.5), "me");
		REQUIRE(engine.Wait(engine.Messages, 1));
		CHECK(Str(engine.Messages[0].Value) == "4/Analog/1.5/me/ex");
	}
	{
		AsyncEngine engine(LuaSettings(R"lua(
			function serialise(context)
				odc.emit_message{payload = odc.CBOREncode('["<INDEX>","<EVENTTYPE>"]', context.event, context.sender, context.point_fields)}
			end
		)lua"), TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(4, 1.5), "me");
		REQUIRE(engine.Wait(engine.Messages, 1));
		//[4, "Analog"]
		CHECK(buf2hex(engine.Messages[0].Value.data(), engine.Messages[0].Value.size()) == "82" "04" "66" "416e616c6f67");
	}
}

TEST_CASE(SUITE("Deserialise a list of events"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(R"lua(
function serialise(context) odc.emit_message{payload = "x"} end
function deserialise(payload, key)
	local analog = function(i, v) return {event = { EventType = odc.EventType.Analog, Index = i, Payload = v }} end
	if payload == "list" then odc.emit_events{items = { analog(3, 1.5), analog(1, 2.5), analog(2, 3.5) }} end
	if payload == "single" then odc.emit_events{items = { analog(7, 4.5) }} end
	if payload == "badlist" then odc.emit_events{items = { analog(1, 1.5), { event = { Index = 2 } } }} end
	if payload == "empty" then odc.emit_events{items = {}} end
end
)lua");
	s.ClashDetection = KeyClashDetection::Dynamic; //any message is deserialised by the default
	AsyncEngine engine(s, TranslationEngine::Direction::Reverse);

	CHECK(engine.FeedPayload("c", "", "list"));
	REQUIRE(engine.Wait(engine.Events, 1));
	REQUIRE(engine.Events[0].Items.size() == 3);
	CHECK(engine.Events[0].Items[0].Event->GetIndex() == 3);
	CHECK(engine.Events[0].Items[1].Event->GetIndex() == 1);
	CHECK(engine.Events[0].Items[2].Event->GetIndex() == 2);
	CHECK(engine.Events[0].Items[2].Event->GetPayload<EventType::Analog>() == 3.5);

	CHECK(engine.FeedPayload("c", "", "single"));
	REQUIRE(engine.Wait(engine.Events, 2));
	REQUIRE(engine.Events[1].Items.size() == 1);
	CHECK(engine.Events[1].Items[0].Event->GetIndex() == 7);

	//all or nothing
	engine.FeedPayload("c", "", "badlist");
	CHECK_FALSE(engine.last_ok);
	engine.FeedPayload("c", "", "empty");
	engine.FeedPayload("c", "", "nothing");
	CHECK(engine.last_ok);
	CHECK(engine.Events.size() == 2);
}

TEST_CASE(SUITE("A table that raises an error when it's read is an error for that message, not an abort"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(R"lua(
function serialise(context) odc.emit_message{payload = "x"} end
function deserialise(payload, key)
	odc.emit_events{items = {{event = setmetatable({}, { __index = function(t, k) error("no reading " .. k) end })}}}
end
)lua");
	s.ClashDetection = KeyClashDetection::Dynamic;
	AsyncEngine engine(s, TranslationEngine::Direction::Reverse);
	engine.FeedPayload("c", "", "anything");
	CHECK_FALSE(engine.last_ok);
	CHECK(engine.Events.empty());
}

TEST_CASE(SUITE("A key script has no timers: it's called from any thread, not on the strand"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	const std::string payload = "function serialise(context) odc.emit_message{payload = 'x'} end";
	CHECK_THROWS_WITH(AsyncEngine(LuaSettings(payload, "odc.msTimerCallback(10, function() end) function serialise_key() return 'k' end"), TranslationEngine::Direction::Forward),
		Catch::Contains("msTimerCallback"));
	CHECK_THROWS_WITH(AsyncEngine(LuaSettings(payload, "local t = odc.Translation{} function serialise_key() return 'k' end"), TranslationEngine::Direction::Forward) , Catch::Contains("Failed to load Lua code") );
	//(a payload script has them)
	CHECK_NOTHROW(AsyncEngine(LuaSettings("odc.msTimerCallback(10, function() end) function serialise(context) odc.emit_message{payload = 'x'} end"), TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("Serialise can hold messages back, and Flush releases them"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	AsyncEngine engine(LuaSettings(R"lua(
local batch = {}
function serialise(context)
	batch[#batch + 1] = context.event.Payload
	if #batch < 3 then return end
	local msg = "[" .. table.concat(batch, ",") .. "]"
	batch = {}
	odc.emit_message{payload = msg}
end
function flush()
	if #batch > 0 then
		odc.emit_message{payload = "flushed[" .. table.concat(batch, ",") .. "]"}
		batch = {}
	end
end
)lua"), TranslationEngine::Direction::Forward);

	engine.Feed(MakeAnalog(1, 1.5), "snd");
	engine.Feed(MakeAnalog(1, 2.5), "snd");
	CHECK(engine.Messages.empty());
	engine.Feed(MakeAnalog(1, 3.5), "snd");
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(Str(engine.Messages[0].Value) == "[1.5,2.5,3.5]");
	engine.Feed(MakeAnalog(1, 4.5), "snd");
	CHECK(engine.Messages.size() == 1);
	engine.Engine->Flush();
	REQUIRE(engine.Wait(engine.Messages, 2));
	CHECK(Str(engine.Messages[1].Value) == "flushed[4.5]");
}

TEST_CASE(SUITE("A script can emit later, from a timer"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	AsyncEngine engine(LuaSettings(R"lua(
function serialise(context)
	local index = context.event.Index
	odc.msTimerCallback(50, function() odc.emit_message{payload = "late " .. index, key = "late-key"} end)
	odc.emit_message{payload = "now " .. index}
end
)lua"), TranslationEngine::Direction::Forward);
	engine.Feed(MakeAnalog(3, 1), "");
	REQUIRE(engine.Wait(engine.Messages, 2));
	//from within serialise(), it's for that event: the default key. Later, it goes to the default channel, with the key it says.
	CHECK(Str(engine.Messages[0].Value) == "now 3");
	CHECK(Str(engine.Messages[1].Value) == "late 3");
	CHECK(Str(engine.Messages[1].Key) == "late-key");
	CHECK(engine.Messages[1].Channel == "c");
}

TEST_CASE(SUITE("A script can emit events later"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(R"lua(
function deserialise(payload, key)
	odc.msTimerCallback(30, function()
		odc.emit_events{envelope = { seq = 7, name = "x" }, items = {{event = { EventType = odc.EventType.Analog, Index = 9, Payload = 1.5 }}}}
	end)
end
)lua");
	s.ClashDetection = KeyClashDetection::Dynamic;
	AsyncEngine engine(s, TranslationEngine::Direction::Reverse);
	CHECK(engine.FeedPayload("c", "", "anything"));
	CHECK(engine.Events.empty());
	REQUIRE(engine.Wait(engine.Events, 1));
	REQUIRE(engine.Events[0].Items.size() == 1);
	CHECK(engine.Events[0].Items[0].Event->GetIndex() == 9);
	REQUIRE(engine.Events[0].Envelope.size() == 2);
}

TEST_CASE(SUITE("Dynamic values and the variant are passed to the script"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings(R"lua(
function serialise(context)
	odc.emit_message{payload = context.variant .. ":" .. tostring(context.dynamic.seq) .. ":" .. tostring(context.dynamic.name)}
end
)lua");
	s.DefaultPayloadCodec["Variants"] = ParseJSON(R"(["birth", "data"])");
	AsyncEngine engine(s, TranslationEngine::Direction::Forward);
	CHECK(engine.Engine->PayloadVariants({"", 1, EventType::Analog}) == std::set<std::string>{"birth", "data"});
	engine.Feed(MakeAnalog(1, 1), "", {
		{"seq", Value(int64_t(5))}, {"name", Value(std::string("n"))}
	}, "birth");
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(Str(engine.Messages[0].Value) == "birth:5:n");
	CHECK(engine.Messages[0].Variant == "birth");
}

namespace
{
//The DOE script, with the waits made short, and a simulated outstation: the commands that the script publishes get the statuses that the test gives,
//	and what the outstation reports is fed to the script. (The script is a codec that has both interfaces, so the engine gives it the events.)
struct DOERig
{
	std::unique_ptr<AsyncEngine> Engine;
	std::vector<std::shared_ptr<std::promise<bool>>> Dones;

	explicit DOERig(int timeout_ms = 3000)
	{
		LoadTranslationPlugin("LuaCodecs");
		std::ifstream file(ODC_DOE_SCHEDULE_SCRIPT, std::ios::binary);
		REQUIRE(file);
		std::stringstream ss;
		ss << file.rdbuf();
		auto code = ss.str();
		for(const char* name : {"CommandTimeoutMs", "ValidateTimeoutMs", "EnableTimeoutMs"})
		{
			const auto at = code.find(std::string("local ") + name + " = ");
			REQUIRE(at != std::string::npos);
			const auto end = code.find_first_of(" \n", at + 10 + strlen(name) + 3);
			code.replace(at, end - at, std::string("local ") + name + " = " + std::to_string(timeout_ms));
		}
		TranslationSettings s;
		s.DefaultChannel = "doe";
		s.ClashDetection = KeyClashDetection::Dynamic;
		Json::Value codec(Json::objectValue);
		codec["Type"] = "Lua";
		codec["Code"] = code;
		s.DefaultPayloadCodec = codec;
		Engine = std::make_unique<AsyncEngine>(s, TranslationEngine::Direction::Reverse);
	}

	//a DOE message. The promise says whether it was done well.
	std::future<bool> Send(const std::string& doe)
	{
		auto done = std::make_shared<std::promise<bool>>();
		Dones.push_back(done);
		const bool matched = Engine->Engine->FeedPayload("doe", nullptr, 0, RawBytes(doe), doe.size(), "", nullptr, [done](bool ok){ done->set_value(ok); });
		REQUIRE(matched);
		return done->get_future();
	}

	//the commands of the nth thing that the script published (it waits for it)
	std::vector<EventsOut::Item> Batch(size_t n)
	{
		REQUIRE(Engine->Wait(Engine->Events, n + 1, 5000));
		std::scoped_lock lck(Engine->mtx);
		return Engine->Events[n].Items;
	}
	size_t Batches()
	{
		std::scoped_lock lck(Engine->mtx);
		return Engine->Events.size();
	}
	//no more has been published (given the time that something would have been)
	bool Quiet(size_t batches)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(80));
		return Batches() == batches;
	}

	static void Answer(const std::vector<EventsOut::Item>& items, CommandStatus status = CommandStatus::SUCCESS)
	{
		for(const auto& item : items)
		{
			REQUIRE(item.OnStatus);
			item.OnStatus(status);
		}
	}

	//the select of a schedule (AO3000), and the answer to it: nothing else is published until that's answered
	std::vector<EventsOut::Item> Select(size_t n, double index, CommandStatus status = CommandStatus::SUCCESS)
	{
		auto sel = Batch(n);
		REQUIRE(sel.size() == 1);
		REQUIRE(sel[0].Event->GetEventType() == EventType::AnalogOutputDouble64);
		CHECK(sel[0].Event->GetIndex() == 3000);
		CHECK(sel[0].Event->GetPayload<EventType::AnalogOutputDouble64>().first == index);
		Answer(sel, status);
		return sel;
	}

	//what the outstation reports (AI3010 is the status of the selected schedule)
	void Status(int status) { Engine->Feed(MakeAnalog(3010, status, "outstation"), "outstation"); }
	void Validated(bool v) { Engine->Feed(MakeBinary(3000, v, "outstation"), "outstation"); }
	void Enabled(bool v) { Engine->Feed(MakeBinary(3001, v, "outstation"), "outstation"); }
};

bool Done(std::future<bool>& f, int ms = 5000)
{
	return f.wait_for(std::chrono::milliseconds(ms)) == std::future_status::ready;
}

//the index and value of an AnalogOutputDouble64 event
double AO(const EventsOut::Item& item, size_t expected_index)
{
	REQUIRE(item.Event->GetEventType() == EventType::AnalogOutputDouble64);
	REQUIRE(item.Event->GetIndex() == expected_index);
	return item.Event->GetPayload<EventType::AnalogOutputDouble64>().first;
}

void CHECK_BO(const EventsOut::Item& item, size_t expected_index)
{
	REQUIRE(item.Event->GetEventType() == EventType::ControlRelayOutputBlock);
	CHECK(item.Event->GetIndex() == expected_index);
	CHECK(item.Event->GetPayload<EventType::ControlRelayOutputBlock>().functionCode == ControlCode::LATCH_ON);
}

const std::string DOE3 = R"json({
	"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": [
	{"intervalId": 1, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 2500},
	{"intervalId": 2, "minActivePower": -3000, "maxActivePower": 0, "targetActivePower": -1500},
	{"intervalId": 3, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 3000}]})json";

//n intervals of values that all change, to make more than one schedule
std::string BigDOE(int n)
{
	std::string doe = R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": [)json";
	for(int i = 1; i <= n; i++)
		doe += std::string(i > 1 ? "," : "") + "{\"intervalId\":" + std::to_string(i) + ",\"minActivePower\":" + std::to_string(-i) + ",\"maxActivePower\":" + std::to_string(i) + ",\"targetActivePower\":" + std::to_string(i*2) + "}";
	return doe + "]}";
}
}

TEST_CASE(SUITE("DOE message to 1815.2 schedule: the commands, and the wait for each phase"))
{
	IoThreads threads;
	DOERig rig;
	auto done = rig.Send(DOE3);

	//the edit phase: select, and when it's accepted, the header (9) and 13 steps of 4 AOs
	constexpr size_t steps = 13;
	auto edit = rig.Batch(0);
	REQUIRE(edit.size() == 1);
	CHECK(rig.Quiet(1)); //(nothing else until the select has a result)
	DOERig::Answer(edit);
	auto body = rig.Batch(1);
	edit.insert(edit.end(), body.begin(), body.end());
	REQUIRE(edit.size() == 10 + 4*steps);
	const auto start_day = std::chrono::sys_days{std::chrono::year{2026}/10/31}.time_since_epoch().count();
	CHECK(AO(edit[0],3000) == 1);         //schedule index
	CHECK(AO(edit[1],3001) > 0);          //id
	CHECK(AO(edit[2],3002) == 45);        //priority
	CHECK(AO(edit[3],3003) == start_day); //midnight on 2026-11-01 in +11:00 is 13:00 UTC the day before
	CHECK(AO(edit[4],3004) == 13*3600*1000);
	CHECK(AO(edit[5],3005) == start_day); //stops 3 x 300 s later
	CHECK(AO(edit[6],3006) == 13*3600*1000 + 900*1000);
	CHECK(AO(edit[7],3007) == 0);
	CHECK(AO(edit[8],3008) == 0);
	CHECK(AO(edit[9],3009) == steps);
	//the step AOs: time offset, action (1 AO, 2 BO, 3 stop), index, value
	const auto Step = [&](size_t n, double offset, double action, double index, double value)
				{
					const size_t first = 10 + 4*(n-1);
					const size_t point = 3010 + 4*(n-1);
					CHECK(AO(edit[first],point) == offset);
					CHECK(AO(edit[first+1],point+1) == action);
					CHECK(AO(edit[first+2],point+2) == index);
					CHECK(AO(edit[first+3],point+3) == value);
				};
	Step(1,  0,   2,  45, 1);    //watts, not percent
	Step(2,  0,   2,  17, 1);    //enable active power limit
	Step(3,  0,   2,  18, 1);    //enable charge/discharge target
	Step(4,  0,   1, 509, 5000); //interval 1: max, min, target
	Step(5,  0,   1, 510, 0);
	Step(6,  0,   1, 500, 2500);
	Step(7,  300, 1, 509, 0); //interval 2
	Step(8,  300, 1, 510, -3000);
	Step(9,  300, 1, 500, -1500);
	Step(10, 600, 1, 509, 5000); //interval 3
	Step(11, 600, 1, 510, 0);
	Step(12, 600, 1, 500, 3000);
	Step(13, 900, 3, -1, 0); //stop

	//nothing is submitted until all the commands have a result: the last one is held back
	std::vector<EventsOut::Item> most(body.begin(), body.end() - 1);
	DOERig::Answer(most);
	CHECK(rig.Quiet(2));
	DOERig::Answer({body.back()});

	//submit, and then it waits for the outstation to say that the schedule is validated
	auto submit = rig.Batch(2);
	REQUIRE(submit.size() == 1);
	CHECK_BO(submit[0],3000);
	DOERig::Answer(submit);
	CHECK(rig.Quiet(3));
	rig.Status(1); //(editing and submitted aren't validated)
	rig.Status(2);
	CHECK(rig.Quiet(3));
	rig.Status(3);

	//enable: select it again and wait for that, and then enable it, and wait for it to be enabled
	rig.Select(3, 1);
	auto enable = rig.Batch(4);
	REQUIRE(enable.size() == 1);
	CHECK_BO(enable[0],3001);
	DOERig::Answer(enable);
	CHECK(rig.Quiet(5));
	CHECK_FALSE(Done(done, 100));
	rig.Status(4);

	REQUIRE(Done(done));
	CHECK(done.get());
}

TEST_CASE(SUITE("DOE message: the schedules are one after the other, 100 steps each, and a value is only set when it changes"))
{
	IoThreads threads;
	DOERig rig;
	//3 enables + 32 intervals of 3 values + stop = 100 steps, so 40 intervals are 2 schedules
	auto done = rig.Send(BigDOE(40));
	rig.Select(0, 1);
	auto first = rig.Batch(1);
	REQUIRE(first.size() == 9 + 4*100);
	CHECK(AO(first[8],3009) == 100);
	DOERig::Answer(first);
	auto submit = rig.Batch(2);
	DOERig::Answer(submit);
	rig.Validated(true); //BI3000 says it too
	rig.Select(3, 1);
	DOERig::Answer(rig.Batch(4));
	CHECK(rig.Quiet(5));
	rig.Enabled(true);

	//the second schedule starts when the first is enabled, where the first stopped
	rig.Select(5, 2);
	auto second = rig.Batch(6);
	REQUIRE(!second.empty());
	CHECK(AO(second[3],3004) == AO(first[5],3006));
	CHECK_FALSE(Done(done, 50));
	DOERig::Answer(second);
	DOERig::Answer(rig.Batch(7));
	rig.Status(3);
	rig.Select(8, 2);
	DOERig::Answer(rig.Batch(9));
	rig.Status(4);
	REQUIRE(Done(done));
	CHECK(done.get());

	//a repeated value is only set when it changes
	DOERig flat;
	auto flat_done = flat.Send(R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": [
		{"intervalId":1,"maxActivePower":5000},{"intervalId":2,"maxActivePower":5000},{"intervalId":3,"maxActivePower":4000}]})json");
	flat.Select(0, 1);
	auto edit = flat.Batch(1);
	REQUIRE(edit.size() == 9 + 4*(2+2+1)); //2 enables, 2 sets, stop
	CHECK(AO(edit[8],3009) == 5);
}

TEST_CASE(SUITE("DOE message: a command that fails, and a schedule that's invalid, are tried again, and then given up"))
{
	IoThreads threads;
	DOERig rig;
	auto done = rig.Send(DOE3);

	//the select is refused: nothing is written to whatever schedule is selected, and it's tried again
	rig.Select(0, 1, CommandStatus::NOT_SUPPORTED);

	//a failed command in the body: from the select again
	rig.Select(1, 1);
	auto body = rig.Batch(2);
	DOERig::Answer({body[0]}, CommandStatus::TIMEOUT);
	std::vector<EventsOut::Item> rest(body.begin() + 1, body.end());
	DOERig::Answer(rest);

	//the outstation says that it's invalid: from the start again
	rig.Select(3, 1);
	DOERig::Answer(rig.Batch(4));
	DOERig::Answer(rig.Batch(5));
	rig.Status(10);
	rig.Select(6, 1);
	DOERig::Answer(rig.Batch(7));
	DOERig::Answer(rig.Batch(8));

	//4 tries in all (the first, and 3 more): the fourth is the last
	rig.Status(11);
	REQUIRE(Done(done));
	CHECK_FALSE(done.get());
	CHECK(rig.Quiet(9));
}

TEST_CASE(SUITE("DOE message: it's given up if the outstation doesn't answer in time"))
{
	IoThreads threads;
	DOERig rig(150);
	auto done = rig.Send(DOE3);
	//the commands are never answered: each try times out
	REQUIRE(Done(done, 5000));
	CHECK_FALSE(done.get());
	CHECK(rig.Batches() == 4);

	//and with the commands answered, but no word from the outstation about it being validated
	DOERig quiet(150);
	std::atomic<bool> stop {false};
	std::thread answerer([&]
		{
			size_t answered = 0;
			while(!stop)
			{
				if(quiet.Batches() > answered)
					DOERig::Answer(quiet.Batch(answered++));
				else
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		});
	auto quiet_done = quiet.Send(DOE3);
	REQUIRE(Done(quiet_done, 10000));
	CHECK_FALSE(quiet_done.get());
	stop = true;
	answerer.join();
}

TEST_CASE(SUITE("DOE message: a new one replaces the one that's running, and a bad one is refused"))
{
	IoThreads threads;
	DOERig rig;
	auto old_done = rig.Send(DOE3);
	auto old_edit = rig.Batch(0);

	auto new_done = rig.Send(BigDOE(2));
	REQUIRE(Done(old_done));
	CHECK_FALSE(old_done.get());
	auto new_edit = rig.Batch(1);
	//a late result for the old one does nothing
	DOERig::Answer(old_edit);
	CHECK(rig.Quiet(2));
	DOERig::Answer(new_edit);
	auto body = rig.Batch(2);
	CHECK(body.size() == 9 + 4*(3+2*3+1)); //the new one's: 3 enables, 2 intervals of 3, stop
	DOERig::Answer(body);
	CHECK(rig.Batch(3).size() == 1); //the submit of the new one
	CHECK_FALSE(Done(new_done, 50));

	//a message that isn't a DOE is done, and failed, at once
	auto bad = rig.Send("not json");
	REQUIRE(Done(bad));
	CHECK_FALSE(bad.get());
	auto empty = rig.Send(R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": []})json");
	REQUIRE(Done(empty));
	CHECK_FALSE(empty.get());
}


TEST_CASE(SUITE("A script that has both interfaces is one codec that takes events when the engine reads messages: only then"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	{
		//deserialise only: nothing to give events to
		auto s = LuaSettings("function deserialise(payload, key) end");
		s.ClashDetection = KeyClashDetection::Dynamic;
		AsyncEngine engine(s, TranslationEngine::Direction::Reverse);
		CHECK_FALSE(engine.Engine->AcceptsEvents());
		engine.Engine->Feed(MakeAnalog(1, 1), "", {}, "", nullptr, nullptr);
		CHECK(engine.Wait(engine.Errors, 1));
	}
	{
		//both: the events go to serialise() (where the script's state is the same as deserialise() has), and what it emits as messages is dropped
		auto s = LuaSettings(R"lua(
local seen = 0
function serialise(context) seen = seen + 1 odc.emit_message{payload = "dropped"} end
function deserialise(payload, key)
	odc.emit_events{items = {{event = { EventType = odc.EventType.Analog, Index = 1, Payload = seen }}}}
end
)lua");
		s.ClashDetection = KeyClashDetection::Dynamic;
		AsyncEngine engine(s, TranslationEngine::Direction::Reverse);
		CHECK(engine.Engine->AcceptsEvents());
		engine.Feed(MakeAnalog(5, 1), "port");
		engine.Feed(MakeAnalog(6, 1), "port");
		CHECK(engine.last_ok);
		CHECK(engine.FeedPayload("c", "", "x"));
		REQUIRE(engine.Wait(engine.Events, 1));
		CHECK(engine.Events[0].Items[0].Event->GetPayload<EventType::Analog>() == 2.0);
		CHECK(engine.Messages.empty());
	}
}

TEST_CASE(SUITE("A script's parameters tell its instances apart: each has its own state"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	TranslationSettings s;
	s.DefaultChannel = "chan";
	s.ClashDetection = KeyClashDetection::Dynamic;
	s.Codecs["counter"] = ParseJSON(R"({"Type": "Lua", "RequiredParams": ["Unit"], "Code": "local n = 0 function serialise(context) n = n + 1 odc.emit_message{payload = odc.params.Unit .. ':' .. n} end"})");
	s.DefaultPayloadCodec = ParseJSON(R"({"Codec": "counter", "Params": {"Unit": "A"}})");
	PointTranslationMap ptm;
	PointTranslationEntry b;
	b.PayloadCodec = ParseJSON(R"({"Codec": "counter", "Params": {"Unit": "B"}})");
	ptm[{"",2,EventType::Analog}] = b;
	PointTranslationEntry b2 = b;
	ptm[{"",3,EventType::Analog}] = b2;
	AsyncEngine engine(s, TranslationEngine::Direction::Forward, ptm);
	engine.Feed(MakeAnalog(1, 1), "");
	engine.Feed(MakeAnalog(2, 1), "");
	engine.Feed(MakeAnalog(1, 1), "");
	engine.Feed(MakeAnalog(3, 1), ""); //shares B with point 2
	REQUIRE(engine.Wait(engine.Messages, 4));
	std::multiset<std::string> got;
	for(const auto& m : engine.Messages)
		got.insert(Str(m.Value));
	CHECK(got == std::multiset<std::string>{"A:1", "A:2", "B:1", "B:2"});
}

TEST_CASE(SUITE("A Lua codec's RequiredParams are checked, as for any codec"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	TranslationSettings s;
	s.DefaultChannel = "chan";
	s.Codecs["needs"] = ParseJSON(R"({"Type": "Lua", "RequiredParams": ["Unit"], "Code": "function serialise(context) end"})");
	s.DefaultPayloadCodec = "needs";
	CHECK_THROWS_WITH(AsyncEngine(s, TranslationEngine::Direction::Forward), Catch::Contains("'Unit' is required"));
	s.DefaultPayloadCodec = ParseJSON(R"({"Codec": "needs", "Params": {"Unit": "A"}})");
	CHECK_NOTHROW(AsyncEngine(s, TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("Lua file"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto file = (std::filesystem::temp_directory_path() / "odc_lua_translation_test.lua").string();
	{
		std::ofstream f(file);
		f << payload_script;
	}
	TranslationSettings s;
	Json::Value codec(Json::objectValue);
	codec["Type"] = "Lua";
	codec["File"] = file;
	s.DefaultPayloadCodec = codec;
	{
		AsyncEngine engine(s, TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(1, 1), "x");
		REQUIRE(engine.Wait(engine.Messages, 1));
		CHECK(Str(engine.Messages[0].Value) == "idx=1;val=1.0;by=x;tag=none");
	}
	std::filesystem::remove(file);

	//gone
	CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("Bad scripts are refused when the engine is made"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");

	//syntax error
	CHECK_THROWS(TranslationEngine::Create(LuaSettings("function serialise( end end"), {}, TranslationEngine::Direction::Forward));

	//only has the other direction
	auto s = LuaSettings("function deserialise() end");
	CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));
	CHECK_NOTHROW(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Reverse));
}

TEST_CASE(SUITE("A script with no code is refused when the engine is made"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto s = LuaSettings("function deserialise() end");
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "Lua"})");
	CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("A runtime error in serialise is an error for that event"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	AsyncEngine engine(LuaSettings("function serialise() error('boom') end"), TranslationEngine::Direction::Forward);
	engine.Feed(MakeAnalog(1, 1), "");
	CHECK_FALSE(engine.last_ok);
	REQUIRE(engine.Wait(engine.Errors, 1));
	CHECK(engine.Errors[0].find("boom") != std::string::npos);
	CHECK(engine.Messages.empty());
}

TEST_CASE(SUITE("A bad argument to emit is an error for that event"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	AsyncEngine engine(LuaSettings("function serialise(context) odc.emit_message{payload = {}} end"), TranslationEngine::Direction::Forward);
	engine.Feed(MakeAnalog(1, 1), "");
	CHECK_FALSE(engine.last_ok);
	CHECK(engine.Wait(engine.Errors, 1));
}

TEST_CASE(SUITE("A runtime error in deserialise is an error for that message"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	auto fail = LuaSettings("function deserialise() error('boom') end");
	fail.ClashDetection = KeyClashDetection::Dynamic;
	AsyncEngine engine(fail, TranslationEngine::Direction::Reverse);
	engine.FeedPayload("c", "", "x");
	CHECK_FALSE(engine.last_ok);
	CHECK(engine.Wait(engine.Errors, 1));
}

TEST_CASE(SUITE("A translator is quiet once the engine is gone"))
{
	IoThreads threads;
	LoadTranslationPlugin("LuaCodecs");
	//the outputs outlive the engine, and count what arrives after it's gone
	auto messages = std::make_shared<std::atomic<int>>(0);
	auto late = std::make_shared<std::atomic<int>>(0);
	auto gone = std::make_shared<std::atomic<bool>>(false);
	{
		auto engine = TranslationEngine::Create(LuaSettings(R"lua(
function serialise(context) odc.msTimerCallback(100, function() odc.emit_message{payload = "late"} end) odc.emit_message{payload = "x"} end
)lua"), {}, TranslationEngine::Direction::Forward);
		engine->SetOutputs([messages,late,gone](TranslationEngine::Message&&){ ++*messages; if(*gone) ++*late;},
			[](EventsOut&&){}, [](const std::string&){});
		engine->Feed(MakeAnalog(1, 1), "");
		for(int i = 0; i < 500 && *messages == 0; ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		REQUIRE(*messages == 1);
		engine.reset();
		*gone = true;
	}
	//the timer fires after the engine's destroyed: its message goes nowhere
	std::this_thread::sleep_for(std::chrono::milliseconds(250));
	CHECK(*late == 0);
	CHECK(*messages == 1);
}

//the conversions of a script, added the way a LuaCodecs plugin entry does
Json::Value ConversionScripts(const std::string& file)
{
	Json::Value overrides;
	overrides["ConversionScripts"].append(file);
	return overrides;
}

TEST_CASE(SUITE("A conversion in Lua"))
{
	IoThreads threads;
	auto file = (std::filesystem::temp_directory_path() / "odc_lua_conversion_test.lua").string();
	{
		std::ofstream f(file);
		f << R"lua(
odc.register_conversion{
	Name = "LuaTimes",
	Compile = function(options)
		if not options.Factor then return nil, "LuaTimes needs a Factor" end
		return { factor = options.Factor }
	end,
	Write = function(state, v)
		local r = v * state.factor
		if r > 1000 then return nil, "too big", true end
		return r
	end,
	Read = function(state, v) return v / state.factor end
}
odc.register_conversion{ Name = "LuaNoRead", Write = function(state, v) return tostring(v) .. "!" end }
)lua";
	}
	REQUIRE_NOTHROW(LoadTranslationPlugin("LuaCodecs", ConversionScripts(file)));
	CHECK_THROWS_WITH(LoadTranslationPlugin("LuaCodecs", ConversionScripts(file)), Catch::Contains("already registered")); //the names are taken
	CHECK_THROWS_WITH(LoadTranslationPlugin("LuaCodecs", ConversionScripts("/no/such/script.lua")), Catch::Contains("Can't read"));

	TranslationSettings s;
	s.DefaultChannel = "c";
	s.ClashDetection = KeyClashDetection::Dynamic;
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "JSON", "Item": {"i": "<INDEX>", "t": "<EVENTTYPE>", "v": {"$Field": "<PAYLOAD>", "$As": "LuaTimes", "Factor": 4}}})");
	{
		AsyncEngine engine(s, TranslationEngine::Direction::Both);
		//from any thread: each has its own Lua state
		std::vector<std::thread> feeders;
		for(int t = 0; t < 4; ++t)
			feeders.emplace_back([&]
				{
					for(int i = 0; i < 50; ++i)
						engine.Engine->Feed(MakeAnalog(1, 2.5), "snd");
				});
		for(auto& f : feeders)
			f.join();
		REQUIRE(engine.Wait(engine.Messages, 200));
		for(const auto& m : engine.Messages)
			CHECK(Str(m.Value) == R"({"i":1,"t":"Analog","v":10.0})");

		engine.Feed(MakeAnalog(1, 500), "snd");
		CHECK_FALSE(engine.last_ok);
		REQUIRE(engine.Wait(engine.Errors, 1));
		CHECK(engine.Errors[0].find("too big") != std::string::npos);

		const auto msg = Str(engine.Messages[0].Value);
		CHECK(engine.FeedPayload("c", "", msg));
		REQUIRE(engine.Wait(engine.Events, 1));
		CHECK(engine.Events[0].Items[0].Event->GetPayload<EventType::Analog>() == 2.5);
	}

	//options that the conversion doesn't like are a config error
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "JSON", "Item": {"v": {"$Field": "<PAYLOAD>", "$As": "LuaTimes"}}})");
	CHECK_THROWS_WITH(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward), Catch::Contains("Factor"));

	//a conversion that can't read can write
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "JSON", "Item": {"v": {"$Field": "<PAYLOAD>", "$As": "LuaNoRead"}}})");
	{
		AsyncEngine engine(s, TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(1, 1.5), "snd");
		REQUIRE(engine.Wait(engine.Messages, 1));
		CHECK(Str(engine.Messages[0].Value) == R"({"v":"1.5!"})");
	}
	std::filesystem::remove(file);
}

TEST_CASE(SUITE("A conversion is given an enumerated value as its integer, as event tables have it"))
{
	IoThreads threads;
	auto file = (std::filesystem::temp_directory_path() / "odc_lua_enum_conversion_test.lua").string();
	{
		std::ofstream f(file);
		f << R"lua(odc.register_conversion{ Name = "LuaEnumKind", Write = function(state, v) return math.type(v) .. ":" .. v end })lua";
	}
	REQUIRE_NOTHROW(LoadTranslationPlugin("LuaCodecs", ConversionScripts(file)));
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.ClashDetection = KeyClashDetection::Dynamic;
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "JSON", "Item": {"t": {"$Field": "<EVENTTYPE>", "$As": "LuaEnumKind"}}})");
	AsyncEngine engine(s, TranslationEngine::Direction::Forward);
	engine.Feed(MakeAnalog(1, 2.5), "snd");
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(Str(engine.Messages[0].Value) == "{\"t\":\"integer:" + std::to_string(static_cast<int>(EventType::Analog)) + "\"}");
	std::filesystem::remove(file);
}
