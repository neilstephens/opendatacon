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
 * SparkplugTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  Sparkplug B between an edge node and a host application, with the builtin Sparkplug B codecs: the whole life cycle through real ports.
 *  Both ends are LuaPorts that have translation config, and a third one (bridge.lua) stands in for the MQTT broker, over TCP: it has the subscriptions, the retained
 *  STATE message and the will that the session logic depends on. It's a stand-in for an MQTT port with a Sparkplug mode: when there is one, the two ends of this
 *  test are the ports to swap (the scripts in SparkplugLua are the session logic that such a port has to have).
 *
 *  What it shows: births, data (with the seq wrapping), a lost message and the rebirth that it causes, a clean stop and a lost connection (the will) of the node,
 *  an old will, and a host that restarts; and that a port's translation is drained before its Disable().
 */
#ifdef ODC_SPARKPLUG_LUA_DIR

#include "WiringHelpers.h"

using namespace odc;
using namespace wiring;

#define SUITE(name) "SparkplugIntegrationTestSuite - " name

namespace
{
const int EdgePort = 20870;
const int HostPort = 20871;

Json::Value LuaPort(const std::string& name, const std::string& script, const std::map<std::string,int>& numbers)
{
	auto port = Port(name, "Lua");
	port["ConfOverrides"]["LuaFile"] = std::string(ODC_SPARKPLUG_LUA_DIR) + "/" + script;
	for(const auto& [k, v] : numbers)
		port["ConfOverrides"][k] = v;
	return port;
}

//The translation config of the builtin Sparkplug B codecs, for the points of sparkplug_common.lua. Dynamic key clash detection so that a message is read by its alias (or name), not by its topic.
Json::Value SparkplugTranslation()
{
	Json::Value conf;
	Json::Reader().parse(R"json({
		"KeyClashDetection" : "DYNAMIC",
		"DefaultPayloadCodec" : "builtin:sparkplug_b",
		"DefaultKeyCodec" : { "Codec" : "builtin:sparkplug_b-topic", "Params" : { "Group" : "Plant1", "Node" : "odc-01" } },
		"PointTranslationMap" : {
			"Analog" : [ { "Index" : 0, "Device" : "RTU7", "Name" : "Pump/Speed", "Alias" : "10", "DataType" : "Double", "DataTypeId" : "10" } ],
			"Binary" : [ { "Index" : 0, "Device" : "RTU7", "Name" : "Pump/Running", "Alias" : "11", "DataType" : "Boolean", "DataTypeId" : "11" } ],
			"Counter" : [ { "Index" : 0, "Device" : "RTU7", "Name" : "Pump/Starts", "Alias" : "12", "DataType" : "Int32", "DataTypeId" : "3" } ]
		}
	})json", conf);
	return conf;
}

Json::Value WithTranslation(Json::Value port)
{
	for(const auto& member : SparkplugTranslation().getMemberNames())
		port["ConfOverrides"][member] = SparkplugTranslation()[member];
	return port;
}

Json::Value SparkplugConf()
{
	return MainConf(
		{
			Port("EdgeSource", "Recording"), Port("HostSink", "Recording"), Port("Reports", "Recording"), Port("BridgeCtl", "Recording"),
			LuaPort("Bridge", "bridge.lua", {
				{"EdgePort", EdgePort}, {"HostPort", HostPort}
			}),
			WithTranslation(LuaPort("Edge", "edge.lua", {
				{"Bridge", EdgePort}
			})),
			WithTranslation(LuaPort("Host", "host.lua", {
				{"Bridge", HostPort}
			}))
		},
		{
			Connector("Source", {Connection("EdgeSource", "Edge")}),
			Connector("Sink", {Connection("Host", "HostSink")}),
			Connector("Ctl", {Connection("BridgeCtl", "Bridge")}),
			Connector("Reporting", {Connection("Edge", "Reports"), Connection("Host", "Reports"), Connection("Bridge", "Reports")})
		});
}

//What the scripts reported: OctetString events "tag<TAB>value"
std::vector<std::string> Reported(const std::string& tag)
{
	std::vector<std::string> values;
	for(const auto& r : Rec("Reports").Records(EventType::OctetString))
		if(r.payload.rfind(tag + "\t", 0) == 0)
			values.push_back(r.payload.substr(tag.size() + 1));
	return values;
}

bool WaitReports(const std::string& tag, size_t count)
{
	return WaitFor([&]{ return Reported(tag).size() >= count; });
}

void Publish(const std::string& port, std::shared_ptr<EventInfo> event)
{
	auto done = std::make_shared<std::atomic_bool>(false);
	Rec(port).Publish(event, std::make_shared<std::function<void (CommandStatus)>>([done](CommandStatus){ *done = true; }));
	REQUIRE(WaitFor([&]{ return done->load(); }));
}

void Command(const std::string& text)
{
	auto event = std::make_shared<EventInfo>(EventType::OctetString, 0, "BridgeCtl");
	event->SetPayload<EventType::OctetString>(OctetStringBuffer(std::string(text)));
	Publish("BridgeCtl", event);
}

void SetAnalog(double value)
{
	auto event = std::make_shared<EventInfo>(EventType::Analog, 0, "EdgeSource", QualityFlags::ONLINE);
	event->SetPayload<EventType::Analog>(std::move(value));
	Publish("EdgeSource", event);
}

void SetBinary(bool value)
{
	auto event = std::make_shared<EventInfo>(EventType::Binary, 0, "EdgeSource", QualityFlags::ONLINE);
	event->SetPayload<EventType::Binary>(std::move(value));
	Publish("EdgeSource", event);
}

void SetCounter(uint32_t value)
{
	auto event = std::make_shared<EventInfo>(EventType::Counter, 0, "EdgeSource", QualityFlags::ONLINE);
	event->SetPayload<EventType::Counter>(std::move(value));
	Publish("EdgeSource", event);
}

//The last event of a type that the host application published, if there is one
std::optional<RecordingPort::Record> Last(EventType type)
{
	auto records = Rec("HostSink").Records(type);
	if(records.empty())
		return std::nullopt;
	return records.back();
}

bool Is(EventType type, const std::string& value, bool online)
{
	auto r = Last(type);
	if(!r)
		return false;
	const bool comm_lost = (static_cast<uint16_t>(r->quality) & static_cast<uint16_t>(QualityFlags::COMM_LOST)) != 0;
	return std::stod(r->payload == "true" ? "1" : r->payload == "false" ? "0" : r->payload) == std::stod(value) && comm_lost == !online;
}

bool AllAre(double analog, bool binary, uint32_t counter, bool online)
{
	return Is(EventType::Analog, std::to_string(analog), online) && Is(EventType::Binary, binary ? "1" : "0", online) && Is(EventType::Counter, std::to_string(counter), online);
}

//what a script reported last, as an integer after the first '=' (eg. "bdSeq=3")
int Number(const std::string& tag)
{
	auto all = Reported(tag);
	REQUIRE_FALSE(all.empty());
	return std::stoi(all.back().substr(all.back().find('=') + 1));
}
}

TEST_CASE(SUITE("The life cycle of a node and a host, with their sessions in Lua ports"))
{
	ConfFiles files;
	auto conf = SparkplugConf();
	Datacon datacon(files.Write(conf));
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	REQUIRE(WaitReports("bridge_connected", 2));

	//the host says STATE ONLINE, the node (waiting for it) births, and the host sees the points
	SetAnalog(230.5);
	SetBinary(true);
	SetCounter(42);
	REQUIRE(WaitFor([&]{ return AllAre(230.5, true, 42, true); }));
	REQUIRE(WaitReports("host_nbirth", 1));
	CHECK(Reported("host_rebirth_request").empty());
	const int first_bdseq = Number("edge_connected");
	CHECK(Reported("host_nbirth").back().find("bdSeq=" + std::to_string(first_bdseq)) == 0);

	//data, and enough of it for the seq to wrap (a host would ask for a rebirth at the first gap)
	for(int i = 0; i < 300; ++i)
		SetAnalog(1000 + i);
	REQUIRE(WaitFor([&]{ return Is(EventType::Analog, "1299", true); }));
	SetCounter(43);
	REQUIRE(WaitFor([&]{ return Is(EventType::Counter, "43", true); }));
	CHECK(Reported("host_rebirth_request").empty());
	CHECK(Reported("host_error").empty());
	CHECK(Reported("edge_error").empty());

	//a lost message is a gap in the seq: the host asks for a rebirth, the node gives it, and the host is in step again
	const auto births = Reported("host_nbirth").size();
	Command("drop edge DDATA");
	SetAnalog(5000);
	REQUIRE(WaitReports("bridge_dropped", 1));
	SetAnalog(5001);
	REQUIRE(WaitReports("host_rebirth_request", 1));
	REQUIRE(WaitReports("edge_rebirth_request", 1));
	REQUIRE(WaitFor([&]{ return Reported("host_nbirth").size() > births; }));
	CHECK(Reported("host_rebirth_request").size() == 1);
	CHECK(Reported("host_rebirth_request")[0].find("seq_gap") == 0);
	SetAnalog(5002);
	REQUIRE(WaitFor([&]{ return Is(EventType::Analog, "5002", true); }));
	CHECK(Reported("host_rebirth_request").size() == 1);

	//the node stops: it says NDEATH itself, and the host marks its points. When it's back, with a new bdSeq, they're good again
	Rec("HostSink").Clear();
	IOHandler::GetIOHandlers().at("Edge")->Disable();
	REQUIRE(WaitReports("host_ndeath", 1));
	REQUIRE(WaitFor([&]{ return AllAre(5002, true, 43, false); }));
	CHECK(Reported("edge_stopped").size() == 1);
	CHECK(Number("host_ndeath") == first_bdseq);
	CHECK(Reported("bridge_will").empty()); //a clean disconnect has no will
	IOHandler::GetIOHandlers().at("Edge")->Enable();
	REQUIRE(WaitFor([&]{ return AllAre(5002, true, 43, true); }));
	const int second_bdseq = Number("edge_connected");
	CHECK(second_bdseq == first_bdseq + 1);
	CHECK(Reported("host_nbirth").back().find("bdSeq=" + std::to_string(second_bdseq)) == 0);

	//the connection is lost: the broker publishes the will
	Rec("HostSink").Clear();
	Command("cut edge");
	REQUIRE(WaitReports("bridge_will", 1));
	REQUIRE(WaitReports("host_ndeath", 2));
	CHECK(Number("host_ndeath") == second_bdseq);
	REQUIRE(WaitFor([&]{ return AllAre(5002, true, 43, false); }));
	//and the node, which is still enabled, connects again
	REQUIRE(WaitFor([&]{ return Reported("edge_connected").size() >= 3; }));
	const int third_bdseq = Number("edge_connected");
	CHECK(third_bdseq == second_bdseq + 1);
	REQUIRE(WaitFor([&]{ return AllAre(5002, true, 43, true); }));

	//the old will is published again (a broker can be late with one): the host knows it's not about this session
	Command("replay_old_will edge");
	REQUIRE(WaitReports("bridge_replay", 1));
	REQUIRE(WaitReports("host_ignored_ndeath", 1));
	CHECK(Number("host_ignored_ndeath") == second_bdseq);
	SetAnalog(6000);
	REQUIRE(WaitFor([&]{ return Is(EventType::Analog, "6000", true); }));

	//the host restarts: it says OFFLINE and then ONLINE, and the node, which sees that, births again
	const auto births_before = Reported("host_nbirth").size();
	IOHandler::GetIOHandlers().at("Host")->Disable();
	REQUIRE(WaitReports("host_stopped", 1));
	REQUIRE(WaitReports("edge_host_offline", 1));
	SetAnalog(6001); //(the node isn't sending: the host isn't there)
	IOHandler::GetIOHandlers().at("Host")->Enable();
	REQUIRE(WaitReports("edge_host_back", 1));
	REQUIRE(WaitFor([&]{ return Reported("host_nbirth").size() > births_before; }));
	REQUIRE(WaitFor([&]{ return Is(EventType::Analog, "6001", true); })); //its birth has the latest value
	SetAnalog(6002);
	REQUIRE(WaitFor([&]{ return Is(EventType::Analog, "6002", true); }));
	CHECK(Reported("host_rebirth_request").size() == 1);
	CHECK(Reported("host_error").empty());
	CHECK(Reported("edge_error").empty());
}

#endif
