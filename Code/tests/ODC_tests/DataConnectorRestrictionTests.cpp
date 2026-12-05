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
 * DataConnectorRestrictionTests.cpp
 */

#include "ConnectorTestHelpers.h"
#include "TestTransforms.h"

using namespace odc;

#define SUITE(name) "DataConnectorRestrictionTestSuite - " name

TEST_CASE(SUITE("Events are routed by SourcePort"))
{
	Topology T(DeviceConf());

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceB"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 0);
	REQUIRE(T.B->Count() == 1);
	CHECK(T.B->Records()[0] == RecordingPort::Record{EventType::Analog,1,"deviceB","Conn"});
	CHECK(T.C->Count() == 0);

	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceC"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 0);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);
}

TEST_CASE(SUITE("Unmatched SourcePort is dropped"))
{
	Topology T(DeviceConf());

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceX"),"H") == CommandStatus::UNDEFINED);
	CHECK(SendEvent(*T.Conn,MakeAnalog(1,""),"H") == CommandStatus::UNDEFINED);
	CHECK(T.A->Count() == 0);
	CHECK(T.B->Count() == 0);
	CHECK(T.C->Count() == 0);
}

TEST_CASE(SUITE("Events with the sender's own name as SourcePort reach every restricted connection"))
{
	Topology T(DeviceConf());

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 1);
}

TEST_CASE(SUITE("Connection state reaches every restricted connection"))
{
	Topology T(DeviceConf());

	CHECK(SendEvent(*T.Conn,MakeConnectState("H",ConnectState::CONNECTED),"H") == CommandStatus::SUCCESS);
	CHECK(PortInDemand(*T.A,"Conn"));
	CHECK(PortInDemand(*T.B,"Conn"));
	CHECK(PortInDemand(*T.C,"Conn"));

	CHECK(SendEvent(*T.Conn,MakeConnectState("H",ConnectState::DISCONNECTED),"H") == CommandStatus::SUCCESS);
	CHECK_FALSE(PortInDemand(*T.A,"Conn"));
	CHECK_FALSE(PortInDemand(*T.B,"Conn"));
	CHECK_FALSE(PortInDemand(*T.C,"Conn"));
}

TEST_CASE(SUITE("Restriction applies in the reverse direction"))
{
	Topology T(HubConf({
		{"A",Strings({"deviceA"})}
	}));

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"A"),"A") == CommandStatus::SUCCESS);
	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceA"),"A") == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 2);

	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"Other"),"A") == CommandStatus::UNDEFINED);
	CHECK(T.H->Count() == 2);
}

TEST_CASE(SUITE("Restricted and unrestricted connections on one sender"))
{
	Topology T(HubConf({
		{"A",Json::Value()},{"B",Strings({"deviceB"})}
	}));

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceB"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);

	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceZ"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 2);
	CHECK(T.B->Count() == 1);

	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 3);
	CHECK(T.B->Count() == 2);
}

TEST_CASE(SUITE("Restricted and unrestricted statuses are combined"))
{
	Topology T(HubConf({
		{"A",Json::Value()},{"B",Strings({"deviceB"})}
	}));
	T.A->reply = CommandStatus::BLOCKED;

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceB"),"H") == CommandStatus::UNDEFINED);
	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceZ"),"H") == CommandStatus::BLOCKED);
}

TEST_CASE(SUITE("Restriction is matched after transforms"))
{
	Topology T(DeviceConf());
	DataConcentrator::ConnectorAddTransform(*T.Conn,"H",std::make_shared<SetSourceTransform>("Rewrite","deviceA","deviceB"));

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 0);
	REQUIRE(T.B->Count() == 1);
	CHECK(T.B->Records()[0].source == "deviceB");
}

TEST_CASE(SUITE("String and array forms are equivalent"))
{
	Topology T(HubConf({
		{"A",Json::Value("deviceA")},{"B",Strings({"deviceB"})},{"C",Strings({"deviceC1","deviceC2"})}
	}));

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::SUCCESS);
	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceB"),"H") == CommandStatus::SUCCESS);
	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"deviceC1"),"H") == CommandStatus::SUCCESS);
	CHECK(SendEvent(*T.Conn,MakeAnalog(4,"deviceC2"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 1);
	CHECK(T.C->Count() == 2);
}

TEST_CASE(SUITE("Empty restriction only passes the ports' own events"))
{
	Topology T(HubConf({
		{"A",Json::Value(Json::arrayValue)}
	}));

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::UNDEFINED);
	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"A"),"A") == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
}

TEST_CASE(SUITE("Invalid restriction skips the connection"))
{
	Json::Value badArray(Json::arrayValue);
	badArray.append("deviceA");
	badArray.append(5);

	SECTION("number")
	{
		Topology T(HubConf({
			{"A",Json::Value(5)},{"B",Strings({"deviceB"})}
		}));
		CHECK(DataConcentrator::ConnectorFlows(*T.Conn).size() == 2);
		CHECK_FALSE(Subscribed(*T.A,"Conn"));
		CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceB"),"H") == CommandStatus::SUCCESS);
		CHECK(T.B->Count() == 1);
	}
	SECTION("array with a non-string")
	{
		Topology T(HubConf({
			{"A",badArray},{"B",Strings({"deviceB"})}
		}));
		CHECK(DataConcentrator::ConnectorFlows(*T.Conn).size() == 2);
		CHECK_FALSE(Subscribed(*T.A,"Conn"));
		CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::UNDEFINED);
		CHECK(T.A->Count() == 0);
	}
}

TEST_CASE(SUITE("Duplicate restricted connections deliver once"))
{
	Json::Value conf = HubConf({
		{"A",Strings({"deviceA"})},{"A",Strings({"deviceA","deviceA2"})}
	});
	Topology T(conf);

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceA2"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 2);
	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 3);
}

TEST_CASE(SUITE("Restricted flows are indexed by SourcePort"))
{
	Topology T(DeviceConf());
	const auto& flows = DataConcentrator::ConnectorFlows(*T.Conn);

	CHECK(flows.size() == 4);
	CHECK(flows.at("H").All.empty());
	CHECK(flows.at("H").BySourcePort.size() == 4);
	CHECK(flows.at("H").BySourcePort.at("deviceA").size() == 1);
	CHECK(flows.at("H").BySourcePort.at("H").size() == 3);
	CHECK(flows.at("A").BySourcePort.at("deviceA").size() == 1);
	CHECK(flows.at("A").BySourcePort.at("A").size() == 1);
}

TEST_CASE(SUITE("Unrestricted flow takes precedence over a restricted one"))
{
	SECTION("unrestricted first")
	{
		Topology T(HubConf({
			{"A",Json::Value()},{"A",Strings({"deviceA"})}
		}));
		CHECK(DataConcentrator::ConnectorFlows(*T.Conn).at("H").BySourcePort.empty());
		CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::SUCCESS);
		CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceX"),"H") == CommandStatus::SUCCESS);
		CHECK(T.A->Count() == 2);
	}
	SECTION("restricted first")
	{
		Topology T(HubConf({
			{"A",Strings({"deviceA"})},{"A",Json::Value()}
		}));
		CHECK(DataConcentrator::ConnectorFlows(*T.Conn).at("H").BySourcePort.empty());
		CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceA"),"H") == CommandStatus::SUCCESS);
		CHECK(SendEvent(*T.Conn,MakeAnalog(2,"deviceX"),"H") == CommandStatus::SUCCESS);
		CHECK(T.A->Count() == 2);
	}
}

TEST_CASE(SUITE("ReplaceAddress redirects restricted routing"))
{
	Topology T(DeviceConf());

	T.B = nullptr;
	T.B = std::make_unique<RecordingPort>("B");
	DataConcentrator::ConnectorReplaceAddress(*T.Conn,"B",T.B.get());

	CHECK(SendEvent(*T.Conn,MakeAnalog(1,"deviceB"),"H") == CommandStatus::SUCCESS);
	CHECK(T.B->Count() == 1);
	CHECK(T.A->Count() == 0);
	CHECK(T.C->Count() == 0);

	CHECK(SendEvent(*T.Conn,MakeAnalog(2,"H"),"H") == CommandStatus::SUCCESS);
	CHECK(T.A->Count() == 1);
	CHECK(T.B->Count() == 2);
	CHECK(T.C->Count() == 1);

	T.H = nullptr;
	T.H = std::make_unique<RecordingPort>("H");
	DataConcentrator::ConnectorReplaceAddress(*T.Conn,"H",T.H.get());
	CHECK(SendEvent(*T.Conn,MakeAnalog(3,"B"),"B") == CommandStatus::SUCCESS);
	CHECK(T.H->Count() == 1);
}
