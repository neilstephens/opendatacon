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
 * WiringTests.cpp
 *
 * Connector wiring topologies, and config reloads of them, using Null and Recording ports.
 */

#include "IntegrationTests.h"
#include "RecordingPort/RecordingPort.h"
#include <catch.hpp>
#include <opendatacon/IOHandler.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>

using namespace odc;

#define SUITE(name) "WiringIntegrationTestSuite - " name

namespace
{

RecordingPort& Rec(const std::string& name)
{
	auto pPort = static_cast<DataPort*>(IOHandler::GetIOHandlers().at(name));
	INFO("Port '" << name << "' isn't a RecordingPort: is the RecordingPort plugin installed?");
	REQUIRE(pPort->GetCurrentState()["RecordingPort"].asBool());
	return *static_cast<RecordingPort*>(pPort);
}

template<typename Pred>
bool WaitFor(Pred pred, std::chrono::milliseconds timeout = std::chrono::seconds(15))
{
	const auto deadline = std::chrono::steady_clock::now()+timeout;
	while(!pred())
	{
		if(std::chrono::steady_clock::now() > deadline)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return true;
}

//Config building

Json::Value Strings(std::initializer_list<std::string> values)
{
	Json::Value array(Json::arrayValue);
	for(const auto& v : values)
		array.append(v);
	return array;
}

Json::Value Port(const std::string& name, const std::string& type, int version = 0)
{
	Json::Value port;
	port["Name"] = name;
	port["Type"] = type;
	port["ConfFilename"] = "";
	port["ConfOverrides"]["Version"] = version;
	return port;
}

Json::Value Connection(const std::string& port1, const std::string& port2, const Json::Value& restriction = Json::nullValue)
{
	Json::Value connection;
	connection["Name"] = port1+"to"+port2;
	connection["Port1"] = port1;
	connection["Port2"] = port2;
	if(!restriction.isNull())
		connection["EventSourceRestriction"] = restriction;
	return connection;
}

Json::Value IndexOffset(const std::string& sender, int offset)
{
	Json::Value transform;
	transform["Type"] = "IndexOffset";
	transform["Sender"] = sender;
	transform["Parameters"]["Offset"] = offset;
	return transform;
}

Json::Value Connector(const std::string& name, std::initializer_list<Json::Value> connections, std::initializer_list<Json::Value> transforms = {})
{
	Json::Value connector;
	connector["Name"] = name;
	connector["ConfFilename"] = "";
	auto& conf = connector["ConfOverrides"];
	conf["Connections"] = Json::Value(Json::arrayValue);
	for(const auto& connection : connections)
		conf["Connections"].append(connection);
	if(transforms.size())
	{
		conf["Transforms"] = Json::Value(Json::arrayValue);
		for(const auto& transform : transforms)
			conf["Transforms"].append(transform);
	}
	return connector;
}

Json::Value MainConf(const std::vector<Json::Value>& ports, const std::vector<Json::Value>& connectors)
{
	Json::Value conf;
	conf["LogName"] = "WiringTest_Log";
	conf["LogFileSizekB"] = 50000;
	conf["NumLogFiles"] = 1;
	conf["LogLevel"] = "info";
	conf["ConsoleLevel"] = "info";
	conf["Plugins"][0]["Name"] = "ConsoleUI-1";
	conf["Plugins"][0]["Type"] = "ConsoleUI";
	conf["Plugins"][0]["Library"] = "ConsoleUI";
	conf["Plugins"][0]["ConfFilename"] = "";
	conf["Plugins"][0]["ConfOverrides"] = Json::Value(Json::objectValue);
	conf["Ports"] = Json::Value(Json::arrayValue);
	for(const auto& port : ports)
		conf["Ports"].append(port);
	conf["Connectors"] = Json::Value(Json::arrayValue);
	for(const auto& connector : connectors)
		conf["Connectors"].append(connector);
	return conf;
}

std::set<std::string> Names(const Json::Value& conf)
{
	std::set<std::string> names;
	for(const auto& port : conf["Ports"])
		names.insert(port["Name"].asString());
	for(const auto& connector : conf["Connectors"])
		names.insert(connector["Name"].asString());
	return names;
}

std::set<std::string> RecordingNames(const Json::Value& conf)
{
	std::set<std::string> names;
	for(const auto& port : conf["Ports"])
		if(port["Type"].asString() == "Recording")
			names.insert(port["Name"].asString());
	return names;
}

//Running

class ConfFiles
{
public:
	//config files are cached by name, so every one gets a name of its own
	std::string Write(const Json::Value& conf)
	{
		static int count = 0;
		const auto name = "wiring_test_"+std::to_string(count++)+".conf";
		std::ofstream(name) << conf.toStyledString();
		files.push_back(name);
		return name;
	}
	//a file the main config refers to
	std::string WriteNamed(const std::string& name, const Json::Value& conf)
	{
		static int count = 0;
		const auto unique = "wiring_"+std::to_string(count++)+"_"+name;
		std::ofstream(unique) << conf.toStyledString();
		files.push_back(unique);
		return unique;
	}
	//change the content of a file the config refers to
	void Rewrite(const std::string& name, const Json::Value& conf)
	{
		std::ofstream(name) << conf.toStyledString();
	}
	~ConfFiles()
	{
		for(const auto& file : files)
			std::remove(file.c_str());
	}
private:
	std::vector<std::string> files;
};

class Datacon
{
public:
	explicit Datacon(const std::string& config_filename):
		handles(StartupDatacon(config_filename))
	{}
	~Datacon()
	{
		ShutdownDatacon(handles);
	}
	DataConcentrator& DC() { return *std::get<0>(handles); }
private:
	DataconHandles handles;
};

bool AllEnabled(const Json::Value& conf)
{
	for(const auto& name : Names(conf))
		if(!IOHandler::GetIOHandlers().at(name)->Enabled())
			return false;
	return true;
}

//Every port and connector has exactly the connectors that refer to it as subscribers
void CheckSubscriptions(const Json::Value& conf)
{
	auto& handlers = IOHandler::GetIOHandlers();
	const auto names = Names(conf);
	std::map<std::string,std::set<std::string>> expected;
	for(const auto& connector : conf["Connectors"])
		for(const auto& connection : connector["ConfOverrides"]["Connections"])
			for(const auto& endpoint : {connection["Port1"].asString(),connection["Port2"].asString()})
				expected[endpoint].insert(connector["Name"].asString());

	for(const auto& name : names)
	{
		INFO("subscribers of " << name);
		std::set<std::string> actual;
		for(const auto& subscriber : handlers.at(name)->GetSubscribers())
		{
			actual.insert(subscriber.first);
			REQUIRE(names.count(subscriber.first) == 1);
			CHECK(subscriber.second == handlers.at(subscriber.first));
		}
		CHECK(actual == expected[name]);
	}
}

//expanded is the config with any files the connectors refer to expanded inline, if different
std::unique_ptr<Datacon> Start(ConfFiles& files, const Json::Value& conf, const Json::Value& expanded = Json::nullValue)
{
	auto datacon = std::make_unique<Datacon>(files.Write(conf));
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	for(const auto& name : RecordingNames(conf))
		Rec(name);
	CheckSubscriptions(expanded.isNull() ? conf : expanded);
	return datacon;
}

//Events

std::shared_ptr<EventInfo> Analog(size_t index, const std::string& source)
{
	auto event = std::make_shared<EventInfo>(EventType::Analog,index,source);
	event->SetPayload<EventType::Analog>(1.0);
	return event;
}

std::shared_ptr<EventInfo> State(const std::string& source, ConnectState state)
{
	auto event = std::make_shared<EventInfo>(EventType::ConnectState,0,source);
	event->SetPayload<EventType::ConnectState>(std::move(state));
	return event;
}

CommandStatus PublishAndWait(RecordingPort& port, std::shared_ptr<EventInfo> event)
{
	auto status = std::make_shared<std::atomic<CommandStatus>>(CommandStatus::UNDEFINED);
	auto done = std::make_shared<std::atomic_bool>(false);
	port.Publish(event,std::make_shared<std::function<void (CommandStatus)>>([status,done](CommandStatus s)
		{
			*status = s;
			*done = true;
		}));
	REQUIRE(WaitFor([&]{ return done->load(); }));
	return *status;
}

void ClearAll(const Json::Value& conf)
{
	for(const auto& name : RecordingNames(conf))
		Rec(name).Clear();
}

void CheckOnlyRecorded(const Json::Value& conf, const std::set<std::string>& expected)
{
	for(const auto& name : RecordingNames(conf))
		if(!expected.count(name))
			CHECK(Rec(name).Records().empty());
}

}

TEST_CASE(SUITE("Recording and Null ports through one connector"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("P","Recording"),Port("Q","Recording"),Port("N","Null")},
		{Connector("C1",{Connection("P","Q"),Connection("P","N")})});
	auto datacon = Start(files,conf);

	CHECK(PublishAndWait(Rec("P"),Analog(5,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records(EventType::Analog).size() == 1);
	CHECK(Rec("Q").Records(EventType::Analog)[0].index == 5);
	CHECK(Rec("Q").Records(EventType::Analog)[0].sender == "C1");

	//the Null port tells P its connection state, some time after it's enabled
	CHECK(PublishAndWait(Rec("Q"),Analog(6,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records(EventType::Analog).size() == 1);
	CHECK(Rec("P").Records(EventType::Analog)[0].index == 6);
}

TEST_CASE(SUITE("Fanout connector to ports"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("Hub","Recording"),Port("D1","Recording"),Port("D2","Recording"),Port("D3","Recording")},
		{Connector("Fanout",{
			Connection("Hub","D1",Strings({"device1"})),
			Connection("Hub","D2",Strings({"device2"})),
			Connection("Hub","D3",Strings({"device3"}))})});
	auto datacon = Start(files,conf);

	CHECK(PublishAndWait(Rec("Hub"),Analog(1,"device2")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("D2").Records().size() == 1);
	CHECK(Rec("D2").Records()[0].sender == "Fanout");
	CheckOnlyRecorded(conf,{"D2"});

	CHECK(PublishAndWait(Rec("Hub"),Analog(2,"nobody")) == CommandStatus::UNDEFINED);
	CheckOnlyRecorded(conf,{"D2"});

	CHECK(PublishAndWait(Rec("D3"),Analog(3,"D3")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Hub").Records().size() == 1);
	CHECK(Rec("Hub").Records()[0].source == "D3");
	CHECK(Rec("D1").Records().empty());
}

TEST_CASE(SUITE("Chain of connectors"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("P","Recording"),Port("Q","Recording")},
		{Connector("C1",{Connection("P","C2")}),
		 Connector("C2",{Connection("C1","C3")}),
		 Connector("C3",{Connection("C2","Q")})});
	auto datacon = Start(files,conf);

	CHECK(PublishAndWait(Rec("P"),Analog(1,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records().size() == 1);
	CHECK(Rec("Q").Records()[0].sender == "C3");

	CHECK(PublishAndWait(Rec("Q"),Analog(2,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records().size() == 1);
	CHECK(Rec("P").Records()[0].sender == "C1");
}

TEST_CASE(SUITE("Port and connector flows on the same sender"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("P","Recording"),Port("Q","Recording"),Port("R","Recording"),Port("N","Null")},
		{Connector("C1",{Connection("P","Q"),Connection("P","C2"),Connection("P","N")}),
		 Connector("C2",{Connection("C1","R")})});
	auto datacon = Start(files,conf);

	CHECK(PublishAndWait(Rec("P"),Analog(1,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records(EventType::Analog).size() == 1);
	REQUIRE(Rec("R").Records(EventType::Analog).size() == 1);
	CHECK(Rec("Q").Records(EventType::Analog)[0].sender == "C1");
	CHECK(Rec("R").Records(EventType::Analog)[0].sender == "C2");

	//the Null port tells P its connection state, some time after it's enabled
	CHECK(PublishAndWait(Rec("R"),Analog(2,"R")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records(EventType::Analog).size() == 1);
	CHECK(Rec("Q").Records(EventType::Analog).size() == 1);
}

TEST_CASE(SUITE("A loop of connectors ends when a transform drops the event"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("P","Recording")},
		{Connector("C1",{Connection("P","C2"),Connection("C2","C2")},{IndexOffset("C2",10000)}),
		 Connector("C2",{Connection("C1","C1")})});
	auto datacon = Start(files,conf);

	PublishAndWait(Rec("P"),Analog(1,"P"));
	REQUIRE(WaitFor([]{ return Rec("P").Records().size() >= 6; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));

	const auto records = Rec("P").Records();
	REQUIRE(records.size() == 6);
	for(size_t pass = 1; pass <= records.size(); pass++)
		CHECK(records[pass-1].index == 1+10000*pass);
}

namespace
{

//Hub -> Fanout (restricted per device) -> Dev<X> (index offset) -> Leaf<X>
struct FanoutSpec
{
	std::vector<std::string> Devices{"A","B","C"};
	std::map<std::string,int> Offset;
	std::map<std::string,std::string> Source;
	std::set<std::string> NoConnector;
	int HubVersion = 0;
	std::map<std::string,int> LeafVersion;

	int OffsetOf(const std::string& device) const
	{
		auto it = Offset.find(device);
		return it == Offset.end() ? 100 : it->second;
	}
	std::string SourceOf(const std::string& device) const
	{
		auto it = Source.find(device);
		return it == Source.end() ? "device"+device : it->second;
	}

	Json::Value ToJson() const
	{
		std::vector<Json::Value> ports{Port("Hub","Recording",HubVersion)};
		std::vector<Json::Value> connectors;
		Json::Value fanout_connections(Json::arrayValue);
		for(const auto& device : Devices)
		{
			auto version = LeafVersion.find(device);
			ports.push_back(Port("Leaf"+device,"Recording",version == LeafVersion.end() ? 0 : version->second));
			fanout_connections.append(Connection("Hub","Dev"+device,Strings({SourceOf(device),"Leaf"+device})));
		}
		Json::Value fanout;
		fanout["Name"] = "Fanout";
		fanout["ConfFilename"] = "";
		fanout["ConfOverrides"]["Connections"] = fanout_connections;
		connectors.push_back(fanout);
		for(const auto& device : Devices)
			if(!NoConnector.count(device))
				connectors.push_back(Connector("Dev"+device,{Connection("Fanout","Leaf"+device)},{IndexOffset("Fanout",OffsetOf(device))}));
		return MainConf(ports,connectors);
	}
};

void CheckFanout(const FanoutSpec& spec)
{
	const auto conf = spec.ToJson();
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	CheckSubscriptions(conf);
	auto& hub = Rec("Hub");

	for(const auto& device : spec.Devices)
	{
		INFO("device " << device);
		auto& leaf = Rec("Leaf"+device);

		ClearAll(conf);
		CHECK(PublishAndWait(hub,Analog(5,spec.SourceOf(device))) == CommandStatus::SUCCESS);
		REQUIRE(leaf.Records().size() == 1);
		CHECK(leaf.Records()[0].index == 5+spec.OffsetOf(device));
		CHECK(leaf.Records()[0].source == spec.SourceOf(device));
		CHECK(leaf.Records()[0].sender == "Dev"+device);
		CheckOnlyRecorded(conf,{"Leaf"+device});

		ClearAll(conf);
		CHECK(PublishAndWait(leaf,Analog(7,"Leaf"+device)) == CommandStatus::SUCCESS);
		REQUIRE(hub.Records().size() == 1);
		CHECK(hub.Records()[0].index == 7);
		CHECK(hub.Records()[0].sender == "Fanout");
		CheckOnlyRecorded(conf,{"Hub"});
	}

	ClearAll(conf);
	CHECK(PublishAndWait(hub,Analog(5,"nobody")) == CommandStatus::UNDEFINED);
	CheckOnlyRecorded(conf,{});

	CHECK(PublishAndWait(hub,State("Hub",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	for(const auto& device : spec.Devices)
		CHECK(Rec("Leaf"+device).DemandedBy("Dev"+device));
	CHECK(PublishAndWait(hub,State("Hub",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	for(const auto& device : spec.Devices)
		CHECK_FALSE(Rec("Leaf"+device).DemandedBy("Dev"+device));
}

}

TEST_CASE(SUITE("Fanout through device connectors, with reloads"))
{
	ConfFiles files;
	const FanoutSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckFanout(base);

	auto reload = [&](const std::string& what, const FanoutSpec& spec, bool expect_accepted = true)
			  {
				  INFO("reload: " << what);
				  const auto filename = files.Write(spec.ToJson());
				  CHECK(datacon->DC().ReloadConfig(filename,1) == expect_accepted);
			  };

	INFO("reload: no change");
	CHECK(datacon->DC().ReloadConfig());
	CheckFanout(base);

	auto spec = base;
	spec.Offset["A"] = 150;
	reload("device connector changed",spec);
	CheckFanout(spec);

	spec.Offset["A"] = 175;
	reload("same device connector changed again",spec);
	CheckFanout(spec);

	spec.Source["B"] = "deviceBx";
	reload("fanout restriction edited",spec);
	CheckFanout(spec);
	ClearAll(spec.ToJson());
	CHECK(PublishAndWait(Rec("Hub"),Analog(5,"deviceB")) == CommandStatus::UNDEFINED);
	CheckOnlyRecorded(spec.ToJson(),{});

	spec.HubVersion = 1;
	reload("hub port changed",spec);
	CheckFanout(spec);

	spec.LeafVersion["C"] = 1;
	reload("leaf port changed",spec);
	CheckFanout(spec);

	const auto before_add = spec;
	spec.Devices.push_back("D");
	reload("device added",spec);
	CheckFanout(spec);

	reload("device removed",before_add);
	CheckFanout(before_add);
	CHECK(IOHandler::GetIOHandlers().at("Fanout")->GetSubscribers().count("DevD") == 0);

	auto dangling = before_add;
	dangling.NoConnector.insert("B");
	reload("device connector deleted while fanout still refers to it",dangling,false);
	CheckFanout(before_add);

	reload("reset to base",base);
	CheckFanout(base);
}

namespace
{

//Like ExampleConfig/ConfigReload, with Recording ports: Src to Out1-3 through a connector each (two with a transform),
//	and M1-3 to All and to Js
struct MirrorSpec
{
	int Offset2 = 100;
	int Offset3 = 200;
	std::map<std::string,int> Version;
	std::set<std::string> NoPorts;
	std::set<std::string> NoConnectors;
	std::string Conn2File;

	//what Conn2's config file holds
	Json::Value Conn2Conf() const
	{
		return Connector("Conn2",{Connection("Src","Out2")},{IndexOffset("Src",Offset2)})["ConfOverrides"];
	}

	Json::Value ToJson(bool expand_files = false) const
	{
		std::vector<Json::Value> ports;
		for(const std::string name : {"Src","Out1","Out2","Out3","M1","M2","M3","All","Js"})
			if(!NoPorts.count(name))
			{
				auto version = Version.find(name);
				ports.push_back(Port(name,"Recording",version == Version.end() ? 0 : version->second));
			}

		std::vector<Json::Value> connectors;
		auto add = [&](const Json::Value& connector)
			     {
				     if(!NoConnectors.count(connector["Name"].asString()))
					     connectors.push_back(connector);
			     };
		add(Connector("Conn1",{Connection("Src","Out1")}));
		if(Conn2File.empty() || expand_files)
			add(Connector("Conn2",{Connection("Src","Out2")},{IndexOffset("Src",Offset2)}));
		else
		{
			Json::Value conn2;
			conn2["Name"] = "Conn2";
			conn2["ConfFilename"] = Conn2File;
			conn2["ConfOverrides"] = Json::Value(Json::objectValue);
			add(conn2);
		}
		add(Connector("Conn3",{Connection("Src","Out3")},{IndexOffset("Src",Offset3)}));
		add(Connector("ConnAll",{Connection("M1","All"),Connection("M2","All"),Connection("M3","All")}));
		add(Connector("ConnJs",{Connection("M1","Js"),Connection("M2","Js"),Connection("M3","Js")}));
		return MainConf(ports,connectors);
	}
};

//Which instances there are, and how often the ports have been enabled and disabled
struct Snapshot
{
	std::map<std::string,size_t> ids;
	std::map<std::string,size_t> enables;
	std::map<std::string,size_t> disables;
	std::map<std::string,IOHandler*> connectors;

	bool operator==(const Snapshot& rhs) const
	{
		return ids == rhs.ids && enables == rhs.enables && disables == rhs.disables && connectors == rhs.connectors;
	}
};

Snapshot TakeConf(const Json::Value& conf)
{
	Snapshot snapshot;
	for(const auto& name : RecordingNames(conf))
	{
		auto& port = Rec(name);
		snapshot.ids[name] = port.id;
		snapshot.enables[name] = port.enables;
		snapshot.disables[name] = port.disables;
	}
	for(const auto& connector : conf["Connectors"])
		snapshot.connectors[connector["Name"].asString()] = IOHandler::GetIOHandlers().at(connector["Name"].asString());
	return snapshot;
}

Snapshot Take(const MirrorSpec& spec)
{
	return TakeConf(spec.ToJson(true));
}

void CheckMirror(const MirrorSpec& spec)
{
	const auto conf = spec.ToJson(true);
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	CheckSubscriptions(conf);

	//Src to each Out through its own connector
	ClearAll(conf);
	CHECK(PublishAndWait(Rec("Src"),Analog(5,"Src")) == CommandStatus::SUCCESS);
	std::set<std::string> expected;
	const std::vector<std::pair<std::string,int>> outs{
		{"1",0},{"2",spec.Offset2},{"3",spec.Offset3}
	};
	for(const auto& out : outs)
	{
		if(spec.NoConnectors.count("Conn"+out.first))
			continue;
		INFO("Out" << out.first);
		auto& port = Rec("Out"+out.first);
		REQUIRE(port.Records().size() == 1);
		CHECK(port.Records()[0].index == 5+out.second);
		CHECK(port.Records()[0].sender == "Conn"+out.first);
		expected.insert("Out"+out.first);
	}
	CheckOnlyRecorded(conf,expected);

	//each M to All and Js
	for(const std::string m : {"M1","M2","M3"})
	{
		INFO(m);
		ClearAll(conf);
		CHECK(PublishAndWait(Rec(m),Analog(7,m)) == CommandStatus::SUCCESS);
		REQUIRE(Rec("All").Records().size() == 1);
		CHECK(Rec("All").Records()[0].sender == "ConnAll");
		expected = {"All"};
		if(!spec.NoConnectors.count("ConnJs"))
		{
			REQUIRE(Rec("Js").Records().size() == 1);
			CHECK(Rec("Js").Records()[0].sender == "ConnJs");
			expected.insert("Js");
		}
		CheckOnlyRecorded(conf,expected);
	}
}

void Reload(Datacon& datacon, ConfFiles& files, const MirrorSpec& spec, bool expect_accepted = true, size_t disable_delay = 1)
{
	const auto filename = files.Write(spec.ToJson());
	CHECK(datacon.DC().ReloadConfig(filename,disable_delay) == expect_accepted);
}

//a port connected to a changed or removed connector is disabled and enabled again
void CheckCounts(const Snapshot& before, const Snapshot& after, const std::set<std::string>& cycled)
{
	for(const auto& id : after.ids)
	{
		INFO(id.first);
		const auto& name = id.first;
		if(before.ids.count(name) == 0)
			continue;
		CHECK(after.enables.at(name) == before.enables.at(name)+(cycled.count(name) ? 1 : 0));
		CHECK(after.disables.at(name) == before.disables.at(name)+(cycled.count(name) ? 1 : 0));
	}
}

void CheckSameInstances(const Snapshot& before, const Snapshot& after, const std::set<std::string>& changed = {})
{
	for(const auto& id : after.ids)
		if(before.ids.count(id.first))
		{
			INFO(id.first);
			CHECK((after.ids.at(id.first) == before.ids.at(id.first)) == (changed.count(id.first) == 0));
		}
	for(const auto& connector : after.connectors)
		if(before.connectors.count(connector.first) && !changed.count(connector.first))
		{
			INFO(connector.first);
			CHECK(connector.second == before.connectors.at(connector.first));
		}
}

}

TEST_CASE(SUITE("Reload - no change leaves every instance alone"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	const auto before = Take(base);

	CHECK(datacon->DC().ReloadConfig());
	CheckMirror(base);
	CHECK(Take(base) == before);
}

TEST_CASE(SUITE("Reload - changed connector"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	const auto before = Take(base);

	auto spec = base;
	spec.Offset2 = 150;
	Reload(*datacon,files,spec);
	CheckMirror(spec);

	const auto after = Take(spec);
	CheckSameInstances(before,after,{"Conn2"});
	CheckCounts(before,after,{"Src","Out2"});
}

TEST_CASE(SUITE("Reload - changed port"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	CHECK(PublishAndWait(Rec("Src"),State("Src",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Out1").DemandedBy("Conn1"));
	const auto before = Take(base);

	auto spec = base;
	spec.Version["Out1"] = 1;
	Reload(*datacon,files,spec);
	CheckMirror(spec);

	const auto after = Take(spec);
	CheckSameInstances(before,after,{"Out1"});
	CheckCounts(before,after,{});
	CHECK(Rec("Out1").enables == 1);
	CHECK(Rec("Out1").DemandedBy("Conn1"));
}

TEST_CASE(SUITE("Reload - removed connector"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	const auto before = Take(base);

	auto spec = base;
	spec.NoConnectors.insert("ConnJs");
	Reload(*datacon,files,spec);
	CheckMirror(spec);

	const auto after = Take(spec);
	CheckSameInstances(before,after);
	CheckCounts(before,after,{"M1","M2","M3","Js"});
	CHECK(Rec("Js").GetSubscribers().empty());
	CHECK(IOHandler::GetIOHandlers().count("ConnJs") == 0);
}

TEST_CASE(SUITE("Reload - removed port and its connector"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	const auto before = Take(base);

	auto spec = base;
	spec.NoPorts.insert("Out3");
	spec.NoConnectors.insert("Conn3");
	Reload(*datacon,files,spec);
	CheckMirror(spec);

	const auto after = Take(spec);
	CheckSameInstances(before,after);
	CheckCounts(before,after,{"Src"});
	CHECK(IOHandler::GetIOHandlers().count("Out3") == 0);
	CHECK(IOHandler::GetIOHandlers().count("Conn3") == 0);
}

TEST_CASE(SUITE("Reload - removing a port that a connector still refers to is rejected"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);
	const auto before = Take(base);

	auto spec = base;
	spec.NoPorts.insert("Out2");
	Reload(*datacon,files,spec,false);

	CHECK(Take(base) == before);
	CheckMirror(base);
}

TEST_CASE(SUITE("Reload - a change to a file a connector refers to"))
{
	ConfFiles files;
	MirrorSpec spec;
	spec.Conn2File = files.WriteNamed("conn2.conf",spec.Conn2Conf());
	auto datacon = Start(files,spec.ToJson(),spec.ToJson(true));
	CheckMirror(spec);
	const auto before = Take(spec);

	spec.Offset2 = 150;
	files.Rewrite(spec.Conn2File,spec.Conn2Conf());
	CHECK(datacon->DC().ReloadConfig());
	CheckMirror(spec);

	const auto after = Take(spec);
	CheckSameInstances(before,after,{"Conn2"});
	CheckCounts(before,after,{"Src","Out2"});
}

TEST_CASE(SUITE("Reload - repeatedly"))
{
	ConfFiles files;
	const MirrorSpec base;
	auto datacon = Start(files,base.ToJson());
	CheckMirror(base);

	for(int i = 1; i <= 20; i++)
	{
		INFO("reload " << i);
		auto spec = base;
		if(i%2)
		{
			spec.Offset2 = 150;
			spec.Version["Out1"] = i;
		}
		Reload(*datacon,files,spec,true,0);
		CheckMirror(spec);
	}
}

TEST_CASE(SUITE("Diamond of connectors"))
{
	ConfFiles files;
	const auto conf = MainConf({Port("P","Recording"),Port("Q","Recording")},
		{Connector("C1",{Connection("P","C3")}),
		 Connector("C2",{Connection("P","C3")}),
		 Connector("C3",{Connection("C1","Q"),Connection("C2","Q")})});
	auto datacon = Start(files,conf);

	//one copy over each path
	CHECK(PublishAndWait(Rec("P"),Analog(5,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records().size() == 2);
	for(const auto& record : Rec("Q").Records())
	{
		CHECK(record.index == 5);
		CHECK(record.sender == "C3");
	}

	CHECK(PublishAndWait(Rec("Q"),Analog(6,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records().size() == 2);
	std::set<std::string> senders;
	for(const auto& record : Rec("P").Records())
		senders.insert(record.sender);
	CHECK(senders == std::set<std::string>{"C1","C2"});

	//demand through both paths
	CHECK(PublishAndWait(Rec("P"),State("P",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(Rec("Q").DemandedBy("C3"));
	CHECK(PublishAndWait(Rec("P"),State("P",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(Rec("Q").DemandedBy("C3"));
}

namespace
{

//P - C1 - C2 - C3 - Q, with the connectors listed in reverse order, each applying an index offset
//	(not zero: the offset transform drops index 0, which connection state events have)
struct ChainSpec
{
	int Off1 = 1;
	int Off2 = 10;
	int Off3 = 100;
	bool ViaC2 = true;
	//leave C2 out, but not the connections that refer to it
	bool OmitC2 = false;

	Json::Value ToJson() const
	{
		std::vector<Json::Value> connectors;
		if(ViaC2)
		{
			connectors.push_back(Connector("C3",{Connection("C2","Q")},{IndexOffset("C2",Off3)}));
			if(!OmitC2)
				connectors.push_back(Connector("C2",{Connection("C1","C3")},{IndexOffset("C1",Off2)}));
			connectors.push_back(Connector("C1",{Connection("P","C2")},{IndexOffset("P",Off1)}));
		}
		else
		{
			connectors.push_back(Connector("C3",{Connection("C1","Q")},{IndexOffset("C1",Off3)}));
			connectors.push_back(Connector("C1",{Connection("P","C3")},{IndexOffset("P",Off1)}));
		}
		return MainConf({Port("P","Recording"),Port("Q","Recording")},connectors);
	}
	int Total() const { return Off1+(ViaC2 ? Off2 : 0)+Off3; }
};

void CheckChain(const ChainSpec& spec)
{
	const auto conf = spec.ToJson();
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	CheckSubscriptions(conf);

	ClearAll(conf);
	CHECK(PublishAndWait(Rec("P"),Analog(5,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records().size() == 1);
	CHECK(Rec("Q").Records()[0].index == 5+spec.Total());
	CHECK(Rec("Q").Records()[0].sender == "C3");

	ClearAll(conf);
	CHECK(PublishAndWait(Rec("Q"),Analog(7,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records().size() == 1);
	CHECK(Rec("P").Records()[0].index == 7);
	CHECK(Rec("P").Records()[0].sender == "C1");

	CHECK(PublishAndWait(Rec("P"),State("P",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(Rec("Q").DemandedBy("C3"));
	CHECK(PublishAndWait(Rec("P"),State("P",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(Rec("Q").DemandedBy("C3"));
}

}

TEST_CASE(SUITE("Reload - through a chain of connectors"))
{
	ConfFiles files;
	ChainSpec current;
	auto datacon = Start(files,current.ToJson());
	CheckChain(current);

	auto step = [&](const std::string& what, const ChainSpec& next, const std::set<std::string>& changed, const std::set<std::string>& cycled)
			{
				INFO("reload: " << what);
				const auto before = TakeConf(current.ToJson());
				CHECK(datacon->DC().ReloadConfig(files.Write(next.ToJson()),1));
				CheckChain(next);
				const auto after = TakeConf(next.ToJson());
				CheckSameInstances(before,after,changed);
				CheckCounts(before,after,cycled);
				current = next;
			};

	//no port is next to the middle connector, so nothing is disabled
	auto next = current;
	next.Off2 = 20;
	step("middle connector changed",next,{"C2"},{});
	next.Off2 = 30;
	step("middle connector changed again",next,{"C2"},{});

	next.Off1 = 2;
	next.Off3 = 200;
	step("both neighbours changed",next,{"C1","C3"},{"P","Q"});

	next.Off1 = 3;
	next.Off2 = 40;
	next.Off3 = 300;
	step("all three changed",next,{"C1","C2","C3"},{"P","Q"});

	//the neighbours still refer to the connector that's gone
	{
		INFO("reload: middle connector removed while its neighbours still refer to it");
		auto dangling = current;
		dangling.OmitC2 = true;
		const auto before = TakeConf(current.ToJson());
		CHECK_FALSE(datacon->DC().ReloadConfig(files.Write(dangling.ToJson()),1));
		CHECK(TakeConf(current.ToJson()) == before);
		CheckChain(current);
	}

	next.ViaC2 = false;
	step("middle connector removed, neighbours rewired to each other",next,{"C1","C3"},{"P","Q"});

	next.ViaC2 = true;
	step("middle connector added back, neighbours rewired through it",next,{"C1","C3"},{"P","Q"});
}

namespace
{

//P and Q connected directly by C1, or through C1 and C2
void CheckPair(bool through_c2)
{
	Json::Value conf = MainConf({Port("P","Recording"),Port("Q","Recording")},
		through_c2 ? std::vector<Json::Value>{Connector("C1",{Connection("P","C2")}),Connector("C2",{Connection("C1","Q")})}
		           : std::vector<Json::Value>{Connector("C1",{Connection("P","Q")})});
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	CheckSubscriptions(conf);

	ClearAll(conf);
	CHECK(PublishAndWait(Rec("P"),Analog(5,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").Records().size() == 1);
	CHECK(Rec("Q").Records()[0].sender == (through_c2 ? "C2" : "C1"));
	CHECK(PublishAndWait(Rec("Q"),Analog(6,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(Rec("P").Records().size() == 1);
	CHECK(Rec("P").Records()[0].sender == "C1");
}

}

TEST_CASE(SUITE("Reload - port to port connection rewired through a connector and back"))
{
	ConfFiles files;
	const auto direct = MainConf({Port("P","Recording"),Port("Q","Recording")},{Connector("C1",{Connection("P","Q")})});
	const auto through = MainConf({Port("P","Recording"),Port("Q","Recording")},
		{Connector("C2",{Connection("C1","Q")}),Connector("C1",{Connection("P","C2")})});
	auto datacon = Start(files,direct);
	CheckPair(false);

	for(int i = 0; i < 3; i++)
	{
		//a connector that's created and one that's changed refer to each other
		INFO("round " << i);
		CHECK(datacon->DC().ReloadConfig(files.Write(through),1));
		CheckPair(true);
		//a connector that's deleted is referred to by one that's changed
		CHECK(datacon->DC().ReloadConfig(files.Write(direct),1));
		CheckPair(false);
	}
}

TEST_CASE(SUITE("Reload - demand through a changed connector that no port is next to"))
{
	ConfFiles files;
	auto make_conf = [](int offset)
			     {
				     return MainConf({Port("P1","Recording"),Port("P2","Recording"),Port("Q","Recording")},
					     {Connector("M",{Connection("A1","Q"),Connection("A2","Q")},{IndexOffset("A1",offset)}),
						Connector("A2",{Connection("P2","M")}),
						Connector("A1",{Connection("P1","M")})});
			     };
	auto datacon = Start(files,make_conf(5));

	CHECK(PublishAndWait(Rec("P1"),State("P1",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PublishAndWait(Rec("P2"),State("P2",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(Rec("Q").DemandedBy("M"));

	//M is changed, but P1 and P2 aren't next to it, so they don't get disabled and tell it their state again
	const auto conf = make_conf(6);
	CHECK(datacon->DC().ReloadConfig(files.Write(conf),1));
	REQUIRE(WaitFor([&]{ return AllEnabled(conf); }));
	CheckSubscriptions(conf);

	//P2 is still connected
	CHECK(PublishAndWait(Rec("P1"),State("P1",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK(Rec("Q").DemandedBy("M"));
	CHECK(PublishAndWait(Rec("P2"),State("P2",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(Rec("Q").DemandedBy("M"));
}
