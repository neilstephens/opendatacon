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
 * DataConnectorWiringReloadTests.cpp
 *
 * Replays the steps DataConcentrator::ReloadConfig takes, on connectors that refer to each other.
 */

#include "ConnectorTestHelpers.h"

using namespace odc;

#define SUITE(name) "DataConnectorWiringReloadTestSuite - " name

namespace
{

void CheckAll(FanoutTopology& T)
{
	CheckInvariants(*T.Fanout);
	CheckInvariants(*T.DevA);
	CheckInvariants(*T.DevB);
}

//Hub to LeafA through Fanout and DevA, and back
void CheckRouteA(FanoutTopology& T, size_t offset)
{
	T.Hub->Clear(); T.LeafA->Clear(); T.LeafB->Clear();

	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceA")) == CommandStatus::SUCCESS);
	REQUIRE(T.LeafA->Count() == 1);
	CHECK(T.LeafA->Records()[0].index == 5+offset);
	CHECK(T.LeafB->Count() == 0);

	CHECK(PublishAndWait(*T.LeafA,MakeAnalog(7,"LeafA")) == CommandStatus::SUCCESS);
	REQUIRE(T.Hub->Count() == 1);
	CHECK(T.Hub->Records()[0].index == 7);
}

}

TEST_CASE(SUITE("Device connector changed twice"))
{
	FanoutTopology T;

	for(int offset : {150,175})
	{
		ReplaceConnector(T.DevA,DeviceConf("A",offset));
		CheckAll(T);
		CHECK(Subscribed(*T.DevA,"Fanout"));
		CHECK(Subscribed(*T.Fanout,"DevA"));
		CHECK(Subscribed(*T.LeafA,"DevA"));
		CheckRouteA(T,offset);
	}

	//the other device is unaffected
	T.LeafB->Clear();
	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceB")) == CommandStatus::SUCCESS);
	REQUIRE(T.LeafB->Count() == 1);
	CHECK(T.LeafB->Records()[0].index == 205);
}

TEST_CASE(SUITE("Fanout changed"))
{
	FanoutTopology T;

	ReplaceConnector(T.Fanout,FanoutConf({"A","B"}));
	CheckAll(T);
	CHECK(Subscribed(*T.Fanout,"DevA"));
	CHECK(Subscribed(*T.Fanout,"DevB"));
	CHECK(Subscribed(*T.Hub,"Fanout"));
	CheckRouteA(T,100);

	T.LeafB->Clear();
	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceB")) == CommandStatus::SUCCESS);
	REQUIRE(T.LeafB->Count() == 1);
}

TEST_CASE(SUITE("Fanout restriction edited"))
{
	FanoutTopology T;

	Json::Value fanout = FanoutConf({"A","B"});
	fanout["Connections"][1]["EventSourceRestriction"] = Strings({"deviceBx","LeafB"});
	ReplaceConnector(T.Fanout,fanout);
	CheckAll(T);

	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceB")) == CommandStatus::UNDEFINED);
	CHECK(T.LeafB->Count() == 0);
	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceBx")) == CommandStatus::SUCCESS);
	CHECK(T.LeafB->Count() == 1);
	CHECK(T.LeafA->Count() == 0);
}

TEST_CASE(SUITE("Hub and leaf ports changed"))
{
	FanoutTopology T;
	CHECK(PublishAndWait(*T.Hub,MakeConnectState("Hub",ConnectState::CONNECTED)) == CommandStatus::SUCCESS);
	REQUIRE(PortInDemand(*T.LeafA,"DevA"));

	ReplacePort(T.Hub);
	CheckAll(T);
	CheckRouteA(T,100);

	ReplacePort(T.LeafA);
	CheckAll(T);
	CHECK(PortInDemand(*T.LeafA,"DevA"));
	CheckRouteA(T,100);
}

TEST_CASE(SUITE("Device connector and its fanout connection removed"))
{
	FanoutTopology T;

	ReplaceConnector(T.Fanout,FanoutConf({"A"}));
	RemoveConnector(T.DevB);
	CheckInvariants(*T.Fanout);
	CheckInvariants(*T.DevA);
	CHECK_FALSE(Subscribed(*T.Fanout,"DevB"));
	CHECK_FALSE(Subscribed(*T.LeafB,"DevB"));

	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceB")) == CommandStatus::UNDEFINED);
	CHECK(T.LeafB->Count() == 0);
	CHECK(PublishAndWait(*T.Hub,MakeAnalog(5,"deviceA")) == CommandStatus::SUCCESS);
	CHECK(T.LeafA->Count() == 1);
}
