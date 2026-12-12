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
-- sparkplug_common.lua
--
--  Author: Neil Stephens

-- What the stand-in edge node, host and broker share: the points, the engine config, and the wire format between them and the bridge.
-- A frame is a kind byte, a topic and a payload, the topic and payload with a 4 byte length. Kinds: C (connect, with the will's topic and payload),
-- S (subscribe to a topic: an exact one, or a prefix ending in #), P (publish), D (a clean disconnect, which discards the will).
local M = {}

M.Group, M.Node, M.Device = "Plant1", "odc-01", "RTU7"
M.StateTopic = "spBv1.0/STATE/odc-host"

-- ODC points, and the Sparkplug metrics that they are
M.Points = {
	{ Type = "Analog",  Index = 0, Name = "Pump/Speed",   Alias = "10", DataType = "Double",  DataTypeId = "10" },
	{ Type = "Binary",  Index = 0, Name = "Pump/Running", Alias = "11", DataType = "Boolean", DataTypeId = "11" },
	{ Type = "Counter", Index = 0, Name = "Pump/Starts",  Alias = "12", DataType = "Int32",   DataTypeId = "3" },
}

function M.Topic(kind)
	return "spBv1.0/"..M.Group.."/"..kind.."/"..M.Node
end

-- The translation config of the builtin Sparkplug B codecs. Dynamic key clash detection so that a message is read by its alias (or name), not by its topic.
function M.EngineConfig()
	local ptm = {}
	for _, p in ipairs(M.Points) do
		ptm[p.Type] = ptm[p.Type] or {}
		table.insert(ptm[p.Type], { Index = p.Index, Device = M.Device, Name = p.Name, Alias = p.Alias, DataType = p.DataType, DataTypeId = p.DataTypeId })
	end
	return {
		KeyClashDetection = "DYNAMIC",
		DefaultPayloadCodec = "builtin:sparkplug_b",
		DefaultKeyCodec = { Codec = "builtin:sparkplug_b-topic", Params = { Group = M.Group, Node = M.Node } },
		PointTranslationMap = ptm,
	}
end

function M.PointKey(e)
	return e.EventType..":"..e.Index
end

function M.IsPoint(e)
	for _, p in ipairs(M.Points) do
		if odc.EventType[p.Type] == e.EventType and p.Index == e.Index then return true end
	end
	return false
end

-- The node's messages are made from any point's event (it's ignored)
function M.NodeEvent()
	return { EventType = odc.EventType.Analog, Index = 0, SourcePort = "", Payload = 0.0 }
end

function M.Frame(kind, topic, payload)
	return string.pack(">c1s4s4", kind, topic or "", payload or "")
end

-- Collects what arrives (in any size of pieces) into frames
function M.Reader()
	local r = { buf = "" }
	function r:push(data)
		self.buf = self.buf..data
		local frames = {}
		while true do
			local b = self.buf
			if #b < 5 then break end
			local kind, tlen = string.unpack(">c1I4", b)
			if #b < 9 + tlen then break end
			local plen = string.unpack(">I4", b, 6 + tlen)
			local total = 9 + tlen + plen
			if #b < total then break end
			frames[#frames + 1] = { kind = kind, topic = b:sub(6, 5 + tlen), payload = b:sub(10 + tlen, total) }
			self.buf = b:sub(total + 1)
		end
		return frames
	end
	return r
end

-- Tells the test what happened: an OctetString event, "tag<TAB>value"
function M.Report(tag, value)
	odc.PublishEvent({ EventType = odc.EventType.OctetString, Index = 0, Payload = tag.."\t"..tostring(value or "") })
end

return M
