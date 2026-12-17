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
 *  Tests for the Lua codec type (registered by LuaWrappers). A script runs on its own strand, so the results
 *  of a Lua codec arrive at the engine's outputs some time after Feed(), and are waited for here.
 */

#include "../TranslationTestHelpers.h"
#include <Lua/Translation.h>
#include <opendatacon/TranslationEngine.h>
#include <opendatacon/asio.h>
#include <catch.hpp>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <future>
#include <filesystem>
#include <fstream>
#include <mutex>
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
function serialise(event, sender, extra)
	return "idx=" .. event.Index .. ";val=" .. event.Payload .. ";by=" .. sender .. ";tag=" .. (extra.Tag or "none")
end
function deserialise(payload, key, hint)
	local idx, val = string.match(payload, "idx=(%d+);val=([%d%.%-]+)")
	if idx == nil then return nil end
	return { EventType = odc.EventType.Analog, Index = math.tointeger(tonumber(idx)), Payload = tonumber(val),
		QualityFlags = odc.QualityFlag.ONLINE, Timestamp = 12345 }
end
)lua";
}

TEST_CASE(SUITE("Serialise and deserialise"))
{
	IoThreads threads;
	RegisterLuaTranslation();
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
	RegisterLuaTranslation();
	AsyncEngine engine(LuaSettings(payload_script), TranslationEngine::Direction::Forward);
	auto cookie = std::make_shared<int>(7);
	engine.Engine->Feed(MakeAnalog(1, 2.5), "snd", {}, "", cookie);
	REQUIRE(engine.Wait(engine.Messages, 1));
	CHECK(engine.Messages[0].Cookie == cookie);
}

TEST_CASE(SUITE("Per point scripts"))
{
	IoThreads threads;
	RegisterLuaTranslation();
	auto s = LuaSettings(payload_script);
	PointTranslationMap ptm;
	PointTranslationEntry pte;
	pte.PayloadCodec = ParseJSON(R"({"Type": "Lua", "Code": "function serialise(event) return 'special' end"})");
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
	RegisterLuaTranslation();
	auto s = LuaSettings(R"lua(
		function serialise(event) return tostring(event.Payload) end
		function deserialise(payload, key, hint)
			-- the key says which point it is
			return { EventType = hint.EventType, Index = hint.Index + 1000, SourcePort = "wrong", Payload = tonumber(payload) }
		end
	)lua", R"lua(
		function key(event, sender, extra) return "pt/" .. event.Index .. "/" .. event.EventType end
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
	RegisterLuaTranslation();
	{
		AsyncEngine engine(LuaSettings(R"lua(
			function serialise(event, sender, extra)
				return odc.FillTemplate("<INDEX>/<EVENTTYPE>/<PAYLOAD>/<SENDERNAME>/<POINT:x>", event, sender, {x = "ex"})
			end
		)lua"), TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(4, 1.5), "me");
		REQUIRE(engine.Wait(engine.Messages, 1));
		CHECK(Str(engine.Messages[0].Value) == "4/Analog/1.5/me/ex");
	}
	{
		AsyncEngine engine(LuaSettings(R"lua(
			function serialise(event, sender, extra)
				return odc.CBOREncode('["<INDEX>","<EVENTTYPE>"]', event, sender, extra)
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
	RegisterLuaTranslation();
	auto s = LuaSettings(R"lua(
function serialise(event, sender, extra) return "x" end
function deserialise(payload, key, hint)
	local analog = function(i, v) return { EventType = odc.EventType.Analog, Index = i, Payload = v } end
	if payload == "list" then return { analog(3, 1.5), analog(1, 2.5), analog(2, 3.5) } end
	if payload == "single" then return analog(7, 4.5) end
	if payload == "badlist" then return { analog(1, 1.5), { Index = 2 } } end
	if payload == "empty" then return {} end
	return nil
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
	RegisterLuaTranslation();
	auto s = LuaSettings(R"lua(
function serialise(event, sender, extra) return "x" end
function deserialise(payload, key, hint)
	return setmetatable({}, { __index = function(t, k) error("no reading " .. k) end })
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
	RegisterLuaTranslation();
	const std::string payload = "function serialise(event) return 'x' end";
	CHECK_THROWS_WITH(AsyncEngine(LuaSettings(payload, "odc.msTimerCallback(10, function() end) function key() return 'k' end"), TranslationEngine::Direction::Forward),
		Catch::Contains("msTimerCallback"));
	CHECK_THROWS_WITH(AsyncEngine(LuaSettings(payload, "local t = odc.Translation{} function key() return 'k' end"), TranslationEngine::Direction::Forward) , Catch::Contains("Failed to load Lua code") );
	//(a payload script has them)
	CHECK_NOTHROW(AsyncEngine(LuaSettings("odc.msTimerCallback(10, function() end) function serialise(event) return 'x' end"), TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("Serialise can hold messages back, and Flush releases them"))
{
	IoThreads threads;
	RegisterLuaTranslation();
	AsyncEngine engine(LuaSettings(R"lua(
local batch = {}
function serialise(event, sender, extra)
	batch[#batch + 1] = event.Payload
	if #batch < 3 then return nil end
	local msg = "[" .. table.concat(batch, ",") .. "]"
	batch = {}
	return msg
end
function flush()
	if #batch > 0 then
		odc.emit("flushed[" .. table.concat(batch, ",") .. "]")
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
	RegisterLuaTranslation();
	AsyncEngine engine(LuaSettings(R"lua(
function serialise(event, sender, extra)
	odc.msTimerCallback(50, function() odc.emit("late " .. event.Index, "late-key") end)
	odc.emit("now " .. event.Index)
	return nil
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
	RegisterLuaTranslation();
	auto s = LuaSettings(R"lua(
function deserialise(payload, key, hint)
	odc.msTimerCallback(30, function()
		odc.emit_events({ EventType = odc.EventType.Analog, Index = 9, Payload = 1.5 }, { seq = 7, name = "x" })
	end)
	return nil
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
	RegisterLuaTranslation();
	auto s = LuaSettings(R"lua(
function serialise(event, sender, extra, dyn, variant)
	return variant .. ":" .. tostring(dyn.seq) .. ":" .. tostring(dyn.name)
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
std::vector<std::shared_ptr<EventInfo>> DOEEvents(const std::string& doe)
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "doe";
	s.ClashDetection = KeyClashDetection::Dynamic;
	Json::Value codec(Json::objectValue);
	codec["Type"] = "Lua";
	codec["File"] = ODC_DOE_SCHEDULE_SCRIPT;
	s.DefaultPayloadCodec = codec;
	AsyncEngine engine(s, TranslationEngine::Direction::Reverse);
	engine.FeedPayload("doe", "", doe);
	if(!engine.Wait(engine.Events, 1, 1500))
		return {}
	;
	std::vector<std::shared_ptr<EventInfo>> events;
	for(auto& item : engine.Events[0].Items)
		events.push_back(item.Event);
	return events;
}

//the index and value of an AnalogOutputDouble64 event
double AO(const std::shared_ptr<EventInfo>& event, size_t expected_index)
{
	REQUIRE(event->GetEventType() == EventType::AnalogOutputDouble64);
	REQUIRE(event->GetIndex() == expected_index);
	return event->GetPayload<EventType::AnalogOutputDouble64>().first;
}

void CHECK_BO(const std::shared_ptr<EventInfo>& event, size_t expected_index)
{
	REQUIRE(event->GetEventType() == EventType::ControlRelayOutputBlock);
	CHECK(event->GetIndex() == expected_index);
	CHECK(event->GetPayload<EventType::ControlRelayOutputBlock>().functionCode == ControlCode::LATCH_ON);
}
}

TEST_CASE(SUITE("DOE message to 1815.2 schedule"))
{
	IoThreads threads;
	const std::string doe = R"json({
		"messageId": "ABCD1234", "type": "Network", "connectionPointId": "12345678901",
		"batterymRID": "12345678901aabbccddeeffgghhjjkkm",
		"creationTime": "2026-11-01T00:00:00+11:00", "publishTime": "2026-11-01T00:01:00+11:00",
		"publishDate": "2026-11-01", "intervalDuration": 300,
		"intervals": [
			{ "intervalId": 1, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 2500, "minEnergy": 180000, "maxEnergy": 180000 },
			{ "intervalId": 2, "minActivePower": -3000, "maxActivePower": 0, "targetActivePower": -1500, "stateOfEnergyWh": 160000 },
			{ "intervalId": 3, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 3000, "stateOfEnergyWh": 190000 }
		]})json";

	auto events = DOEEvents(doe);

	//header (10) + 13 steps of 4 AOs + submit + enable
	constexpr size_t steps = 13;
	REQUIRE(events.size() == 10 + 4*steps + 2);

	//the schedule starts at midnight on 2026-11-01 in +11:00, which is 13:00 UTC the day before
	const auto start_day = std::chrono::sys_days{std::chrono::year{2026}/10/31}.time_since_epoch().count();
	CHECK(AO(events[0],3000) == 1);  //schedule index
	CHECK(AO(events[1],3001) > 0);   //id
	CHECK(AO(events[2],3002) == 45); //priority
	CHECK(AO(events[3],3003) == start_day);
	CHECK(AO(events[4],3004) == 13*3600*1000);
	CHECK(AO(events[5],3005) == start_day); //stops 3 x 300 s later
	CHECK(AO(events[6],3006) == 13*3600*1000 + 900*1000);
	CHECK(AO(events[7],3007) == 0);
	CHECK(AO(events[8],3008) == 0);
	CHECK(AO(events[9],3009) == steps);

	//the step AOs: time offset, action (1 AO, 2 BO, 3 stop), index, value
	const auto Step = [&](size_t n, double offset, double action, double index, double value)
				{
					const size_t first = 10 + 4*(n-1);
					const size_t point = 3010 + 4*(n-1);
					CHECK(AO(events[first],point) == offset);
					CHECK(AO(events[first+1],point+1) == action);
					CHECK(AO(events[first+2],point+2) == index);
					CHECK(AO(events[first+3],point+3) == value);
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

	CHECK_BO(events[events.size()-2],3000); //submit
	CHECK_BO(events[events.size()-1],3001); //enable
}

TEST_CASE(SUITE("DOE message skips unchanged values and splits into schedules of 100 steps"))
{
	IoThreads threads;
	//a day of 5 minute intervals, every value changing every interval
	std::string doe = R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": [)json";
	for(int i = 1; i <= 288; i++)
		doe += std::string(i > 1 ? "," : "") + "{\"intervalId\":" + std::to_string(i) + ",\"minActivePower\":" + std::to_string(-i) + ",\"maxActivePower\":" + std::to_string(i) + ",\"targetActivePower\":" + std::to_string(i*2) + "}";
	doe += "]}";

	auto events = DOEEvents(doe);

	//3 enables + 32 intervals of 3 values + stop = 100 steps
	constexpr size_t chunk_events = 10 + 4*100 + 2;
	REQUIRE(events.size() == 9*chunk_events);
	for(size_t chunk = 0; chunk < 9; chunk++)
	{
		const auto first = chunk*chunk_events;
		CHECK(AO(events[first],3000) == chunk + 1);
		CHECK(AO(events[first+9],3009) == 100);
		CHECK_BO(events[first+chunk_events-2],3000);
		CHECK_BO(events[first+chunk_events-1],3001);
	}
	//the second schedule starts where the first stopped
	CHECK(AO(events[chunk_events+4],3004) == AO(events[6],3006));

	//a repeated value is only set when it changes
	std::string flat = R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": [
		{"intervalId":1,"maxActivePower":5000},{"intervalId":2,"maxActivePower":5000},{"intervalId":3,"maxActivePower":4000}]})json";
	events = DOEEvents(flat);
	REQUIRE(events.size() == 10 + 4*(2+2+1) + 2); //2 enables, 2 sets, stop
	CHECK(AO(events[9],3009) == 5);

	//bad messages
	CHECK(DOEEvents("not json").empty());
	CHECK(DOEEvents(R"json({"publishTime": "2026-11-01T00:01:00+11:00", "publishDate": "2026-11-01", "intervalDuration": 300, "intervals": []})json").empty());
}


TEST_CASE(SUITE("Lua file"))
{
	IoThreads threads;
	RegisterLuaTranslation();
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

TEST_CASE(SUITE("Bad scripts"))
{
	IoThreads threads;
	RegisterLuaTranslation();

	//syntax error
	CHECK_THROWS(TranslationEngine::Create(LuaSettings("function serialise( end end"), {}, TranslationEngine::Direction::Forward));

	//only has the other direction
	auto s = LuaSettings("function deserialise() end");
	CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));
	CHECK_NOTHROW(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Reverse));

	//no code at all
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "Lua"})");
	CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));

	//runtime errors are errors for that input
	{
		AsyncEngine engine(LuaSettings("function serialise() error('boom') end"), TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(1, 1), "");
		CHECK_FALSE(engine.last_ok);
		REQUIRE(engine.Wait(engine.Errors, 1));
		CHECK(engine.Errors[0].find("boom") != std::string::npos);
		CHECK(engine.Messages.empty());
	}
	//and so is a wrong return type
	{
		AsyncEngine engine(LuaSettings("function serialise() return {} end"), TranslationEngine::Direction::Forward);
		engine.Feed(MakeAnalog(1, 1), "");
		CHECK_FALSE(engine.last_ok);
		CHECK(engine.Wait(engine.Errors, 1));
	}
	{
		auto fail = LuaSettings("function deserialise() error('boom') end");
		fail.ClashDetection = KeyClashDetection::Dynamic;
		AsyncEngine engine(fail, TranslationEngine::Direction::Reverse);
		engine.FeedPayload("c", "", "x");
		CHECK_FALSE(engine.last_ok);
		CHECK(engine.Wait(engine.Errors, 1));
	}
}

TEST_CASE(SUITE("A translator is quiet once the engine is gone"))
{
	IoThreads threads;
	RegisterLuaTranslation();
	//the outputs outlive the engine, and count what arrives after it's gone
	auto messages = std::make_shared<std::atomic<int>>(0);
	auto late = std::make_shared<std::atomic<int>>(0);
	auto gone = std::make_shared<std::atomic<bool>>(false);
	{
		auto engine = TranslationEngine::Create(LuaSettings(R"lua(
function serialise(event) odc.msTimerCallback(100, function() odc.emit("late") end) return "x" end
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

extern "C" int odc_load_conversion_script(const char* path, char* error, size_t error_size);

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
	char error[512] = "";
	REQUIRE(odc_load_conversion_script(file.c_str(), error, sizeof(error)) == 0);
	CHECK(odc_load_conversion_script(file.c_str(), error, sizeof(error)) != 0); //the names are taken
	CHECK(std::string(error).find("already registered") != std::string::npos);
	CHECK(odc_load_conversion_script("/no/such/script.lua", error, sizeof(error)) != 0);
	CHECK(std::string(error).find("Can't read") != std::string::npos);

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
