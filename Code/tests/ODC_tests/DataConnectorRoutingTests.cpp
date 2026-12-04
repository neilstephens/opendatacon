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
 * DataConnectorRoutingTests.cpp
 */

#include "ConnectorTestHelpers.h"

using namespace odc;

#define SUITE(name) "DataConnectorRoutingTestSuite - " name

TEST_CASE(SUITE("Bidirectional routing"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"}
	}));
	Conn.Build();
	Conn.Enable();

	CHECK(SendEvent(Conn,MakeAnalog(5,"H"),"H") == CommandStatus::SUCCESS);
	REQUIRE(A.Count() == 1);
	CHECK(A.Records()[0] == RecordingPort::Record{EventType::Analog,5,"H","Conn"});
	CHECK(H.Count() == 0);

	A.Clear();
	CHECK(SendEvent(Conn,MakeAnalog(6,"A"),"A") == CommandStatus::SUCCESS);
	REQUIRE(H.Count() == 1);
	CHECK(H.Records()[0] == RecordingPort::Record{EventType::Analog,6,"A","Conn"});
	CHECK(A.Count() == 0);
}

TEST_CASE(SUITE("One sender to several destinations"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	RecordingPort B("B");
	RecordingPort C("C");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"},{"H","B"},{"H","C"}
	}));
	Conn.Build();
	Conn.Enable();

	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);
	CHECK(B.Count() == 1);
	CHECK(C.Count() == 1);
	CHECK(H.Count() == 0);

	CHECK(SendEvent(Conn,MakeAnalog(2,"B"),"B") == CommandStatus::SUCCESS);
	CHECK(H.Count() == 1);
	CHECK(A.Count() == 1);
	CHECK(B.Count() == 1);
	CHECK(C.Count() == 1);
}

TEST_CASE(SUITE("Status callback aggregation"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	RecordingPort B("B");
	RecordingPort C("C");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"},{"H","B"},{"H","C"}
	}));
	Conn.Build();
	Conn.Enable();

	SECTION("all succeed")
	{
		CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	}
	SECTION("all the same failure")
	{
		A.reply = B.reply = C.reply = CommandStatus::BLOCKED;
		CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::BLOCKED);
	}
	SECTION("mixed results are undefined")
	{
		B.reply = CommandStatus::BLOCKED;
		CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::UNDEFINED);
		CHECK(A.Count() == 1);
		CHECK(C.Count() == 1);
	}
	SECTION("single destination status is passed through")
	{
		CHECK(SendEvent(Conn,MakeAnalog(1,"A"),"A") == CommandStatus::SUCCESS);
		H.reply = CommandStatus::TIMEOUT;
		CHECK(SendEvent(Conn,MakeAnalog(1,"A"),"A") == CommandStatus::TIMEOUT);
	}
}

TEST_CASE(SUITE("Unknown sender is discarded"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"}
	}));
	Conn.Build();
	Conn.Enable();

	CHECK(SendEvent(Conn,MakeAnalog(1,"Nobody"),"Nobody") == CommandStatus::UNDEFINED);
	CHECK(H.Count() == 0);
	CHECK(A.Count() == 0);
}

TEST_CASE(SUITE("Disabled connector discards events"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"}
	}));
	Conn.Build();

	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::UNDEFINED);
	CHECK(A.Count() == 0);

	Conn.Enable();
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);

	Conn.Disable();
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::UNDEFINED);
	CHECK(A.Count() == 1);
}

TEST_CASE(SUITE("Transform can drop events"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	auto conf = MakeConnectionConf({
		{"H","A"}
	});
	conf["Transforms"][0]["Type"] = "BlackHole";
	conf["Transforms"][0]["Sender"] = "H";
	DataConnector Conn("Conn","",conf);
	Conn.Build();
	Conn.Enable();

	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::UNDEFINED);
	CHECK(A.Count() == 0);

	//transforms are per sender
	CHECK(SendEvent(Conn,MakeAnalog(1,"A"),"A") == CommandStatus::SUCCESS);
	CHECK(H.Count() == 1);
}

TEST_CASE(SUITE("Transform modifies events for every destination"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	RecordingPort B("B");
	auto conf = MakeConnectionConf({
		{"H","A"},{"H","B"}
	});
	conf["Transforms"][0]["Type"] = "IndexOffset";
	conf["Transforms"][0]["Sender"] = "H";
	conf["Transforms"][0]["Parameters"]["Offset"] = 100;
	DataConnector Conn("Conn","",conf);
	Conn.Build();
	Conn.Enable();

	CHECK(SendEvent(Conn,MakeAnalog(5,"H"),"H") == CommandStatus::SUCCESS);
	REQUIRE(A.Count() == 1);
	REQUIRE(B.Count() == 1);
	CHECK(A.Records()[0].index == 105);
	CHECK(B.Records()[0].index == 105);

	CHECK(SendEvent(Conn,MakeAnalog(5,"A"),"A") == CommandStatus::SUCCESS);
	REQUIRE(H.Count() == 1);
	CHECK(H.Records()[0].index == 5);
}

TEST_CASE(SUITE("Transform Sender must be strings"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");

	//the index of an event from H once it reaches A
	auto IndexAtA = [&](const Json::Value& sender)
			    {
				    auto conf = MakeConnectionConf({
			{"H","A"}
		});
				    conf["Transforms"][0]["Type"] = "IndexOffset";
				    conf["Transforms"][0]["Sender"] = sender;
				    conf["Transforms"][0]["Parameters"]["Offset"] = 100;
				    DataConnector Conn("Conn","",conf);
				    Conn.Build();
				    Conn.Enable();

				    A.Clear();
				    CHECK(SendEvent(Conn,MakeAnalog(5,"H"),"H") == CommandStatus::SUCCESS);
				    REQUIRE(A.Count() == 1);
				    return A.Records()[0].index;
			    };

	CHECK(IndexAtA(Json::Value("H")) == 105);
	CHECK(IndexAtA(Strings({"X","H"})) == 105);

	//an invalid transform is skipped
	CHECK(IndexAtA(Json::Value(5)) == 5);
	auto mixed = Strings({"H"});
	mixed.append(5);
	CHECK(IndexAtA(mixed) == 5);
}

TEST_CASE(SUITE("Duplicate connections deliver once"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"},{"H","A"}
	}));
	Conn.Build();
	Conn.Enable();

	CHECK(DataConcentrator::ConnectorFlows(Conn).at("H").All.size() == 1);
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);
}

TEST_CASE(SUITE("Connection state forwarding"))
{
	TestEnv env;
	RecordingPort H1("H1");
	RecordingPort H2("H2");
	RecordingPort L("L");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H1","L"},{"H2","L"}
	}));
	Conn.Build();
	Conn.Enable();

	CHECK_FALSE(PortInDemand(L,"Conn"));

	CHECK(SendEvent(Conn,MakeConnectState("H1",ConnectState::CONNECTED),"H1") == CommandStatus::SUCCESS);
	CHECK(PortInDemand(L,"Conn"));
	CHECK(SendEvent(Conn,MakeConnectState("H2",ConnectState::CONNECTED),"H2") == CommandStatus::SUCCESS);
	CHECK(PortInDemand(L,"Conn"));

	//still demanded by H2
	CHECK(SendEvent(Conn,MakeConnectState("H1",ConnectState::DISCONNECTED),"H1") == CommandStatus::SUCCESS);
	CHECK(PortInDemand(L,"Conn"));

	CHECK(SendEvent(Conn,MakeConnectState("H2",ConnectState::DISCONNECTED),"H2") == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(L,"Conn"));

	//the events themselves are also delivered as normal events
	REQUIRE(L.Count() == 4);
	CHECK(L.Records()[0] == RecordingPort::Record{EventType::ConnectState,0,"H1","Conn"});
	CHECK(L.Records()[1] == RecordingPort::Record{EventType::ConnectState,0,"H2","Conn"});
}

TEST_CASE(SUITE("Connections are resolved in Build"))
{
	TestEnv env;
	RecordingPort H("H");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","BuildTestPortCreatedLater"}
	}));
	Conn.Enable();
	RecordingPort A("BuildTestPortCreatedLater");

	CHECK(DataConcentrator::ConnectorFlows(Conn).empty());
	CHECK_FALSE(Subscribed(H,"Conn"));
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::UNDEFINED);

	Conn.Build();
	CHECK(Subscribed(H,"Conn"));
	CHECK(Subscribed(A,"Conn"));
	CHECK(SendEvent(Conn,MakeAnalog(2,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);
}

TEST_CASE(SUITE("Build more than once"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"}
	}));
	Conn.Build();
	Conn.Build();
	Conn.Enable();

	CHECK(DataConcentrator::ConnectorFlows(Conn).at("H").All.size() == 1);
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);
}

TEST_CASE(SUITE("Invalid connections are skipped"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	Json::Value conf;
	conf["Connections"][0]["Name"] = "NoPort2";
	conf["Connections"][0]["Port1"] = "H";
	conf["Connections"][1]["Name"] = "NoPort1";
	conf["Connections"][1]["Port2"] = "A";
	conf["Connections"][2]["Name"] = "NoSuchPort";
	conf["Connections"][2]["Port1"] = "H";
	conf["Connections"][2]["Port2"] = "RoutingTestPortThatDoesNotExist";
	conf["Connections"][3]["Name"] = "Good";
	conf["Connections"][3]["Port1"] = "H";
	conf["Connections"][3]["Port2"] = "A";
	DataConnector Conn("Conn","",conf);
	Conn.Build();
	Conn.Enable();

	CHECK(DataConcentrator::ConnectorFlows(Conn).size() == 2);
	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(A.Count() == 1);
}

TEST_CASE(SUITE("Flows go in both directions of every connection"))
{
	TestEnv env;
	RecordingPort H("H");
	RecordingPort A("A");
	RecordingPort B("B");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"},{"H","B"}
	}));
	Conn.Build();

	const auto& flows = DataConcentrator::ConnectorFlows(Conn);
	CHECK(flows.size() == 3);

	REQUIRE(flows.count("H") == 1);
	const auto& from_H = flows.at("H").All;
	REQUIRE(from_H.size() == 2);
	CHECK(from_H[0].first == "A");
	CHECK(from_H[0].second == &A);
	CHECK(from_H[1].first == "B");
	CHECK(from_H[1].second == &B);

	for(const auto& [leaf, pLeaf] : {std::make_pair("A",&A),std::make_pair("B",&B)})
	{
		REQUIRE(flows.count(leaf) == 1);
		REQUIRE(flows.at(leaf).All.size() == 1);
		CHECK(flows.at(leaf).All[0].first == "H");
		CHECK(flows.at(leaf).All[0].second == &H);
	}
}

TEST_CASE(SUITE("ReplaceAddress redirects routing"))
{
	TestEnv env;
	auto pH = std::make_unique<RecordingPort>("H");
	auto pA = std::make_unique<RecordingPort>("A");
	RecordingPort B("B");
	DataConnector Conn("Conn","",MakeConnectionConf({
		{"H","A"},{"H","B"}
	}));
	Conn.Build();
	Conn.Enable();

	pA = nullptr;
	pA = std::make_unique<RecordingPort>("A");
	DataConcentrator::ConnectorReplaceAddress(Conn,"A",pA.get());

	CHECK(SendEvent(Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(pA->Count() == 1);
	CHECK(B.Count() == 1);

	pH = nullptr;
	pH = std::make_unique<RecordingPort>("H");
	DataConcentrator::ConnectorReplaceAddress(Conn,"H",pH.get());

	CHECK(SendEvent(Conn,MakeAnalog(2,"B"),"B") == CommandStatus::SUCCESS);
	CHECK(SendEvent(Conn,MakeAnalog(3,"A"),"A") == CommandStatus::SUCCESS);
	CHECK(pH->Count() == 2);
	CHECK(B.Count() == 1);
	CHECK(pA->Count() == 1);
}
