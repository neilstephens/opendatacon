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
 *  Tests for the Lua translation method (registered by LuaWrappers)
 */

#include <Lua/Translation.h>
#include <opendatacon/TranslationEngine.h>
#include <opendatacon/CBORTranslation.h>
#include <catch.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace odc;

#define SUITE(name) "LuaTranslationTestSuite - " name

namespace
{
std::shared_ptr<EventInfo> MakeAnalog(size_t index, double value, const std::string& source = "SrcPort")
{
	auto event = std::make_shared<EventInfo>(EventType::Analog, index, source, QualityFlags::ONLINE, 1700000000123);
	event->SetPayload<EventType::Analog>(std::move(value));
	return event;
}

std::string Str(const std::vector<uint8_t>& v)
{
	return std::string(v.begin(), v.end());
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

PointTranslationMap EmptyPTM()
{
	return PointTranslationMap();
}
}

TEST_CASE(SUITE("Serialise and deserialise"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLua = payload_script;

	PointTranslationMap ptm;
	PointTranslationEntry pte;
	pte.ExtraFields["Tag"] = "special";
	ptm[{"",2,EventType::Analog}] = pte;

	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Both);

	auto msg = engine->Serialise(MakeAnalog(1, 2.5), "snd");
	CHECK(Str(msg.Value) == "idx=1;val=2.5;by=snd;tag=none");
	msg = engine->Serialise(MakeAnalog(2, 2.5), "snd");
	CHECK(Str(msg.Value) == "idx=2;val=2.5;by=snd;tag=special");

	//literal (empty) default key, so the reverse lookup works
	bool matched = false;
	auto event = engine->Deserialise("c", msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), &matched);
	CHECK(matched);
	REQUIRE(event);
	CHECK(event->GetIndex() == 2);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetPayload<EventType::Analog>() == 2.5);
	CHECK(event->GetTimestamp() == 12345);

	//script returns nil for garbage
	std::string garbage = "garbage";
	CHECK(engine->Deserialise("c", msg.Key.data(), msg.Key.size(), reinterpret_cast<const uint8_t*>(garbage.data()), garbage.size()) == nullptr);
}

TEST_CASE(SUITE("Per point scripts"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLua = payload_script;
	PointTranslationMap ptm;
	PointTranslationEntry pte;
	pte.Lua = R"lua(function serialise(event) return "special" end)lua";
	ptm[{"",2,EventType::Analog}] = pte;
	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward);
	CHECK(Str(engine->Serialise(MakeAnalog(2, 1), "").Value) == "special");
	CHECK(Str(engine->Serialise(MakeAnalog(3, 1), "").Value) == "idx=3;val=1.0;by=;tag=none");
}

TEST_CASE(SUITE("Lua key with hint"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.KeyMethod = KeyTranslationMethod::Lua;
	s.DefaultKeyLua = R"lua(
		function key(event, sender, extra) return "pt/" .. event.Index .. "/" .. event.EventType end
	)lua";
	s.DefaultLua = R"lua(
		function serialise(event) return tostring(event.Payload) end
		function deserialise(payload, key, hint)
			-- the key says which point it is
			return { EventType = hint.EventType, Index = hint.Index + 1000, SourcePort = "wrong", Payload = tonumber(payload) }
		end
	)lua";

	PointTranslationMap ptm;
	for(size_t i : {1,2,3})
		ptm[{"",i,EventType::Analog}] = PointTranslationEntry();

	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Both);

	auto msg = engine->Serialise(MakeAnalog(2, 4.5), "");
	CHECK(Str(msg.Key) == "pt/2/"+std::to_string(static_cast<int>(EventType::Analog)));

	auto event = engine->Deserialise("c", msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 2); //the key wins over what the script returned
	CHECK(event->GetPayload<EventType::Analog>() == 4.5);
}

TEST_CASE(SUITE("Wrapper functions in scripts"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLua = R"lua(
		function serialise(event, sender, extra)
			return odc.FillTemplate("<INDEX>/<EVENTTYPE>/<PAYLOAD>/<SENDERNAME>/<POINT:x>", event, sender, {x = "ex"})
		end
	)lua";
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);
	CHECK(Str(engine->Serialise(MakeAnalog(4, 1.5), "me").Value) == "4/Analog/1.500000/me/ex");

	s.DefaultLua = R"lua(
		function serialise(event, sender, extra)
			return odc.CBOREncode('["INDEX","EVENTTYPE"]', event, sender, extra)
		end
	)lua";
	engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);
	auto direct = CBORSerialiser(R"(["INDEX","EVENTTYPE"])").Serialise(MakeAnalog(4, 1.5), "me", {});
	CHECK(engine->Serialise(MakeAnalog(4, 1.5), "me").Value == direct);
}


TEST_CASE(SUITE("Deserialise a list of events"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.ClashDetection = KeyClashDetection::Dynamic; //any message is deserialised by the default
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLua = R"lua(
function serialise(event, sender, extra) return "x" end
function deserialise(payload, key, hint)
	local analog = function(i, v) return { EventType = odc.EventType.Analog, Index = i, Payload = v } end
	if payload == "list" then return { analog(3, 1.5), analog(1, 2.5), analog(2, 3.5) } end
	if payload == "single" then return analog(7, 4.5) end
	if payload == "badlist" then return { analog(1, 1.5), { Index = 2 } } end
	if payload == "empty" then return {} end
	return nil
end
)lua";
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Reverse);
	const auto All = [&](const std::string& payload, bool* matched = nullptr)
			     {
				     return engine->DeserialiseAll("c", nullptr, 0, reinterpret_cast<const uint8_t*>(payload.data()), payload.size(), matched);
			     };

	bool matched = false;
	auto events = All("list", &matched);
	CHECK(matched);
	REQUIRE(events.size() == 3);
	CHECK(events[0]->GetIndex() == 3);
	CHECK(events[1]->GetIndex() == 1);
	CHECK(events[2]->GetIndex() == 2);
	CHECK(events[2]->GetPayload<EventType::Analog>() == 3.5);

	events = All("single");
	REQUIRE(events.size() == 1);
	CHECK(events[0]->GetIndex() == 7);

	//all or nothing
	CHECK(All("badlist").empty());
	CHECK(All("empty").empty());
	CHECK(All("nothing").empty());

	//the single event call gets the first
	std::string list = "list";
	auto first = engine->Deserialise("c", nullptr, 0, reinterpret_cast<const uint8_t*>(list.data()), list.size());
	REQUIRE(first);
	CHECK(first->GetIndex() == 3);
}

TEST_CASE(SUITE("Serialise can defer the message"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLua = R"lua(
local batch = {}
function serialise(event, sender, extra)
	batch[#batch + 1] = event.Payload
	if #batch < 3 then return nil end
	local msg = "[" .. table.concat(batch, ",") .. "]"
	batch = {}
	return msg
end
function deserialise(payload, key, hint) return nil end
)lua";
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);

	auto msg = engine->Serialise(MakeAnalog(1, 1.5), "snd");
	CHECK(msg.Deferred);
	msg = engine->Serialise(MakeAnalog(1, 2.5), "snd");
	CHECK(msg.Deferred);
	msg = engine->Serialise(MakeAnalog(1, 3.5), "snd");
	CHECK_FALSE(msg.Deferred);
	CHECK(Str(msg.Value) == "[1.5,2.5,3.5]");
	CHECK(engine->Serialise(MakeAnalog(1, 4.5), "snd").Deferred);
}

namespace
{
std::vector<std::shared_ptr<EventInfo>> DOEEvents(const std::string& doe)
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.DefaultChannel = "doe";
	s.ClashDetection = KeyClashDetection::Dynamic;
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLuaFile = ODC_DOE_SCHEDULE_SCRIPT;
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Reverse);
	return engine->DeserialiseAll("doe", nullptr, 0, reinterpret_cast<const uint8_t*>(doe.data()), doe.size());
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
	RegisterLuaTranslation();
	auto file = (std::filesystem::temp_directory_path() / "odc_lua_translation_test.lua").string();
	{
		std::ofstream f(file);
		f << payload_script;
	}
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::Lua;
	s.DefaultLuaFile = file;
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);
	CHECK(Str(engine->Serialise(MakeAnalog(1, 1), "x").Value) == "idx=1;val=1.0;by=x;tag=none");
	std::filesystem::remove(file);

	s.DefaultLuaFile = file; //gone
	CHECK_THROWS(TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward));
}

TEST_CASE(SUITE("Bad scripts"))
{
	RegisterLuaTranslation();
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::Lua;

	//syntax error
	s.DefaultLua = "function serialise( end end";
	CHECK_THROWS(TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward));

	//only has the other direction
	s.DefaultLua = "function deserialise() end";
	CHECK_THROWS(TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward));
	CHECK_NOTHROW(TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Reverse));

	//runtime errors are exceptions on serialise
	s.DefaultLua = "function serialise() error('boom') end";
	auto engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);
	CHECK_THROWS(engine->Serialise(MakeAnalog(1, 1), ""));

	//and wrong return type
	s.DefaultLua = "function serialise() return {} end";
	engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Forward);
	CHECK_THROWS(engine->Serialise(MakeAnalog(1, 1), ""));

	//deserialise errors are just nullptr
	s.DefaultLua = "function deserialise() error('boom') end";
	engine = TranslationEngine::Create(s, EmptyPTM(), TranslationEngine::Direction::Reverse);
	std::string val = "x";
	CHECK(engine->Deserialise("", nullptr, 0, reinterpret_cast<const uint8_t*>(val.data()), val.size()) == nullptr);
}
