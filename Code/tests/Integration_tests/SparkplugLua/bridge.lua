-- opendatacon
--
--
--	Copyright (c) 2014:
--
--		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
--		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
--
--	Licensed under the Apache License, Version 2.0 (the "License");
--	you may not use this file except in compliance with the License.
--	You may obtain a copy of the License at
--
--		http://www.apache.org/licenses/LICENSE-2.0
--
--	Unless required by applicable law or agreed to in writing, software
--	distributed under the License is distributed on an "AS IS" BASIS,
--	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
--	See the License for the specific language governing permissions and
--	limitations under the License.
-- bridge.lua
--
--  Author: Neil Stephens

-- A stand-in for the MQTT broker between the edge node and the host: two TCP listeners (a socket server takes one connection at a time), one for each.
-- It keeps what the MQTT broker does that Sparkplug depends on: subscriptions, the retained STATE message, and the will that is published when a
-- connection ends without a clean disconnect. The test controls it with OctetString events: "cut <edge|host>" (end the connection without a clean
-- disconnect), "drop <edge|host> <text in the topic>" (drop the next message from there with that in its topic) and "replay_old_will <edge|host>".
-- Configuration: EdgePort, HostPort.
local C = dofile(odc.GetPath.ScriptDir().."/sparkplug_common.lua")
local cfg = odc.Config

local sides = { edge = { name = "edge", subs = {}, wills = {} }, host = { name = "host", subs = {}, wills = {} } }
local retained = {}
local drop = nil

local function other(name)
	return name == "edge" and "host" or "edge"
end

local function matches(filter, topic)
	if filter:sub(-1) == "#" then
		return topic:sub(1, #filter - 1) == filter:sub(1, -2)
	end
	return filter == topic
end

local function deliver(to, topic, payload)
	local s = sides[to]
	if not (s.sock and s.up) then return end
	for _, f in ipairs(s.subs) do
		if matches(f, topic) then
			s.sock:write(C.Frame("P", topic, payload))
			return
		end
	end
end

local function publish(from, topic, payload)
	if topic == C.StateTopic then retained[topic] = payload end
	if drop and drop.side == from and topic:find(drop.text, 1, true) then
		C.Report("bridge_dropped", topic)
		drop = nil
		return
	end
	deliver(other(from), topic, payload)
end

local function on_frame(s, f)
	if f.kind == "C" then
		s.will = { topic = f.topic, payload = f.payload }
		s.wills[#s.wills + 1] = s.will
	elseif f.kind == "S" then
		s.subs[#s.subs + 1] = f.topic
		for topic, payload in pairs(retained) do
			if matches(f.topic, topic) then s.sock:write(C.Frame("P", topic, payload)) end
		end
	elseif f.kind == "P" then
		publish(s.name, f.topic, f.payload)
	elseif f.kind == "D" then
		s.will = nil
	end
end

local listen
function listen(name, port)
	local s = sides[name]
	s.sock = odc.TCPSocket{ server = true, port = port, auto_reopen = true,
		on_open = function()
			s.up = true
			s.subs = {}
			s.will = nil
			s.reader = C.Reader()
			C.Report("bridge_connected", name)
		end,
		on_data = function(_, data)
			for _, f in ipairs(s.reader:push(data)) do on_frame(s, f) end
		end,
		on_close = function()
			s.up = false
			if s.will then
				local w = s.will
				s.will = nil
				C.Report("bridge_will", name)
				publish(name, w.topic, w.payload)
			end
			C.Report("bridge_closed", name)
			-- a socket that was closed doesn't listen again
			if s.relisten then
				s.relisten = false
				listen(name, port)
			end
		end }
	assert(s.sock:open())
end

function Build() end

function Enable()
	listen("edge", cfg.EdgePort)
	listen("host", cfg.HostPort)
end

function Disable()
	for _, s in pairs(sides) do
		if s.sock then s.sock:close() end
		s.sock = nil
		s.up = false
	end
end

function Event(e, sender, cb)
	if e.EventType == odc.EventType.OctetString then
		local cmd, side, text = tostring(e.Payload):match("^(%S+)%s*(%S*)%s*(.*)$")
		local s = sides[side]
		if cmd == "cut" and s and s.sock and s.up then
			s.relisten = true
			s.sock:close()
		elseif cmd == "drop" and s then
			drop = { side = side, text = text }
		elseif cmd == "replay_old_will" and s and #s.wills >= 2 then
			local w = s.wills[#s.wills - 1]
			C.Report("bridge_replay", w.topic)
			deliver(other(side), w.topic, w.payload)
		end
	end
	cb(odc.CommandStatus.SUCCESS)
end
