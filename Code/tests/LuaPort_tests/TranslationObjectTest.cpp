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
 * TranslationObjectTest.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  Tests of odc.Translation: real Lua scripts in a LuaPort. The engine runs its codecs on the io service's threads, so results arrive after the call.
 */
#include "NetTestHelpers.h"
#include "../PluginHelpers.h"

#define SUITE(name) "LuaTranslationObjectTestSuite - " name

using namespace nettest;

namespace
{
//the point map and codecs of the C API's translation test
const char* const PointConfig = R"lua(
local cfg = {
	DefaultChannel = "chan",
	Codecs = { value = {Type = "Template", Template = "<PAYLOAD>"}, key = {Type = "Template", Template = "pt/<EVENTTYPE>/<INDEX>"} },
	DefaultPayloadCodec = "value",
	DefaultKeyCodec = "key",
	PointTranslationMap = { Analog = { {Range = {Start = 1, Stop = 3}}, {Index = 9, Channel = "other"} } }
}
local function analog(index, value) return {EventType = odc.EventType.Analog, Index = index, SourcePort = "src", Payload = value} end
)lua";

//a batch codec with an envelope (a sequence number) and a short variant; its items say what they are, so they can be read back
//(without a key, a message is read by the fallback deserialiser, which dynamic key clash detection makes)
const char* const BatchConfig = R"lua(
local cfg = [[{
	"Codecs": { "batch": { "Type": "JSON", "Envelope": {"seq": "<DYN:seq>", "points": "<ITEMS>"},
		"Item": {"t": "<EVENTTYPE>", "i": "<INDEX>", "v": "<PAYLOAD>"},
		"Variants": {"short": {"Item": {"i": "<INDEX>"}}} } },
	"DefaultPayloadCodec": "batch", "KeyClashDetection": "DYNAMIC" }]]
local function analog(index, value) return {EventType = odc.EventType.Analog, Index = index, SourcePort = "src", Payload = value} end
)lua";
}

TEST_CASE(SUITE("Events to messages and back again, and the order of the callbacks"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
local order = {}
function Enable()
	t = assert(odc.Translation{ config = cfg,
		on_message = function(self, m)
			order[#order+1] = "message"
			report("message", table.concat({m.channel, m.key, m.value, m.variant, tostring(m.cookie)}, "|"))
			assert(self:deserialise(m.channel, m.key, m.value, nil, "back"))
		end,
		on_events = function(self, events, dynamic, cookie)
			order[#order+1] = "events"
			local e = events[1]
			report("events", #events..","..tostring(e.EventType == odc.EventType.Analog)..","..e.Index..","..e.Payload..","..tostring(self == t)..","..tostring(cookie))
			report("order", table.concat(order, ","))
		end })
	report("channels", table.concat(t:channels(), ","))
	report("mapped", tostring(t:is_mapped(analog(2, 1)))..","..tostring(t:is_mapped(analog(5, 1))))
	assert(t:serialise(analog(2, 12.5), "sender", nil, nil, "cookie1"))
	order[#order+1] = "after_feed"
end
)lua");
	h.Enable();
	CHECK(h.Expect("channels") == "chan,other");
	CHECK(h.Expect("mapped") == "true,false");
	CHECK(h.Expect("message") == "chan|pt/Analog/2|12.5||cookie1");
	CHECK(h.Expect("events") == "1,true,2,12.5,true,back");
	//no callback is made from inside the call that caused it
	CHECK(h.Expect("order") == "after_feed,message,events");
	h.Destroy();
}

TEST_CASE(SUITE("A message that doesn't match, and one that can't be read"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
function Enable()
	t = assert(odc.Translation{ config = cfg, direction = "reverse",
		on_events = function(self, events) report("events", #events) end,
		on_error = function(self, err) report("error", err) end })
	local r, e = t:deserialise("chan", "pt/Analog/77", "1")
	report("nomatch", tostring(r)..","..tostring(e))
	r, e = t:deserialise("chan", "pt/Analog/2", "not a number")
	report("garbage", tostring(r))
	assert(t:deserialise("chan", "pt/Analog/3", "7.5"))
end
)lua");
	h.Enable();
	CHECK(h.Expect("nomatch") == "false,no_match");
	CHECK(h.Expect("garbage") == "true");
	CHECK_FALSE(h.Expect("error").empty());
	CHECK(h.Expect("events") == "1");
	h.Destroy();
}

TEST_CASE(SUITE("Options are checked"))
{
	LuaHarness h(R"lua(
local function try(o) local t, e = odc.Translation(o); return tostring(t)..":"..tostring(e) end
function Enable()
	report("not_table", try(1))
	report("no_config", try({}))
	report("typo", try({config = {}, colour = "red"}))
	report("direction", try({config = {}, direction = "sideways"}))
	report("callback", try({config = {}, on_message = 1}))
	report("not_json", try({config = "not json"}))
	report("function", try({config = {Codecs = function() end}}))
	report("mixed", try({config = {1, 2, a = 3}}))
	report("bad_config", try({config = {DefaultKeyCodec = {Type = "Template", Template = "<TIMESTAMP>"}}, direction = "forward"}))
	local t, e = odc.Translation{config = {}, direction = "forward"}
	report("ok", tostring(t ~= nil)..","..tostring(e))
	t:close()
end
)lua");
	h.Enable();
	CHECK(h.Expect("not_table") == "nil:invalid_options: options");
	CHECK(h.Expect("no_config") == "nil:invalid_options: config");
	CHECK(h.Expect("typo") == "nil:invalid_options: colour");
	CHECK(h.Expect("direction") == "nil:invalid_options: direction");
	CHECK(h.Expect("callback") == "nil:invalid_options: on_message");
	CHECK(h.Expect("not_json").rfind("nil:config: not valid JSON",0) == 0);
	CHECK(h.Expect("function").rfind("nil:config: a function has no JSON form",0) == 0);
	CHECK(h.Expect("mixed").rfind("nil:config: a table mixes",0) == 0);
	CHECK(h.Expect("bad_config").rfind("nil:config: ",0) == 0);
	CHECK(h.Expect("ok") == "true,nil");
	h.Destroy();
}

TEST_CASE(SUITE("A JSON config, dynamic values, variants and the envelope of a message"))
{
	LuaHarness h(std::string(BatchConfig)+R"lua(
function Enable()
	t = assert(odc.Translation{ config = cfg,
		on_message = function(self, m) report("msg_"..m.variant, m.value) end,
		on_events = function(self, events, dyn) report("events", #events..","..events[1].Index..","..events[1].Payload..","..dyn.seq) end,
		on_error = function(self, err) report("error", err) end })
	assert(t:serialise(analog(4, 1.5), "", {seq = 42}))
	assert(t:serialise(analog(4, 1.5), "", {seq = 42}, "short"))
	report("bad_dynamic", tostring(select(2, t:serialise(analog(4, 1.5), "", {seq = {}}))))
	report("bad_cookie", tostring(select(2, t:serialise(analog(4, 1.5), "", nil, nil, {}))))
	report("bad_event", tostring(select(2, t:serialise({}))))
	assert(t:deserialise("", nil, '{"points":[{"t":"Analog","i":4,"v":1.5}],"seq":7}'))
end
)lua");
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
local cfg = {
	DefaultChannel = "chan", KeyClashDetection = "DYNAMIC", DefaultPayloadCodec = "lua",
	Codecs = { lua = {Type = "Lua", Code = [[
function deserialise(payload, key)
	odc.emit_events{items = {{event = {EventType = odc.EventType.Analog, Index = 1, Payload = 1.5},
		on_status = function(status) odc.emit_message{payload = "status " .. status} end}}}
end
function serialise(context) end
]]} }
}
function Enable()
	t = assert(odc.Translation{ config = cfg, direction = "both",
		on_message = function(self, m) report("message", m.value) end,
		on_events = function(self, events, dynamic, cookie, callbacks)
			report("events", #events .. "," .. tostring(cookie) .. "," .. type(callbacks[1]))
			-- (what odc.PublishEvent(events[1], callbacks[1]) does when a subscriber answers)
			callbacks[1](odc.CommandStatus.TIMEOUT)
		end })
	assert(t:deserialise("chan", nil, "x"))
end
)lua");
	h.Enable();
	CHECK(h.Expect("events") == "1,nil,function");
	CHECK(h.Expect("message") == "status 1");
	h.Destroy();
}

TEST_CASE(SUITE("drain() calls back when what was fed has been processed"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
local count = 0
function Enable()
	t = assert(odc.Translation{ config = cfg, direction = "forward", on_message = function() count = count + 1 end })
	for i = 1, 3 do assert(t:serialise(analog(i, i))) end
	assert(t:drain(function(self) report("drained", count..","..tostring(self == t)) end))
	report("bad_drain", tostring(select(2, t:drain(1))))
end
)lua");
	h.Enable();
	CHECK(h.Expect("bad_drain") == "invalid_options: callback");
	CHECK(h.Expect("drained") == "3,true");
	h.Destroy();
}

TEST_CASE(SUITE("close(): nothing more is called, and the methods say so"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
function Enable()
	t = assert(odc.Translation{ config = cfg, direction = "forward",
		on_message = function() report("message", "after close") end })
	assert(t:serialise(analog(1, 1)))
	assert(t:close())
	assert(t:close())
	report("feed", tostring(select(2, t:serialise(analog(1, 1)))))
	report("payload", tostring(select(2, t:deserialise("chan", nil, "x"))))
	report("channels", tostring(select(2, t:channels())))
	report("drain", tostring(select(2, t:drain(function() end))))
end
)lua");
	h.Enable();
	CHECK(h.Expect("feed") == "closed");
	CHECK(h.Expect("payload") == "closed");
	CHECK(h.Expect("channels") == "closed");
	CHECK(h.Expect("drain") == "closed");
	CHECK(h.NoReport("message",300ms));
	h.Destroy();
}

TEST_CASE(SUITE("Callbacks set with on(); a callback that fails is logged and the next is still made"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
local n = 0
function Enable()
	t = assert(odc.Translation{ config = cfg, direction = "forward" })
	assert(t:on("message", function(self, m)
		n = n + 1
		if n == 1 then error("boom") end
		report("second", m.key)
	end))
	report("bad_on", tostring(select(2, t:on("nonsense", function() end))))
	assert(t:serialise(analog(1, 1)))
	assert(t:drain(function() assert(t:serialise(analog(2, 2))) end))
end
)lua");
	h.Enable();
	CHECK(h.Expect("bad_on") == "invalid_options: nonsense");
	CHECK(h.Expect("second") == "pt/Analog/2");
	CHECK(h.capture->Has("boom"));
	h.Destroy();
}

TEST_CASE(SUITE("A port destroyed with an engine still open tears it down"))
{
	LuaHarness h(std::string(PointConfig)+R"lua(
function Enable()
	t = assert(odc.Translation{ config = cfg, on_message = function() report("message", "x") end })
	report("made", tostring(t:is_mapped(analog(1, 1))))
end
)lua");
	h.Enable();
	CHECK(h.Expect("made") == "true");
	CHECK(TranslationObjectCount() == 1);
	h.Destroy();
	CHECK(TranslationObjectCount() == 0);
}
