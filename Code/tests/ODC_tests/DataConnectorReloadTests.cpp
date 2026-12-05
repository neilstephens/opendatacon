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
 * DataConnectorReloadTests.cpp
 *
 * Replays the steps DataConcentrator::ReloadConfig takes on ports and connectors.
 */

#include "ConnectorTestHelpers.h"

using namespace odc;

#define SUITE(name) "DataConnectorReloadTestSuite - " name

TEST_CASE(SUITE("Leaf port replaced"))
{
	Topology T;
	CHECK(PublishAndWait(*T.H,MakeConnectState("H",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(*T.B,"Conn"));

	ReplacePort(T.B);
	CheckInvariants(*T.Conn);
	CHECK(PortInDemand(*T.B,"Conn"));

	T.H->Clear(); T.A->Clear(); T.C->Clear(); T.B->Clear();

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"H")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);

	CHECK(PublishAndWait(*T.B,MakeAnalog(2,"B")) == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);
}

TEST_CASE(SUITE("Hub port replaced"))
{
	Topology T;
	CHECK(PublishAndWait(*T.A,MakeConnectState("A",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(*T.H,"Conn"));

	ReplacePort(T.H);
	CheckInvariants(*T.Conn);
	CHECK(PortInDemand(*T.H,"Conn"));

	T.A->Clear(); T.B->Clear(); T.C->Clear();

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"H")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);

	CHECK(PublishAndWait(*T.H,MakeConnectState("H",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(*T.A,"Conn"));
	CHECK(PortInDemand(*T.B,"Conn"));
	CHECK(PortInDemand(*T.C,"Conn"));

	CHECK(PublishAndWait(*T.C,MakeAnalog(2,"C")) == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
}

TEST_CASE(SUITE("Connector replaced"))
{
	Topology T;
	auto conf = MakeConnectionConf({
		{"H","A"},{"H","B"}
	});
	conf["Transforms"][0]["Type"] = "IndexOffset";
	conf["Transforms"][0]["Sender"] = "H";
	conf["Transforms"][0]["Parameters"]["Offset"] = 100;

	ReplaceConnector(T.Conn,conf);
	CheckInvariants(*T.Conn);

	for(auto port : {T.H.get(),T.A.get(),T.B.get()})
	{
		REQUIRE(Subscribed(*port,"Conn"));
		CHECK(port->GetSubscribers().at("Conn") == T.Conn.get());
	}
	CHECK_FALSE(Subscribed(*T.C,"Conn"));

	CHECK(PublishAndWait(*T.H,MakeAnalog(5,"H")) == CommandStatus::SUCCESS);
	REQUIRE(T.A->Count() == 1);
	REQUIRE(T.B->Count() == 1);
	CHECK(T.A->Records()[0].index == 105);
	CHECK(T.B->Records()[0].index == 105);
	CHECK(T.C->Count() == 0);

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"C"),"C") == CommandStatus::UNDEFINED);
	CHECK(T.H->Count() == 0);
}

TEST_CASE(SUITE("Connector replaced by one with no connections"))
{
	Topology T;
	ReplaceConnector(T.Conn,Json::Value());

	for(auto port : {T.H.get(),T.A.get(),T.B.get(),T.C.get()})
		CHECK_FALSE(Subscribed(*port,"Conn"));
}

TEST_CASE(SUITE("Connector removed"))
{
	Topology T;
	RemoveConnector(T.Conn);

	for(auto port : {T.H.get(),T.A.get(),T.B.get(),T.C.get()})
		CHECK_FALSE(Subscribed(*port,"Conn"));

	T.H->Publish(MakeAnalog(1,"H"));
	T.A->Publish(MakeAnalog(1,"A"));
	Pump(std::chrono::milliseconds(50));
	CHECK(T.H->Count() == 0);
	CHECK(T.A->Count() == 0);
	CHECK(T.B->Count() == 0);
	CHECK(T.C->Count() == 0);
}

TEST_CASE(SUITE("Port and its connector removed"))
{
	Topology T(MakeConnectionConf({
		{"H","A"},{"H","B"}
	}));
	auto Conn2 = std::make_unique<DataConnector>("Conn2","",MakeConnectionConf({
		{"H","C"}
	}));
	Conn2->Build();
	Conn2->Enable();
	REQUIRE(Subscribed(*T.H,"Conn2"));

	RemoveConnector(Conn2);
	T.C = nullptr;

	CHECK_FALSE(Subscribed(*T.H,"Conn2"));
	CheckInvariants(*T.Conn);

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"H")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
}

TEST_CASE(SUITE("Port shared by two connectors replaced"))
{
	Topology T(MakeConnectionConf({
		{"H","A"}
	}));
	auto Conn2 = std::make_unique<DataConnector>("Conn2","",MakeConnectionConf({
		{"H","B"}
	}));
	Conn2->Build();
	Conn2->Enable();

	ReplacePort(T.H);
	CheckInvariants(*T.Conn);
	CheckInvariants(*Conn2);

	CHECK(PublishAndWait(*T.A,MakeAnalog(1,"A")) == CommandStatus::SUCCESS);
	CHECK(PublishAndWait(*T.B,MakeAnalog(2,"B")) == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 2);

	CHECK(PublishAndWait(*T.H,MakeAnalog(3,"H")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 0);
}
