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
/**
 */
#include "TestDNP3Helpers.h"
#include "../PortLoader.h"
#include "../ThreadPool.h"
#include "opendatacon/IOTypes.h"
#include "json/json.h"
#include <atomic>
#include <catch.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <opendatacon/asio.h>
#include <thread>

#define SUITE(name) "DNP3EventHandlingTestSuite - " name

//TODO: Add TimeSync event handling tests

constexpr size_t num_indexes = 1024; //needs a multiple of 4 for the Analog Output Types
constexpr size_t test_timeout_ms = 20000;

constexpr size_t comms_idx = num_indexes;
constexpr size_t comms_ride_time_ms = 500;
constexpr size_t demand_stale_time = 1000;

constexpr const char* AnaOutTypes[] = {"AnalogOutputInt16", "AnalogOutputInt32", "AnalogOutputFloat32", "AnalogOutputDouble64"};

std::pair<std::shared_ptr<DataPort>,std::shared_ptr<DataPort>> MakePorts(const module_ptr portlib, const std::string& OutstationServerType = "PERSISTENT", const std::string& MasterServerType = "PERSISTENT", bool RideThroughDemandPause = true, size_t IntegrityScanRatems = 0, size_t FreezeScanRatems = 0, const Json::Value& ExtraConf = Json::objectValue)
{
	//make a config
	Json::Value conf = Json::objectValue;
	//add some points
	for(auto& PointType : {"Analogs", "Counters", "FrozenCounters", "Binaries", "OctetStrings", "BinaryControls", "AnalogControls", "BinaryOutputStatuses", "AnalogOutputStatuses"})
	{
		conf[PointType] = Json::arrayValue;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			Json::Value point = Json::objectValue;
			point["Index"] = Json::UInt(idx);
			conf[PointType].append(point);
		}
	}
	//add a mix of Analog Output Types
	for(Json::ArrayIndex idx = 0; idx < num_indexes; ++idx)
		conf["AnalogControls"][idx]["Type"] = AnaOutTypes[idx%4];

	//enable unsol
	conf["EnableUnsol"] = true;
	conf["UnsolClass1"] = true;
	conf["UnsolClass2"] = true;
	conf["UnsolClass3"] = true;
	conf["DisableUnsolOnStartup"] = true;
	conf["IntegrityScanRatems"] = Json::UInt(IntegrityScanRatems);
	conf["FreezeScanRatems"] = Json::UInt(FreezeScanRatems);
	conf["EventClass1ScanRatems"] = Json::UInt(0);
	conf["EventClass2ScanRatems"] = Json::UInt(0);
	conf["EventClass3ScanRatems"] = Json::UInt(0);
	conf["MaxBinaryEvents"] = Json::UInt(num_indexes+1);
	conf["MaxAnalogEvents"] = Json::UInt(num_indexes+1);
	conf["MaxCounterEvents"] = Json::UInt(num_indexes+1);
	conf["MaxFrozenCounterEvents"] = Json::UInt(num_indexes+1);
	conf["MaxBinaryOutputStatusEvents"] = Json::UInt(num_indexes+1);
	conf["MaxAnalogOutputStatusEvents"] = Json::UInt(num_indexes+1);
	conf["MaxOctetStringEvents"] = Json::UInt(num_indexes+1);

	conf["CommsPoint"]["Index"] = Json::UInt(comms_idx);
	conf["CommsPoint"]["FailValue"] = false;
	conf["CommsPoint"]["RideThroughTimems"] = Json::UInt(comms_ride_time_ms);
	conf["CommsPoint"]["RideThroughDemandPause"] = RideThroughDemandPause;
	conf["CommsPoint"]["StaleTimems"] = Json::UInt(demand_stale_time);

	for(const auto& key : ExtraConf.getMemberNames())
		conf[key] = ExtraConf[key];

	//make an outstation port
	conf["ServerType"] = OutstationServerType;
	newptr newOutstation = GetPortCreator(portlib, "DNP3Outstation");
	REQUIRE(newOutstation);
	delptr delOutstation = GetPortDestroyer(portlib, "DNP3Outstation");
	REQUIRE(delOutstation);
	auto OPUT = std::shared_ptr<DataPort>(newOutstation("OutstationUnderTest", "", conf), delOutstation);
	REQUIRE(OPUT);

	//make a master port
	conf["ServerType"] = MasterServerType;
	newptr newMaster = GetPortCreator(portlib, "DNP3Master");
	REQUIRE(newMaster);
	delptr delMaster = GetPortDestroyer(portlib, "DNP3Master");
	REQUIRE(delMaster);
	auto MPUT = std::shared_ptr<DataPort>(newMaster("MasterUnderTest", "", conf), delMaster);
	REQUIRE(MPUT);

	//get them to build themselves using their configs
	OPUT->Build();
	MPUT->Build();

	return std::make_pair(OPUT, MPUT);
}

bool WaitForLink(const std::shared_ptr<DataPort>& port, const std::string& FromStatusStr, const std::string& ToStatusStr, const size_t timeout_ms = 20000)
{
	unsigned int count = 0;
	while((port->GetStatus()["Result"].asString() == FromStatusStr) && count < timeout_ms)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
		count++;
	}
	while((port->GetStatus()["Result"].asString() != ToStatusStr) && count < timeout_ms)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
		count++;
	}
	return (port->GetStatus()["Result"].asString() == ToStatusStr);
}

template<odc::EventType ET, typename PayloadT>
void SendEvent(const std::shared_ptr<DataPort>& port, const size_t idx, PayloadT payload)
{
	const std::string src = "Test";

	if constexpr (std::is_same_v<PayloadT, ConnectState>)
		port->Event(payload,src);

	auto event = std::make_shared<odc::EventInfo>(ET, idx);
	event->SetPayload<ET>(std::move(payload));
	port->Event(event, src, std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}));
}

template<odc::EventType ET, typename ExpectedT>
bool CheckAnalogOutPayload(const std::shared_ptr<const EventInfo>& event, const ExpectedT& expected_payload)
{
	auto payload = event->GetPayload<ET>();
	if((double)expected_payload.first > std::numeric_limits<decltype(payload.first)>::max()
	   || (double)expected_payload.first < std::numeric_limits<decltype(payload.first)>::lowest())
	{
		if(payload.first == std::numeric_limits<decltype(payload.first)>::max()
		   || payload.first == std::numeric_limits<decltype(payload.first)>::lowest())
			return true;
	}
	auto delta = std::abs(expected_payload.first*0.0001);
	auto min = expected_payload.first - delta;
	auto max = expected_payload.first + delta;
	if(payload.first >= min && payload.first <= max)
		return true;
	UNSCOPED_INFO("Payload is " << payload.first << ", expected " << min << " to " << max);
	return false;
}

template<odc::EventType ET, typename PayloadT>
void CheckPointDB(const std::shared_ptr<DataPort>& port, const std::vector<PayloadT>& payloads)
{
	size_t ms_count = 0;
	for(size_t idx = 0; idx < num_indexes; ++idx)
	{
		auto event = port->pEventDB()->Get(ET, idx);
		auto expected_payload = payloads.at(idx);
		bool payload_as_expected = false;
		do
		{
			if(ET >= odc::EventType::AnalogOutputInt16 && ET <= odc::EventType::AnalogOutputDouble64)
			{
				(event = port->pEventDB()->Get(odc::EventType::AnalogOutputInt16, idx))
				|| (event = port->pEventDB()->Get(odc::EventType::AnalogOutputInt32, idx))
				|| (event = port->pEventDB()->Get(odc::EventType::AnalogOutputFloat32, idx))
				|| (event = port->pEventDB()->Get(odc::EventType::AnalogOutputDouble64, idx));
			}
			else
				event = port->pEventDB()->Get(ET, idx);
			if(event)
			{
				try
				{
					if constexpr(ET >= odc::EventType::AnalogOutputInt16 && ET <= odc::EventType::AnalogOutputDouble64)
					{
						switch(event->GetEventType())
						{
							case odc::EventType::AnalogOutputInt16:
								payload_as_expected = CheckAnalogOutPayload<odc::EventType::AnalogOutputInt16>(event, expected_payload);
								break;
							case odc::EventType::AnalogOutputInt32:
								payload_as_expected = CheckAnalogOutPayload<odc::EventType::AnalogOutputInt32>(event, expected_payload);
								break;
							case odc::EventType::AnalogOutputFloat32:
								payload_as_expected = CheckAnalogOutPayload<odc::EventType::AnalogOutputFloat32>(event, expected_payload);
								break;
							case odc::EventType::AnalogOutputDouble64:
								payload_as_expected = CheckAnalogOutPayload<odc::EventType::AnalogOutputDouble64>(event, expected_payload);
								break;
							default:
								break;
						}
						if(payload_as_expected)
							break;
					}
					else
					{
						auto payload = event->GetPayload<ET>();
						if(payload == expected_payload)
						{
							payload_as_expected = true;
							break;
						}
						if constexpr(ET == EventType::OctetString || ET == EventType::ControlRelayOutputBlock)
							UNSCOPED_INFO("Payload is " << ToString(payload) << ", expected " << ToString(expected_payload));
						else
							UNSCOPED_INFO("Payload is " << payload << ", expected " << expected_payload);
					}
				}
				catch(std::exception& e)
				{
					UNSCOPED_INFO("No payload: " << e.what());
				}
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			ms_count += 50;
		} while(ms_count < test_timeout_ms);
		if(event)
		{
			CHECK(payload_as_expected);
		}
		CHECK(event);
	}
	CHECK(ms_count < test_timeout_ms);
}

TEST_CASE(SUITE("Analogs"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<double> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back((double)(rand()%100));
			SendEvent<odc::EventType::Analog>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::Analog>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Counters"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<uint32_t> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back((uint32_t)rand());
			SendEvent<odc::EventType::Counter>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::Counter>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("FrozenCounters"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<uint32_t> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back((uint32_t)rand());
			SendEvent<odc::EventType::FrozenCounter>(OPUT, idx, values.back());
		}
		//opendnp3 can't set a frozen counter value directly, so only the outstation's point DB is checked here
		CheckPointDB<odc::EventType::FrozenCounter>(OPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("MasterTriggeredFreeze"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Short integrity and freeze scan periods
		auto [OPUT, MPUT] = MakePorts(portlib, "PERSISTENT", "PERSISTENT", true, 200, 200);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		const size_t idx = 7;
		const uint32_t value = 123456;
		SendEvent<odc::EventType::Counter>(OPUT, idx, value);

		//the master should freeze the counter, then read the frozen value back
		size_t ms_count = 0;
		bool frozen_as_expected = false;
		while(!frozen_as_expected && ms_count < test_timeout_ms)
		{
			auto event = MPUT->pEventDB()->Get(odc::EventType::FrozenCounter, idx);
			if(event && event->HasPayload() && event->GetPayload<odc::EventType::FrozenCounter>() == value)
				frozen_as_expected = true;
			else
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				ms_count += 50;
			}
		}
		CHECK(frozen_as_expected);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Counter Quality Discontinuity"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		const size_t idx = 3;
		const uint32_t value = 4242;
		const auto quality = odc::QualityFlags::ONLINE | odc::QualityFlags::DISCONTINUITY;
		auto event = std::make_shared<odc::EventInfo>(odc::EventType::Counter, idx, "Test", quality);
		event->SetPayload<odc::EventType::Counter>(uint32_t(value));
		OPUT->Event(event, "Test", std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}));

		size_t ms_count = 0;
		bool as_expected = false;
		while(!as_expected && ms_count < test_timeout_ms)
		{
			auto mevent = MPUT->pEventDB()->Get(odc::EventType::Counter, idx);
			if(mevent && mevent->HasPayload() && mevent->GetPayload<odc::EventType::Counter>() == value
			   && (mevent->GetQuality() & odc::QualityFlags::DISCONTINUITY) == odc::QualityFlags::DISCONTINUITY)
				as_expected = true;
			else
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				ms_count += 50;
			}
		}
		CHECK(as_expected);

		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Counter Mapped To Analog"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		Json::Value conf = Json::objectValue;
		const size_t idx = 5;
		conf["Counters"] = Json::arrayValue;
		Json::Value point = Json::objectValue;
		point["Index"] = Json::UInt(idx);
		point["Type"] = "Analog";
		conf["Counters"].append(point);
		conf["FrozenCounters"] = Json::arrayValue;
		point["Index"] = Json::UInt(idx+1);
		conf["FrozenCounters"].append(point);
		conf["EnableUnsol"] = true;
		conf["UnsolClass1"] = true;
		conf["UnsolClass2"] = true;
		conf["UnsolClass3"] = true;
		conf["DisableUnsolOnStartup"] = true;
		conf["IntegrityScanRatems"] = Json::UInt(0);
		conf["EventClass1ScanRatems"] = Json::UInt(0);
		conf["EventClass2ScanRatems"] = Json::UInt(0);
		conf["EventClass3ScanRatems"] = Json::UInt(0);

		conf["ServerType"] = "PERSISTENT";
		newptr newOutstation = GetPortCreator(portlib, "DNP3Outstation");
		REQUIRE(newOutstation);
		delptr delOutstation = GetPortDestroyer(portlib, "DNP3Outstation");
		REQUIRE(delOutstation);
		auto OPUT = std::shared_ptr<DataPort>(newOutstation("OutstationUnderTest", "", conf), delOutstation);
		REQUIRE(OPUT);
		newptr newMaster = GetPortCreator(portlib, "DNP3Master");
		REQUIRE(newMaster);
		delptr delMaster = GetPortDestroyer(portlib, "DNP3Master");
		REQUIRE(delMaster);
		auto MPUT = std::shared_ptr<DataPort>(newMaster("MasterUnderTest", "", conf), delMaster);
		REQUIRE(MPUT);
		OPUT->Build();
		MPUT->Build();

		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//the mapped points live as Analog, not Counter/FrozenCounter
		CHECK_FALSE(MPUT->pEventDB()->Get(odc::EventType::Counter, idx));
		CHECK_FALSE(OPUT->pEventDB()->Get(odc::EventType::Counter, idx));
		CHECK(MPUT->pEventDB()->Get(odc::EventType::Analog, idx));
		CHECK(OPUT->pEventDB()->Get(odc::EventType::Analog, idx));
		CHECK_FALSE(MPUT->pEventDB()->Get(odc::EventType::FrozenCounter, idx+1));
		CHECK(MPUT->pEventDB()->Get(odc::EventType::Analog, idx+1));

		const double value = 1234;
		SendEvent<odc::EventType::Analog>(OPUT, idx, value);

		size_t ms_count = 0;
		bool as_expected = false;
		while(!as_expected && ms_count < test_timeout_ms)
		{
			auto event = MPUT->pEventDB()->Get(odc::EventType::Analog, idx);
			if(event && event->HasPayload() && event->GetPayload<odc::EventType::Analog>() == value)
				as_expected = true;
			else
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				ms_count += 50;
			}
		}
		CHECK(as_expected);
		CHECK_FALSE(MPUT->pEventDB()->Get(odc::EventType::Counter, idx));

		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Binaries"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<bool> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back(rand()>RAND_MAX/2);
			SendEvent<odc::EventType::Binary>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::Binary>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("OctetStrings"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<odc::OctetStringBuffer> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back(std::to_string(idx));
			SendEvent<odc::EventType::OctetString>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::OctetString>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("BinaryControls"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<typename EventTypePayload<odc::EventType::ControlRelayOutputBlock>::type> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			typename EventTypePayload<odc::EventType::ControlRelayOutputBlock>::type value;
			value.count = rand()%256;
			values.push_back(value);
			SendEvent<odc::EventType::ControlRelayOutputBlock>(MPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::ControlRelayOutputBlock>(OPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("BinaryControls - batched"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		Json::Value batch_conf;
		batch_conf["MaxCommandBatchCount"] = 16;
		batch_conf["MaxCommandBatchPeriodms"] = 100;
		auto [OPUT, MPUT] = MakePorts(portlib, "PERSISTENT", "PERSISTENT", true, 0, 0, batch_conf);
		ThreadPool thread_pool(1);
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		auto num_success = std::make_shared<std::atomic_size_t>(0);
		auto num_results = std::make_shared<std::atomic_size_t>(0);
		auto cb = std::make_shared<std::function<void (CommandStatus status)>>([num_success,num_results](CommandStatus status)
			{
				if(status == CommandStatus::SUCCESS)
					(*num_success)++;
				(*num_results)++;
			});

		//send a burst, including some repeats of the same point
		std::vector<typename EventTypePayload<odc::EventType::ControlRelayOutputBlock>::type> values(num_indexes);
		size_t num_sent = 0;
		for(size_t repeat = 0; repeat < 2; ++repeat)
		{
			for(size_t idx = 0; idx < num_indexes; ++idx)
			{
				if(repeat && idx%3)
					continue;
				values[idx].count = rand()%256;
				auto event = std::make_shared<odc::EventInfo>(odc::EventType::ControlRelayOutputBlock, idx);
				event->SetPayload<odc::EventType::ControlRelayOutputBlock>(EventTypePayload<odc::EventType::ControlRelayOutputBlock>::type(values[idx]));
				MPUT->Event(event, "Test", cb);
				num_sent++;
			}
		}
		CheckPointDB<odc::EventType::ControlRelayOutputBlock>(OPUT, values);

		size_t count = 0;
		while(*num_results < num_sent && count++ < test_timeout_ms)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		CHECK(*num_results == num_sent);
		CHECK(*num_success == num_sent);

		//batching should take far fewer requests than commands
		auto num_requests = MPUT->GetStatistics()["transport"]["numTransportTx"].asUInt();
		CAPTURE(num_requests, num_sent);
		CHECK(num_requests < num_sent/2);

		OPUT->Disable();
		MPUT->Disable();
	}
	UnLoadModule(portlib);
	TestTearDown();
}

template<odc::EventType ET>
void CheckAnalogOutRange(const std::shared_ptr<DataPort>& MPUT, const std::shared_ptr<DataPort>& OPUT, const double min, const double max)
{
	typename EventTypePayload<ET>::type value = {min, CommandStatus::SUCCESS};
	size_t num_values = num_indexes/4;
	auto step_size = (max-min)/(num_values-1);
	//send a value to each index
	std::vector<typename EventTypePayload<ET>::type> values;
	for(size_t idx = 0; idx < num_indexes; ++idx)
	{
		SendEvent<ET>(MPUT, idx, value);
		values.push_back(value);
		if(idx%4 == 3 && idx < num_indexes-1)
			value.first += step_size;
	}
	CheckPointDB<ET>(OPUT, values);
}

TEST_CASE(SUITE("AnalogControls"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		CheckAnalogOutRange<odc::EventType::AnalogOutputDouble64>(MPUT, OPUT, -4e38, 4e38);
		CheckAnalogOutRange<odc::EventType::AnalogOutputFloat32>(MPUT, OPUT, -2500000000, 2500000000);
		CheckAnalogOutRange<odc::EventType::AnalogOutputInt32>(MPUT, OPUT, -40000, 40000);
		CheckAnalogOutRange<odc::EventType::AnalogOutputInt16>(MPUT, OPUT, std::numeric_limits<int16_t>::lowest(), std::numeric_limits<int16_t>::max());

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("AnalogOutputStatuses"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<double> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back(rand()>RAND_MAX/2);
			SendEvent<odc::EventType::AnalogOutputStatus>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::AnalogOutputStatus>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("BinaryOutputStatuses"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//send a value to each index
		std::vector<bool> values;
		for(size_t idx = 0; idx < num_indexes; ++idx)
		{
			values.push_back(rand()>RAND_MAX/2);
			SendEvent<odc::EventType::BinaryOutputStatus>(OPUT, idx, values.back());
		}
		CheckPointDB<odc::EventType::BinaryOutputStatus>(MPUT, values);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("ConnectState"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();

		//Trigger on-demand enablement of the port DNP3 stacks
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//Remove demand from Master - it should drop the connection
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));

		//Put it back
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//Remove demand from Outstation - it should drop the connection
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));

		//Put it back
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));

		//Remove demand from Master (again) - it should drop the connection
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));

		//This time send a fleeting connection - and do it a few times to be sure
		for (int i = 0; i < 10; ++i)
		{
			SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
			SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			CHECK(WaitForLink(MPUT,"N/A","Port enabled - link down"));
		}

		//And fleeting the opposite way
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link down","Port enabled - link up (unreset)"));
		for (int i = 0; i < 10; ++i)
		{
			SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
			SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			CHECK(WaitForLink(MPUT,"N/A","Port enabled - link up (unreset)"));
		}

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

bool WaitForCommsPoint(std::shared_ptr<DataPort> pPort, bool val, size_t timeout = test_timeout_ms)
{
	auto pIOS = odc::asio_service::Get();
	auto start_time = odc::msSinceEpoch();
	while((odc::msSinceEpoch() - start_time) < timeout)
	{
		auto event = pPort->pEventDB()->Get(odc::EventType::Binary, comms_idx);
		try
		{
			if(event->GetPayload<EventType::Binary>() == val
			   && event->GetQuality() == QualityFlags::ONLINE)
				break;
		}
		catch(std::exception&)
		{}
		if(!pIOS->poll_one()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return ((odc::msSinceEpoch() - start_time) < timeout);
}

bool WaitForQualityFlags(std::shared_ptr<DataPort> pPort, odc::EventType ET, size_t idx, odc::QualityFlags qual, size_t timeout = test_timeout_ms)
{
	auto pIOS = odc::asio_service::Get();
	auto start_time = odc::msSinceEpoch();
	while((odc::msSinceEpoch() - start_time) < timeout)
	{
		auto event = pPort->pEventDB()->Get(ET, idx);
		if((event->GetQuality() & qual) == qual)
			break;
		if(!pIOS->poll_one()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return ((odc::msSinceEpoch() - start_time) < timeout);
}

TEST_CASE(SUITE("CommsPoint RideThrough"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();

		//Trigger on-demand enablement of the port DNP3 stacks
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForCommsPoint(MPUT,true));

		//Get the OS to drop the connection, and measure the comms point ride-through time
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));
		auto start_time = odc::msSinceEpoch();
		CHECK(WaitForCommsPoint(MPUT,false));
		auto measured_duration = odc::msSinceEpoch() - start_time;
		CHECK(measured_duration > 0.9*comms_ride_time_ms);
		CHECK(measured_duration < 1.5*comms_ride_time_ms);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("CommsPoint RideThrough Pause"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();

		//Make sure the comms point doesn't go bad on first enablement (ridethrough starts as paused with no demand)
		CHECK_FALSE(WaitForCommsPoint(MPUT,false,comms_ride_time_ms*1.5));

		//Trigger on-demand enablement of the port DNP3 stacks
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForCommsPoint(MPUT,true));

		//Get the MS to drop the connection and make sure the comms point doesn't go off (ride-through paused)
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));
		CHECK_FALSE(WaitForCommsPoint(MPUT,false,comms_ride_time_ms*1.5));

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("CommsPoint RideThrough Pause Stale"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();

		//Load up an event in the OS
		auto event = std::make_shared<EventInfo>(odc::EventType::Analog,42);
		event->SetPayload<odc::EventType::Analog>(42.0);
		OPUT->Event(event,"",std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}));

		//Trigger on-demand enablement of the port DNP3 stacks
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForCommsPoint(MPUT,true));

		//Wait for online point
		CHECK(WaitForQualityFlags(MPUT,odc::EventType::Analog, 42, odc::QualityFlags::ONLINE));

		//Get the MS to drop the connection and make sure the comms point doesn't go off (ride-through paused)
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
		auto timer_start = msSinceEpoch();
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));
		CHECK_FALSE(WaitForCommsPoint(MPUT,false,comms_ride_time_ms*1.5));
		//should still be online
		CHECK(WaitForQualityFlags(MPUT,odc::EventType::Analog, 42, odc::QualityFlags::ONLINE, 100));

		//Wait for stale (RESTART quality) - The timestamp should have updated when it went stale
		CHECK(WaitForQualityFlags(MPUT,odc::EventType::Analog, 42, odc::QualityFlags::RESTART));
		auto stale_event = MPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		CHECK(stale_event->GetTimestamp()>timer_start);
		CHECK(stale_event->GetTimestamp()-timer_start > 0.95*demand_stale_time);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Initial Point Timestamps"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		auto now = msSinceEpoch();
		ThreadPool thread_pool(1); //TODO: Use more threads

		//Check the initial point db entries
		auto init_event = MPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		CHECK(init_event->GetQuality() == odc::QualityFlags::RESTART);
		CHECK(init_event->GetTimestamp() >= now-1000);
		CHECK(init_event->GetTimestamp() <= now);

		//Only enable the master
		MPUT->Enable();
		//Trigger on-demand enablement of the port DNP3 stack
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);

		//It has nothing to connect to, so wait for COMM_LOST after ride-through
		CHECK(WaitForQualityFlags(MPUT,odc::EventType::Analog, 42, odc::QualityFlags::COMM_LOST));
		auto comm_lost_event = MPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		//The timestamp should have updated when it went comm lost
		CHECK_FALSE(comm_lost_event->GetTimestamp() == init_event->GetTimestamp());
		CHECK(comm_lost_event->GetTimestamp() > init_event->GetTimestamp());
		CHECK((comm_lost_event->GetTimestamp() - init_event->GetTimestamp()) > comms_ride_time_ms*0.9);

		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("Quality Changes"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND");
		auto now = msSinceEpoch();
		ThreadPool thread_pool(1); //TODO: Use more threads

		//Check the initial point db entries
		auto init_event = OPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		CHECK(init_event->GetQuality() == odc::QualityFlags::RESTART);
		CHECK(init_event->GetTimestamp() >= now-1000);
		CHECK(init_event->GetTimestamp() <= now);

		//Only enable the outstation
		OPUT->Enable();

		//Leave disconnected, and feed it a quality change event
		auto qchange_event = std::make_shared<odc::EventInfo>(odc::EventType::AnalogQuality,42,"");
		qchange_event->SetPayload<odc::EventType::AnalogQuality>(init_event->GetQuality()|odc::QualityFlags::OVERRANGE);
		OPUT->Event(qchange_event,"",std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}));

		//Check to make sure the underlying point quality and timestamp got updated
		auto latest_event = OPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		CHECK(latest_event->GetTimestamp() == qchange_event->GetTimestamp());
		CHECK((latest_event->GetQuality()&odc::QualityFlags::OVERRANGE) == odc::QualityFlags::OVERRANGE);

		//Send an ONLINE quality change, even though the point is still uninitialised
		auto qonline_event = std::make_shared<odc::EventInfo>(odc::EventType::AnalogQuality,42,"");
		qonline_event->SetPayload<odc::EventType::AnalogQuality>(odc::QualityFlags::ONLINE);
		qonline_event->SetTimestamp(msSinceEpoch()+10);
		OPUT->Event(qonline_event,"",std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}));

		//Check that the quality change didn't apply - it also caused an error to be logged
		latest_event = OPUT->pEventDB()->Get(odc::EventType::Analog, 42);
		CHECK_FALSE(latest_event->GetQuality() == odc::QualityFlags::ONLINE);
		CHECK_FALSE(latest_event->GetTimestamp() == qonline_event->GetTimestamp());

		OPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("CommsPoint RideThrough No-Pause"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("DNP3Port"));
	REQUIRE(portlib);
	{
		//Get some ports up and going
		auto [OPUT, MPUT] = MakePorts(portlib,"ONDEMAND","ONDEMAND",false);
		ThreadPool thread_pool(1); //TODO: Use more threads
		OPUT->Enable();
		MPUT->Enable();

		//on start, the comms point should indicate failed after the ride-through time
		auto start_time = odc::msSinceEpoch();
		CHECK(WaitForCommsPoint(MPUT,false));
		auto measured_duration = odc::msSinceEpoch() - start_time;
		CHECK(measured_duration > 0.9*comms_ride_time_ms);
		CHECK(measured_duration < 1.5*comms_ride_time_ms);

		//Trigger on-demand enablement of the port DNP3 stacks
		SendEvent<odc::EventType::ConnectState>(OPUT, 0, ConnectState::CONNECTED);
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::CONNECTED);
		CHECK(WaitForCommsPoint(MPUT,true));

		//Get the MS to drop the connection, and measure the comms point ride-through time
		SendEvent<odc::EventType::ConnectState>(MPUT, 0, ConnectState::DISCONNECTED);
		CHECK(WaitForLink(MPUT,"Port enabled - link up (unreset)","Port enabled - link down"));
		start_time = odc::msSinceEpoch();
		CHECK(WaitForCommsPoint(MPUT,false));
		measured_duration = odc::msSinceEpoch() - start_time;
		CHECK(measured_duration > 0.9*comms_ride_time_ms);
		CHECK(measured_duration < 1.5*comms_ride_time_ms);

		//turn things off
		OPUT->Disable();
		MPUT->Disable();
	}
	//Unload the library
	UnLoadModule(portlib);
	TestTearDown();
}
