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
 * DataConnectorRestrictionReloadTests.cpp
 *
 * Replays the steps DataConcentrator::ReloadConfig takes, on a connector with restricted connections.
 */

#include "ConnectorTestHelpers.h"

using namespace odc;

#define SUITE(name) "DataConnectorRestrictionReloadTestSuite - " name

TEST_CASE(SUITE("Leaf port replaced"))
{
	Topology T(DeviceConf());
	CHECK(PublishAndWait(*T.H,MakeConnectState("H",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(*T.B,"Conn"));

	ReplacePort(T.B);
	CheckInvariants(*T.Conn);
	CHECK(PortInDemand(*T.B,"Conn"));
	T.A->Clear(); T.C->Clear(); T.H->Clear();

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"deviceB")) == CommandStatus::SUCCESS);
	CHECK(T.B->Count() == 1);
	CHECK(T.A->Count() == 0);
	CHECK(T.C->Count() == 0);

	CHECK(PublishAndWait(*T.H,MakeAnalog(2,"deviceA")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);

	CHECK(PublishAndWait(*T.B,MakeAnalog(3,"B")) == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
}

TEST_CASE(SUITE("Hub port replaced"))
{
	Topology T(DeviceConf());
	CHECK(PublishAndWait(*T.C,MakeConnectState("C",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(*T.H,"Conn"));

	ReplacePort(T.H);
	CheckInvariants(*T.Conn);
	CHECK(PortInDemand(*T.H,"Conn"));
	T.A->Clear(); T.B->Clear(); T.C->Clear();

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"deviceA")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 0);
	CHECK(T.C->Count() == 0);

	CHECK(PublishAndWait(*T.H,MakeConnectState("H",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	CHECK(PortInDemand(*T.A,"Conn"));
	CHECK(PortInDemand(*T.B,"Conn"));
	CHECK(PortInDemand(*T.C,"Conn"));

	CHECK(PublishAndWait(*T.C,MakeAnalog(2,"C")) == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
}

TEST_CASE(SUITE("Restriction list edited"))
{
	Topology T(DeviceConf());
	ReplaceConnector(T.Conn,HubConf({
		{"A",Strings({"deviceA"})},{"B",Strings({"deviceX"})},{"C",Strings({"deviceC"})}
	}));
	CheckInvariants(*T.Conn);

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"deviceB")) == CommandStatus::UNDEFINED);
	CHECK(T.B->Count() == 0);

	CHECK(PublishAndWait(*T.H,MakeAnalog(2,"deviceX")) == CommandStatus::SUCCESS);
	CHECK(T.B->Count() == 1);
	CHECK(T.A->Count() == 0);
	CHECK(T.C->Count() == 0);
}

TEST_CASE(SUITE("Restriction removed and added"))
{
	Topology T(DeviceConf());

	ReplaceConnector(T.Conn,HubConf({
		{"A",Json::Value()},{"B",Json::Value()},{"C",Json::Value()}
	}));
	CheckInvariants(*T.Conn);
	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"deviceB")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);

	ReplaceConnector(T.Conn,DeviceConf());
	CheckInvariants(*T.Conn);
	CHECK(PublishAndWait(*T.H,MakeAnalog(2,"deviceB")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 2);
	CHECK(T.C->Count() == 1);
}

TEST_CASE(SUITE("Restricted connection removed"))
{
	Topology T(DeviceConf());
	ReplaceConnector(T.Conn,HubConf({
		{"A",Strings({"deviceA"})},{"C",Strings({"deviceC"})}
	}));
	CheckInvariants(*T.Conn);
	CHECK_FALSE(Subscribed(*T.B,"Conn"));

	CHECK(PublishAndWait(*T.H,MakeAnalog(1,"deviceA")) == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(PublishAndWait(*T.H,MakeAnalog(2,"deviceB")) == CommandStatus::UNDEFINED);
	CHECK(T.B->Count() == 0);
	CHECK(PublishAndWait(*T.H,MakeAnalog(3,"deviceC")) == CommandStatus::SUCCESS);
	CHECK(T.C->Count() == 1);
}

TEST_CASE(SUITE("Restricted connector removed"))
{
	Topology T(DeviceConf());
	RemoveConnector(T.Conn);

	for(auto port : {T.H.get(),T.A.get(),T.B.get(),T.C.get()})
		CHECK_FALSE(Subscribed(*port,"Conn"));
}
