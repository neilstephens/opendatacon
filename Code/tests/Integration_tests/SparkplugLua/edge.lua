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
-- edge.lua
--
--  Author: Neil Stephens

-- A Sparkplug B edge node, as the MQTT port's Sparkplug mode would be, but over a TCP connection to the bridge. All it uses of ODC are odc.Translation
-- (the builtin Sparkplug B codecs: the node's messages and the device's) and the events of the port. Configuration: Bridge (the TCP port).
--
-- The session: connect (with the will: NDEATH with this session's bdSeq), subscribe to the host's STATE and to its own NCMD, and wait for the host to be
-- online before the birth (NBIRTH with seq 0, then a DBIRTH for each point, then DDATA as events come, seq counting up and wrapping at 256).
-- A rebirth (an NCMD from the host, the host coming back, a point that wasn't in the birth) is a birth again. A clean Disable() says NDEATH itself.
local C = dofile(odc.GetPath.ScriptDir().."/sparkplug_common.lua")
local cfg = odc.Config

local bdSeq = -1 -- counts up for each connection, over Disable() and Enable() too
local seq = 0
local online = false -- we have published our birth, and the host is there
local host_state = nil -- "ONLINE", "OFFLINE" or nil, from the STATE messages
local stopping = false
local engine, sock, reader
local values = {} -- the last event of each point
local birthed = {} -- the points that the birth had

local function send(kind, topic, payload)
	if sock and sock:is_open() then sock:write(C.Frame(kind, topic, payload)) end
end

local function serialise(event, variant, dynamic, cookie)
	local ok, err = engine:serialise(event, "", dynamic, variant, cookie)
	if not ok then
		odc.log.error("Edge: serialise "..variant..": "..tostring(err))
		C.Report("edge_error", err)
	end
end

local function next_seq()
	local s = seq
	seq = (seq + 1) % 256
	return s
end

local function birth()
	seq = 0
	birthed = {}
	serialise(C.NodeEvent(), "nbirth", { bdSeq = bdSeq, seq = next_seq() }, "nbirth")
	for _, p in ipairs(C.Points) do
		local e = values[C.PointKey({ EventType = odc.EventType[p.Type], Index = p.Index })]
		if e then
			serialise(e, "birth", { seq = next_seq() }, "birth")
			birthed[C.PointKey(e)] = true
		end
	end
	online = true
	C.Report("edge_birth", "bdSeq="..bdSeq)
end

local function on_state(payload)
	if payload == "ONLINE" then
		if host_state == "OFFLINE" then C.Report("edge_host_back") end
		if not online then birth() end
		host_state = "ONLINE"
	elseif payload == "OFFLINE" then
		host_state = "OFFLINE"
		online = false
		C.Report("edge_host_offline")
	end
end

local function on_message(_, m)
	if m.cookie == "will" then
		send("C", m.key, m.value)
		send("S", C.StateTopic)
		send("S", C.Topic("NCMD"))
	else
		send("P", m.key, m.value)
	end
end

local function on_events(_, _, dynamic, cookie)
	if cookie == "ncmd" and dynamic.rebirth == true then
		C.Report("edge_rebirth_request")
		if online then birth() end
	end
end

local function on_error(_, err)
	odc.log.error("Edge: "..tostring(err))
	C.Report("edge_error", err)
end

local function on_open()
	bdSeq = bdSeq + 1
	online = false
	host_state = nil
	reader = C.Reader()
	serialise(C.NodeEvent(), "death", { bdSeq = bdSeq }, "will")
	C.Report("edge_connected", "bdSeq="..bdSeq)
end

local function on_data(_, data)
	for _, f in ipairs(reader:push(data)) do
		if f.kind == "P" then
			if f.topic == C.StateTopic then
				on_state(f.payload)
			elseif f.topic == C.Topic("NCMD") then
				engine:deserialise("", f.topic, f.payload, "ncmd", "ncmd")
			end
		end
	end
end

local function on_close()
	if stopping then return end
	online = false
	C.Report("edge_disconnected")
end

function Build() end

function Enable()
	stopping = false
	engine = assert(odc.Translation{ config = C.EngineConfig(), on_message = on_message, on_events = on_events, on_error = on_error })
	sock = odc.TCPSocket{ host = "127.0.0.1", port = cfg.Bridge, auto_reopen = true, retry_ms = 100,
		on_open = on_open, on_data = on_data, on_close = on_close }
	assert(sock:open())
end

-- Say goodbye (the broker discards the will of a clean disconnect), and when that's been sent, close
function Disable()
	if not engine then return end
	stopping = true
	local e, s = engine, sock
	if online and s:is_open() then
		serialise(C.NodeEvent(), "death", { bdSeq = bdSeq }, "bye")
		e:drain(function()
			s:write(C.Frame("D", "", ""))
			s:close()
			e:close()
			engine, sock = nil, nil
			C.Report("edge_stopped", "bdSeq="..bdSeq)
		end)
	else
		s:close()
		e:close()
		engine, sock = nil, nil
		C.Report("edge_stopped", "bdSeq="..bdSeq)
	end
	online = false
end

function Event(e, sender, cb)
	if C.IsPoint(e) then
		values[C.PointKey(e)] = e
		if online and not stopping then
			if birthed[C.PointKey(e)] then
				serialise(e, "data", { seq = next_seq() }, "data")
			else
				birth() -- a point that wasn't in the birth: birth again
			end
		end
	end
	cb(odc.CommandStatus.SUCCESS)
end
