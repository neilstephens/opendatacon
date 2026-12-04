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
 * DemandMapTests.cpp
 */

#include <opendatacon/IOHandler.h>
#include <catch.hpp>
#include <thread>
#include <vector>

using namespace odc;

#define SUITE(name) "DemandMapTestSuite - " name

TEST_CASE(SUITE("One sender"))
{
	DemandMap demands;
	CHECK_FALSE(demands.InDemand("R"));

	//only the first CONNECTED from a sender is new
	CHECK(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S","R"));
	CHECK(demands.InDemand("R"));
	CHECK_FALSE(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S","R"));
	CHECK(demands.InDemand("R"));

	//DISCONNECTED is reported when nothing is left in demand
	CHECK(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S","R"));
	CHECK_FALSE(demands.InDemand("R"));
	CHECK(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S","R"));
	CHECK_FALSE(demands.InDemand("R"));

	//and connecting again is new again
	CHECK(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S","R"));
	CHECK(demands.InDemand("R"));
}

TEST_CASE(SUITE("Several senders"))
{
	DemandMap demands;
	CHECK(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S1","R"));
	CHECK(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S2","R"));
	CHECK(demands.MuxConnectionEvents(ConnectState::CONNECTED,"S3","R"));

	//still demanded by the others
	CHECK_FALSE(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S2","R"));
	CHECK(demands.InDemand("R"));
	CHECK_FALSE(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S1","R"));
	CHECK(demands.InDemand("R"));

	//a sender that was never connected changes nothing
	CHECK_FALSE(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S4","R"));
	CHECK(demands.InDemand("R"));

	CHECK(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S3","R"));
	CHECK_FALSE(demands.InDemand("R"));
}

TEST_CASE(SUITE("Disconnecting something that never connected"))
{
	DemandMap demands;
	CHECK(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S","R"));
	CHECK_FALSE(demands.InDemand("R"));
}

TEST_CASE(SUITE("Other states don't affect demand and are always passed on"))
{
	DemandMap demands;
	CHECK(demands.MuxConnectionEvents(ConnectState::PORT_UP,"S","R"));
	CHECK(demands.MuxConnectionEvents(ConnectState::PORT_DOWN,"S","R"));
	CHECK_FALSE(demands.InDemand("R"));

	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S","R");
	CHECK(demands.MuxConnectionEvents(ConnectState::PORT_UP,"S","R"));
	CHECK(demands.MuxConnectionEvents(ConnectState::PORT_DOWN,"S","R"));
	CHECK(demands.InDemand("R"));
}

TEST_CASE(SUITE("Receivers are independent"))
{
	DemandMap demands;
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S1","R1");
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S1","R2");
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S2","R2");

	CHECK(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S1","R1"));
	CHECK_FALSE(demands.InDemand("R1"));
	CHECK(demands.InDemand("R2"));
	CHECK_FALSE(demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S1","R2"));
	CHECK(demands.InDemand("R2"));
	CHECK_FALSE(demands.InDemand("Other"));
}

TEST_CASE(SUITE("A port's own demand is for the empty receiver name"))
{
	DemandMap demands;
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"Conn1","");
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"Conn2","");
	CHECK(demands.InDemand(""));
	demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"Conn1","");
	CHECK(demands.InDemand(""));
	demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"Conn2","");
	CHECK_FALSE(demands.InDemand(""));
}

TEST_CASE(SUITE("Demands can be read and set"))
{
	DemandMap demands;
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S1","R");
	demands.MuxConnectionEvents(ConnectState::CONNECTED,"S2","R");
	demands.MuxConnectionEvents(ConnectState::DISCONNECTED,"S2","R");

	const auto snapshot = demands.GetDemands();
	REQUIRE(snapshot.count("R") == 1);
	CHECK(snapshot.at("R") == Demands_t{
		{"S1",true},{"S2",false}
	});

	DemandMap restored;
	for(const auto& receiver : snapshot)
		for(const auto& sender : receiver.second)
			restored.SetDemand(sender.first,receiver.first,sender.second);
	CHECK(restored.GetDemands() == snapshot);
	CHECK(restored.InDemand("R"));

	//restored state behaves like the original
	CHECK(restored.MuxConnectionEvents(ConnectState::DISCONNECTED,"S1","R"));
	CHECK_FALSE(restored.InDemand("R"));
}

TEST_CASE(SUITE("Concurrent updates"))
{
	DemandMap demands;
	const int senders = 8;
	const int rounds = 2000;

	auto churn = [&](int sender, bool leave_connected)
			 {
				 const auto name = "S"+std::to_string(sender);
				 for(int i = 0; i < rounds; i++)
				 {
					 demands.MuxConnectionEvents(ConnectState::CONNECTED,name,"R");
					 demands.InDemand("R");
					 demands.MuxConnectionEvents(ConnectState::DISCONNECTED,name,"R");
				 }
				 if(leave_connected)
					 demands.MuxConnectionEvents(ConnectState::CONNECTED,name,"R");
			 };

	SECTION("all disconnected")
	{
		std::vector<std::thread> threads;
		for(int s = 0; s < senders; s++)
			threads.emplace_back(churn,s,false);
		for(auto& t : threads)
			t.join();
		CHECK_FALSE(demands.InDemand("R"));
	}
	SECTION("one left connected")
	{
		std::vector<std::thread> threads;
		for(int s = 0; s < senders; s++)
			threads.emplace_back(churn,s,s == 3);
		for(auto& t : threads)
			t.join();
		CHECK(demands.InDemand("R"));
		const auto snapshot = demands.GetDemands();
		for(const auto& sender : snapshot.at("R"))
			CHECK(sender.second == (sender.first == "S3"));
	}
}
