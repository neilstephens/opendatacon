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
-- host.lua
--
--  Author: Neil Stephens

-- A Sparkplug B host application, as the MQTT port's Sparkplug mode would be, but over a TCP connection to the bridge. All it uses of ODC are odc.Translation
-- (the builtin Sparkplug B codecs, read with the variant of the topic) and the events of the port. Configuration: Bridge (the TCP port).
--
-- The session: connect (with the will: STATE OFFLINE), subscribe to the group's messages, and say STATE ONLINE (retained). Then:
--   NBIRTH: the node is online, and seq starts again. DBIRTH, DDATA: seq has to follow on; the events are published. A gap, or a message when the node isn't
--   known to be online (this host has restarted), is an NCMD asking for a rebirth. NDEATH: if its bdSeq is the last NBIRTH's the node is offline, and its
--   points have COMM_LOST until it is back; an NDEATH of any other bdSeq is old news.
-- Which message events are from comes back as the cookie of deserialise().
local C = dofile(odc.GetPath.ScriptDir().."/sparkplug_common.lua")
local cfg = odc.Config

local VARIANTS = { NBIRTH = "nbirth", NDEATH = "death", DBIRTH = "birth", DDATA = "data" }

local node -- what is known of the node: state ("unknown", "online", "offline"), bdSeq, seq, rebirth_pending
local values = {} -- the last event of each point
local stopping = false
local engine, sock, reader

local function send(kind, topic, payload)
	if sock and sock:is_open() then sock:write(C.Frame(kind, topic, payload)) end
end

local function request_rebirth(why)
	if node.rebirth_pending then return end
	node.rebirth_pending = true
	C.Report("host_rebirth_request", why)
	local ok, err = engine:serialise(C.NodeEvent(), "", { rebirth = true }, "ncmd", "ncmd")
	if not ok then C.Report("host_error", err) end
end

local function publish(e)
	values[C.PointKey(e)] = e
	odc.PublishEvent(e)
end

local function mark_stale()
	for _, e in pairs(values) do
		local stale = {}
		for k, v in pairs(e) do stale[k] = v end
		stale.QualityFlags = odc.QualityFlag.COMM_LOST
		publish(stale)
	end
end

local function on_events(_, events, dynamic, kind)
	if kind == "nbirth" then
		node.state, node.bdSeq, node.seq, node.rebirth_pending = "online", dynamic.bdSeq, dynamic.seq, false
		C.Report("host_nbirth", "bdSeq="..dynamic.bdSeq..",seq="..dynamic.seq)
	elseif kind == "death" then
		if node.bdSeq ~= nil and dynamic.bdSeq == node.bdSeq then
			node.state = "offline"
			mark_stale()
			C.Report("host_ndeath", "bdSeq="..dynamic.bdSeq)
		else
			C.Report("host_ignored_ndeath", "bdSeq="..dynamic.bdSeq)
		end
	elseif kind == "birth" or kind == "data" then
		if node.state ~= "online" then
			request_rebirth("not_online")
			return
		end
		local expected = (node.seq + 1) % 256
		if dynamic.seq ~= expected then
			request_rebirth("seq_gap expected "..expected.." got "..dynamic.seq)
		end
		node.seq = dynamic.seq
		for _, e in ipairs(events) do publish(e) end
	end
end

local function on_message(_, m)
	send("P", m.key, m.value)
end

local function on_error(_, err)
	odc.log.error("Host: "..tostring(err))
	C.Report("host_error", err)
end

local function on_open()
	reader = C.Reader()
	node = { state = "unknown", rebirth_pending = false }
	send("C", C.StateTopic, "OFFLINE")
	send("S", "spBv1.0/"..C.Group.."/#")
	send("P", C.StateTopic, "ONLINE")
	C.Report("host_connected")
end

local function on_data(_, data)
	for _, f in ipairs(reader:push(data)) do
		if f.kind == "P" then
			local kind = f.topic:match("^spBv1%.0/[^/]+/([A-Z]+)/")
			local variant = VARIANTS[kind]
			if variant then
				local ok, err = engine:deserialise("", f.topic, f.payload, variant, variant)
				if not ok then C.Report("host_error", tostring(err)) end
			end
		end
	end
end

function Build() end

function Enable()
	stopping = false
	node = { state = "unknown", rebirth_pending = false }
	engine = assert(odc.Translation{ config = C.EngineConfig(), on_message = on_message, on_events = on_events, on_error = on_error })
	sock = odc.TCPSocket{ host = "127.0.0.1", port = cfg.Bridge, auto_reopen = true, retry_ms = 100, on_open = on_open, on_data = on_data }
	assert(sock:open())
end

-- Say STATE OFFLINE (the broker discards the will of a clean disconnect) and close, when what's been fed is done
function Disable()
	if not engine then return end
	stopping = true
	local e, s = engine, sock
	e:drain(function()
		s:write(C.Frame("P", C.StateTopic, "OFFLINE"))
		s:write(C.Frame("D", "", ""))
		s:close()
		e:close()
		engine, sock = nil, nil
		C.Report("host_stopped")
	end)
end

function Event(e, sender, cb)
	cb(odc.CommandStatus.SUCCESS)
end
