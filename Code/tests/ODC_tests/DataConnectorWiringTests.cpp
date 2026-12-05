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
 * DataConnectorWiringTests.cpp
 *
 * Connectors as the endpoints of other connectors' connections.
 */

#include "ConnectorTestHelpers.h"

using namespace odc;

#define SUITE(name) "DataConnectorWiringTestSuite - " name

TEST_CASE(SUITE("Port to port through two connectors"))
{
	TestEnv env;
	RecordingPort P("P");
	RecordingPort Q("Q");
	ConnectorSet cons;
	cons.Add("C1",MakeConnectionConf({
		{"P","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","Q"}
	}));
	cons.Start();
	CheckInvariants(cons[0]);
	CheckInvariants(cons[1]);

	CHECK(PublishAndWait(P,MakeAnalog(5,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Q.Count() == 1);
	CHECK(Q.Records()[0] == RecordingPort::Record{EventType::Analog,5,"P","C2"});
	CHECK(P.Count() == 0);

	CHECK(PublishAndWait(Q,MakeAnalog(6,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(P.Count() == 1);
	CHECK(P.Records()[0] == RecordingPort::Record{EventType::Analog,6,"Q","C1"});
	CHECK(Q.Count() == 1);
}

TEST_CASE(SUITE("Chain of three connectors"))
{
	TestEnv env;
	RecordingPort P("P");
	RecordingPort Q("Q");
	ConnectorSet cons;
	cons.Add("C1",MakeConnectionConf({
		{"P","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","C3"}
	}));
	cons.Add("C3",MakeConnectionConf({
		{"C2","Q"}
	}));
	cons.Start();

	CHECK(PublishAndWait(P,MakeAnalog(1,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Q.Count() == 1);
	CHECK(Q.Records()[0] == RecordingPort::Record{EventType::Analog,1,"P","C3"});

	CHECK(PublishAndWait(Q,MakeAnalog(2,"Q")) == CommandStatus::SUCCESS);
	REQUIRE(P.Count() == 1);
	CHECK(P.Records()[0] == RecordingPort::Record{EventType::Analog,2,"Q","C1"});
}

TEST_CASE(SUITE("Port and connector flows on the same sender"))
{
	TestEnv env;
	RecordingPort P("P");
	RecordingPort Q("Q");
	RecordingPort R("R");
	ConnectorSet cons;
	cons.Add("C1",MakeConnectionConf({
		{"P","Q"},{"P","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","R"}
	}));
	cons.Start();
	CheckInvariants(cons[0]);

	CHECK(PublishAndWait(P,MakeAnalog(1,"P")) == CommandStatus::SUCCESS);
	REQUIRE(Q.Count() == 1);
	REQUIRE(R.Count() == 1);
	CHECK(Q.Records()[0].sender == "C1");
	CHECK(R.Records()[0].sender == "C2");

	CHECK(PublishAndWait(R,MakeAnalog(2,"R")) == CommandStatus::SUCCESS);
	CHECK(P.Count() == 1);
	CHECK(P.Records()[0].sender == "C1");
	CHECK(Q.Count() == 1);

	R.reply = CommandStatus::BLOCKED;
	CHECK(PublishAndWait(P,MakeAnalog(3,"P")) == CommandStatus::UNDEFINED);
}

TEST_CASE(SUITE("Failure at the far end is reported to the origin"))
{
	TestEnv env;
	RecordingPort P("P");
	RecordingPort Q("Q",CommandStatus::BLOCKED);
	ConnectorSet cons;
	cons.Add("C1",MakeConnectionConf({
		{"P","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","Q"}
	}));
	cons.Start();

	CHECK(PublishAndWait(P,MakeAnalog(1,"P")) == CommandStatus::BLOCKED);
}

TEST_CASE(SUITE("Connection state is aggregated across connector hops"))
{
	TestEnv env;
	RecordingPort P1("P1");
	RecordingPort P2("P2");
	RecordingPort Q("Q");
	ConnectorSet cons;
	cons.Add("C1",MakeConnectionConf({
		{"P1","C2"},{"P2","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","Q"}
	}));
	cons.Start();

	CHECK_FALSE(PortInDemand(Q,"C2"));

	CHECK(PublishAndWait(P1,MakeConnectState("P1",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(Q,"C2"));
	CHECK(PublishAndWait(P2,MakeConnectState("P2",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(Q,"C2"));

	//still demanded by P2
	CHECK(PublishAndWait(P1,MakeConnectState("P1",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(Q,"C2"));

	CHECK(PublishAndWait(P2,MakeConnectState("P2",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(Q,"C2"));
}

TEST_CASE(SUITE("Fanout to per-device connectors"))
{
	FanoutTopology T;
	CheckInvariants(*T.Fanout);
	CheckInvariants(*T.DevA);
	CheckInvariants(*T.DevB);

	SECTION("hub to leaves")
	{
		CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceA")) == CommandStatus::SUCCESS);
		REQUIRE(T.LeafA->Count() == 1);
		CHECK(T.LeafA->Records()[0] == RecordingPort::Record{EventType::Analog,105,"deviceA","DevA"});
		CHECK(T.LeafB->Count() == 0);

		CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceB")) == CommandStatus::SUCCESS);
		REQUIRE(T.LeafB->Count() == 1);
		CHECK(T.LeafB->Records()[0] == RecordingPort::Record{EventType::Analog,205,"deviceB","DevB"});
		CHECK(T.LeafA->Count() == 1);

		CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"nobody")) == CommandStatus::UNDEFINED);
		CHECK(T.LeafA->Count() == 1);
		CHECK(T.LeafB->Count() == 1);
	}
	SECTION("leaves to hub")
	{
		CHECK(PublishAndWait(*T.LeafA,MakeAnalog(7,"LeafA")) == CommandStatus::SUCCESS);
		REQUIRE(T.Hub->Count() == 1);
		CHECK(T.Hub->Records()[0] == RecordingPort::Record{EventType::Analog,7,"LeafA","Fanout"});

		CHECK(PublishAndWait(*T.LeafB,MakeAnalog(8,"LeafB")) == CommandStatus::SUCCESS);
		REQUIRE(T.Hub->Count() == 2);
		CHECK(T.Hub->Records()[1] == RecordingPort::Record{EventType::Analog,8,"LeafB","Fanout"});
		CHECK(T.LeafA->Count() == 0);
		CHECK(T.LeafB->Count() == 0);

		//the restriction is evaluated at each hop
		CHECK(PublishAndWait(*T.LeafA,MakeAnalog(9,"Other")) == CommandStatus::UNDEFINED);
		CHECK(T.Hub->Count() == 2);
	}
	SECTION("connection state")
	{
		CHECK(PublishAndWait(*T.Hub,MakeConnectState("Hub",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
		CHECK(PortInDemand(*T.LeafA,"DevA"));
		CHECK(PortInDemand(*T.LeafB,"DevB"));

		CHECK(PublishAndWait(*T.LeafA,MakeConnectState("LeafA",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
		CHECK(PortInDemand(*T.Hub,"Fanout"));

		CHECK(PublishAndWait(*T.Hub,MakeConnectState("Hub",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
		CHECK_FALSE(PortInDemand(*T.LeafA,"DevA"));
		CHECK_FALSE(PortInDemand(*T.LeafB,"DevB"));
	}
}

TEST_CASE(SUITE("Restriction does not imply ports behind another connector"))
{
	TestEnv env;
	RecordingPort Hub("Hub");
	RecordingPort LeafA("LeafA");
	Json::Value fanout;
	fanout["Connections"][0]["Name"] = "HubtoDevA";
	fanout["Connections"][0]["Port1"] = "Hub";
	fanout["Connections"][0]["Port2"] = "DevA";
	fanout["Connections"][0]["EventSourceRestriction"] = "deviceA";
	ConnectorSet cons;
	cons.Add("Fanout",fanout);
	cons.Add("DevA",DeviceConf("A",100));
	cons.Start();

	CHECK(PublishAndWait(LeafA,MakeAnalog(1,"LeafA")) == CommandStatus::UNDEFINED);
	CHECK(Hub.Count() == 0);
}

TEST_CASE(SUITE("A loop of connectors ends when a transform drops the event"))
{
	TestEnv env;
	RecordingPort P("P");
	auto c1 = MakeConnectionConf({
		{"P","C2"},{"C2","C2"}
	});
	c1["Transforms"][0]["Type"] = "IndexOffset";
	c1["Transforms"][0]["Sender"] = "C2";
	c1["Transforms"][0]["Parameters"]["Offset"] = 10000;
	ConnectorSet cons;
	cons.Add("C1",c1);
	cons.Add("C2",MakeConnectionConf({
		{"C1","C1"}
	}));
	cons.Start();

	PublishAndWait(P,MakeAnalog(1,"P"));

	//P is a destination on every pass, until the index is out of range
	const auto records = P.Records();
	REQUIRE(records.size() == 6);
	for(size_t pass = 1; pass <= records.size(); pass++)
		CHECK(records[pass-1].index == 1+10000*pass);
}
