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
 * LuaPortTranslationTest.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  Tests of a LuaPort's translation: real Lua scripts in a LuaPort, whose config defines translation. The engine runs its codecs on the io service's threads,
 *  so results arrive after the call.
 */
#include "NetTestHelpers.h"
#include "../PluginHelpers.h"

#define SUITE(name) "LuaPortTranslationTestSuite - " name

using namespace nettest;

namespace
{
Json::Value Conf(const std::string& json)
{
	Json::Value conf;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(json);
	REQUIRE(Json::parseFromStream(builder, ss, &conf, &errs));
	return conf;
}

//the point map and codecs of the C API's translation test
const char* const PointConfig = R"json({
	"DefaultChannel" : "chan",
	"Codecs" : { "value" : {"Type" : "Template", "Template" : "<PAYLOAD>"}, "key" : {"Type" : "Template", "Template" : "pt/<EVENTTYPE>/<INDEX>"} },
	"DefaultPayloadCodec" : "value",
	"DefaultKeyCodec" : "key",
	"PointTranslationMap" : { "Analog" : [ {"Range" : {"Start" : 1, "Stop" : 3}}, {"Index" : 9, "Channel" : "other"} ] }
})json";

//a batch codec with an envelope (a sequence number) and a short variant; its items say what they are, so they can be read back
//(without a key, a message is read by the fallback deserialiser, which dynamic key clash detection makes)
const char* const BatchConfig = R"json({
	"Codecs" : { "batch" : { "Type" : "JSON", "Envelope" : {"seq" : "<DYN:seq>", "points" : "<ITEMS>"},
		"Item" : {"t" : "<EVENTTYPE>", "i" : "<INDEX>", "v" : "<PAYLOAD>"},
		"Variants" : {"short" : {"Item" : {"i" : "<INDEX>"}}} } },
	"DefaultPayloadCodec" : "batch", "KeyClashDetection" : "DYNAMIC" })json";

const char* const Analog = R"lua(
local function analog(index, value) return {EventType = odc.EventType.Analog, Index = index, SourcePort = "src", Payload = value} end
)lua";
}

TEST_CASE(SUITE("Events to messages and back again, and the order of the callbacks"))
{
	LuaHarness h(std::string(Analog)+R"lua(
local order = {}
function Serialised(m)
	order[#order+1] = "message"
	report("message", table.concat({m.channel, m.key, m.value, m.variant, tostring(m.cookie)}, "|"))
	assert(odc.Deserialise(m.channel, m.key, m.value, nil, "back"))
end
function Deserialised(events, dynamic, cookie)
	order[#order+1] = "events"
	local e = events[1]
	report("events", #events..","..tostring(e.EventType == odc.EventType.Analog)..","..e.Index..","..e.Payload..","..tostring(cookie))
	report("order", table.concat(order, ","))
end
function Build()
	report("channels", table.concat(odc.TranslationChannels(), ","))
end
function Enable()
	report("mapped", tostring(odc.IsMapped(analog(2, 1)))..","..tostring(odc.IsMapped(analog(5, 1))))
	assert(odc.Serialise(analog(2, 12.5), "sender", nil, nil, "cookie1"))
	order[#order+1] = "after_feed"
end
function Disable() end
function Event() end
)lua",Conf(PointConfig));
	h.Enable();
	CHECK(h.Expect("channels") == "chan,other");
	CHECK(h.Expect("mapped") == "true,false");
	CHECK(h.Expect("message") == "chan|pt/Analog/2|12.5||cookie1");
	CHECK(h.Expect("events") == "1,true,2,12.5,back");
	//no callback is made from inside the call that caused it
	CHECK(h.Expect("order") == "after_feed,message,events");
	h.Destroy();
}

TEST_CASE(SUITE("The globals that the script has say which way: and a message that doesn't match, or can't be read"))
{
	LuaHarness h(R"lua(
function Deserialised(events) report("events", #events) end
function TranslationError(err) report("error", err) end
function Build() end
function Disable() end
function Event() end
function Enable()
	local r, e = odc.Deserialise("chan", "pt/Analog/77", "1")
	report("nomatch", tostring(r)..","..tostring(e))
	r, e = odc.Deserialise("chan", "pt/Analog/2", "not a number")
	report("garbage", tostring(r))
	assert(odc.Deserialise("chan", "pt/Analog/3", "7.5"))
	-- (only Deserialised is defined: a reverse engine)
	report("serialise", tostring(select(2, odc.Serialise({EventType = odc.EventType.Analog, Index = 2, SourcePort = "src", Payload = 1}))))
end
)lua",Conf(PointConfig));
	h.Enable();
	CHECK(h.Expect("nomatch") == "false,no_match");
	CHECK(h.Expect("garbage") == "true");
	CHECK_FALSE(h.Expect("error").empty());
	CHECK(h.Expect("events") == "1");
	CHECK(h.Expect("serialise").find("doesn't take serialised messages") != std::string::npos);
	h.Destroy();
}

TEST_CASE(SUITE("A port without translation config has no engine"))
{
	LuaHarness h(R"lua(
function Build() end
function Disable() end
function Event() end
function Enable()
	report("serialise", tostring(select(2, odc.Serialise({EventType = odc.EventType.Analog, Index = 2, SourcePort = "src", Payload = 1}))))
	report("channels", tostring(select(2, odc.TranslationChannels())))
end
)lua");
	h.Enable();
	CHECK(h.Expect("serialise").find("no translation") != std::string::npos);
	CHECK(h.Expect("channels").find("no translation") != std::string::npos);
	h.Destroy();
}

TEST_CASE(SUITE("A JSON config, dynamic values, variants and the envelope of a message"))
{
	LuaHarness h(std::string(Analog)+R"lua(
function Serialised(m) report("msg_"..m.variant, m.value) end
function Deserialised(events, dyn) report("events", #events..","..events[1].Index..","..events[1].Payload..","..dyn.seq) end
function TranslationError(err) report("error", err) end
function Build() end
function Disable() end
function Event() end
function Enable()
	assert(odc.Serialise(analog(4, 1.5), "", {seq = 42}))
	assert(odc.Serialise(analog(4, 1.5), "", {seq = 42}, "short"))
	report("bad_dynamic", tostring(select(2, odc.Serialise(analog(4, 1.5), "", {seq = {}}))))
	report("bad_cookie", tostring(select(2, odc.Serialise(analog(4, 1.5), "", nil, nil, {}))))
	report("bad_event", tostring(select(2, odc.Serialise({}))))
	assert(odc.Deserialise("", nil, '{"points":[{"t":"Analog","i":4,"v":1.5}],"seq":7}'))
end
)lua",Conf(BatchConfig));
	h.Enable();
	CHECK(h.Expect("msg_") == R"({"points":[{"i":4,"t":"Analog","v":1.5}],"seq":42})");
	CHECK(h.Expect("msg_short") == R"({"points":[{"i":4}],"seq":42})");
	CHECK(h.Expect("bad_dynamic") == "invalid_options: dynamic");
	CHECK(h.Expect("bad_cookie") == "invalid_options: cookie");
	CHECK(h.Expect("bad_event") == "invalid_options: event");
	CHECK(h.Expect("events") == "1,4,1.5,7");
	h.Destroy();
}

TEST_CASE(SUITE("A status callback gives the result of a published event to the codec that waits for it"))
{
	LoadTranslationPlugin("LuaCodecs");
	LuaHarness h(R"lua(
function Serialised(m) report("message", m.value) end
function Deserialised(events, dynamic, cookie, callbacks)
	report("events", #events .. "," .. tostring(cookie) .. "," .. type(callbacks[1]))
	-- (what odc.PublishEvent(events[1], callbacks[1]) does when a subscriber answers)
	callbacks[1](odc.CommandStatus.TIMEOUT)
end
function Build() end
function Disable() end
function Event() end
function Enable()
	assert(odc.Deserialise("chan", nil, "x"))
end
)lua",Conf(R"json({
	"DefaultChannel" : "chan", "KeyClashDetection" : "DYNAMIC", "DefaultPayloadCodec" : "lua",
	"Codecs" : { "lua" : {"Type" : "Lua", "Code" : "function deserialise(payload, key) odc.emit_events{items = {{event = {EventType = odc.EventType.Analog, Index = 1, Payload = 1.5}, on_status = function(status) odc.emit_message{payload = 'status ' .. status} end}}} end function serialise(context) end"} }
})json"));
	h.Enable();
	CHECK(h.Expect("events") == "1,nil,function");
	CHECK(h.Expect("message") == "status 1");
	h.Destroy();
}

TEST_CASE(SUITE("Disable() is called once what was fed has been serialised and its messages made"))
{
	LuaHarness h(std::string(Analog)+R"lua(
local count = 0
function Serialised() count = count + 1 end
function Build() end
function Event() end
function Enable()
	for i = 1, 3 do assert(odc.Serialise(analog(i, i))) end
end
function Disable() report("disabled", count) end
)lua",Conf(PointConfig));
	h.Enable();
	h.Disable();
	CHECK(h.Expect("disabled") == "3");
	h.Destroy();
}

TEST_CASE(SUITE("A script's error in a callback is logged and the next is still made"))
{
	LuaHarness h(std::string(Analog)+R"lua(
local n = 0
function Serialised(m)
	n = n + 1
	if n == 1 then error("boom") end
	report("second", m.key)
end
function Build() end
function Disable() end
function Event() end
function Enable()
	assert(odc.Serialise(analog(1, 1)))
	odc.msTimerCallback(100, function() assert(odc.Serialise(analog(2, 2))) end)
end
)lua",Conf(PointConfig));
	h.Enable();
	CHECK(h.Expect("second") == "pt/Analog/2");
	CHECK(h.capture->Has("boom"));
	h.Destroy();
}
