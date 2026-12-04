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
 * DataConnectorDemandTests.cpp
 *
 * Connection state events and demand (what on-demand ports, like DNP3 with ONDEMAND, act on) through connectors.
 */

#include "ConnectorTestHelpers.h"
#include <random>

using namespace odc;

#define SUITE(name) "DataConnectorDemandTestSuite - " name

TEST_CASE(SUITE("A port sees the demand already updated when the connection state event arrives"))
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

	CHECK(SendEvent(Conn,MakeConnectState("H1",ConnectState::CONNECTED),"H1") == CommandStatus::SUCCESS);
	CHECK(SendEvent(Conn,MakeConnectState("H2",ConnectState::CONNECTED),"H2") == CommandStatus::SUCCESS);
	//H2 is still demanding
	CHECK(SendEvent(Conn,MakeConnectState("H1",ConnectState::DISCONNECTED),"H1") == CommandStatus::SUCCESS);
	CHECK(SendEvent(Conn,MakeConnectState("H2",ConnectState::DISCONNECTED),"H2") == CommandStatus::SUCCESS);

	CHECK(L.StateDemands() == std::vector<bool>{true,true,true,false});
}

TEST_CASE(SUITE("Demand is updated first through restricted flows"))
{
	Topology T(DeviceConf());

	CHECK(SendEvent(*T.Conn,MakeConnectState("H",ConnectState::CONNECTED),"H") == CommandStatus::SUCCESS);
	CHECK(SendEvent(*T.Conn,MakeConnectState("H",ConnectState::DISCONNECTED),"H") == CommandStatus::SUCCESS);
	for(auto pLeaf : {T.A.get(),T.B.get(),T.C.get()})
		CHECK(pLeaf->StateDemands() == std::vector<bool>{true,false});

	CHECK(SendEvent(*T.Conn,MakeConnectState("A",ConnectState::CONNECTED),"A") == CommandStatus::SUCCESS);
	CHECK(T.H->StateDemands() == std::vector<bool>{true});
}

TEST_CASE(SUITE("Demand is updated first across connector hops, and a hop only passes on changes"))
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

	CHECK(SendEvent(cons[0],MakeConnectState("P1",ConnectState::CONNECTED),"P1") == CommandStatus::SUCCESS);
	CHECK(SendEvent(cons[0],MakeConnectState("P2",ConnectState::CONNECTED),"P2") == CommandStatus::SUCCESS);
	//P2 is still demanding, so C1 doesn't tell C2
	CHECK(SendEvent(cons[0],MakeConnectState("P1",ConnectState::DISCONNECTED),"P1") == CommandStatus::SUCCESS);
	CHECK(SendEvent(cons[0],MakeConnectState("P2",ConnectState::DISCONNECTED),"P2") == CommandStatus::SUCCESS);

	CHECK(Q.StateDemands() == std::vector<bool>{true,true,false});
}

TEST_CASE(SUITE("Demand follows the connected senders through a random sequence"))
{
	TestEnv env;
	RecordingPort H1("H1");
	RecordingPort H2("H2");
	RecordingPort H3("H3");
	RecordingPort L1("L1");
	RecordingPort L2("L2");
	RecordingPort P1("P1");
	RecordingPort P2("P2");
	RecordingPort P3("P3");
	RecordingPort Q("Q");
	ConnectorSet cons;
	//L1 is wanted by H1. L2 by any of H1, H2 and H3.
	cons.Add("Direct",MakeConnectionConf({
		{"H1","L1"},{"H1","L2"},{"H2","L2"},{"H3","L2"}
	}));
	//Q is wanted by any of P1, P2 and P3, through two connectors
	cons.Add("C1",MakeConnectionConf({
		{"P1","C2"},{"P2","C2"},{"P3","C2"}
	}));
	cons.Add("C2",MakeConnectionConf({
		{"C1","Q"}
	}));
	cons.Start();

	std::mt19937 random(12345);
	std::map<std::string,bool> connected;
	const std::vector<std::string> senders{"H1","H2","H3","P1","P2","P3"};
	for(int step = 0; step < 300; step++)
	{
		const auto& sender = senders[random()%senders.size()];
		const auto choice = random()%10;
		const auto state = choice < 4 ? ConnectState::CONNECTED : choice < 8 ? ConnectState::DISCONNECTED : choice < 9 ? ConnectState::PORT_UP : ConnectState::PORT_DOWN;
		if(state == ConnectState::CONNECTED)
			connected[sender] = true;
		else if(state == ConnectState::DISCONNECTED)
			connected[sender] = false;

		INFO("step " << step << " " << sender << " " << ToString(state));
		SendEvent(cons[sender[0] == 'H' ? 0 : 1],MakeConnectState(sender,state),sender);

		CHECK(PortInDemand(L1,"Direct") == connected["H1"]);
		CHECK(PortInDemand(L2,"Direct") == (connected["H1"] || connected["H2"] || connected["H3"]));
		CHECK(PortInDemand(Q,"C2") == (connected["P1"] || connected["P2"] || connected["P3"]));
	}
}

namespace
{

//P1 and P2 reach Q through their own connector and then M. Neither is next to M.
struct DemandHops
{
	DemandHops()
	{
		cons.Add("A1",MakeConnectionConf({
				{"P1","M"}
			}));
		cons.Add("A2",MakeConnectionConf({
				{"P2","M"}
			}));
		cons.Add("M",MakeConnectionConf({
				{"A1","Q"},{"A2","Q"}
			}));
		cons.Start();
	}
	void Connect()
	{
		CHECK(PublishAndWait(P1,MakeConnectState("P1",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
		CHECK(PublishAndWait(P2,MakeConnectState("P2",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
		REQUIRE(PortInDemand(Q,"M"));
	}

	TestEnv env;
	RecordingPort P1{"P1"};
	RecordingPort P2{"P2"};
	RecordingPort Q{"Q"};
	ConnectorSet cons;
};

}

TEST_CASE(SUITE("Demand from other connectors survives a connector being replaced"))
{
	DemandHops T;
	T.Connect();

	ReplaceConnector(T.cons.Slot(2),MakeConnectionConf({
		{"A1","Q"},{"A2","Q"}
	}));

	//P2 is still connected
	CHECK(PublishAndWait(T.P1,MakeConnectState("P1",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(T.Q,"M"));
	CHECK(PublishAndWait(T.P2,MakeConnectState("P2",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(T.Q,"M"));
}

TEST_CASE(SUITE("Demand for a flow that's gone isn't carried over to a replaced connector"))
{
	DemandHops T;
	T.Connect();

	//no longer connects A2 to Q
	ReplaceConnector(T.cons.Slot(2),MakeConnectionConf({
		{"A1","Q"}
	}));
	CHECK(T.cons[2].GetDemands().at("Q") == Demands_t{
		{"A1",true}
	});

	CHECK(PublishAndWait(T.P1,MakeConnectState("P1",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(T.Q,"M"));
}

TEST_CASE(SUITE("Demand from ports isn't carried over to a replaced connector"))
{
	TestEnv env;
	RecordingPort H1("H1");
	RecordingPort H2("H2");
	RecordingPort L("L");
	ConnectorSet cons;
	cons.Add("C",MakeConnectionConf({
		{"H1","L"},{"H2","L"}
	}));
	cons.Start();
	CHECK(PublishAndWait(H1,MakeConnectState("H1",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PublishAndWait(H2,MakeConnectState("H2",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(L,"C"));

	//a reload disables and enables the ports, which then tell the new connector their state again - if they are connected
	ReplaceConnector(cons.Slot(0),MakeConnectionConf({
		{"H1","L"},{"H2","L"}
	}));
	CHECK(cons[0].GetDemands().count("L") == 0);

	//only H2 reconnects, so H1 must not be left holding the demand
	CHECK(PublishAndWait(H2,MakeConnectState("H2",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PublishAndWait(H2,MakeConnectState("H2",ConnectState::DISCONNECTED)) == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(L,"C"));
}
