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
 * C_API_tests.cpp
 *
 *  Author: Neil Stephens
 */

#include <catch.hpp>

#include <opendatacon/Platform.h>
#include <opendatacon/odc_c_api.h>
#include <opendatacon/IOHandler.h>
#include <opendatacon/LogHelpers.h>
#include <opendatacon/util.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/ostream_sink.h>
#include <chrono>
#include <condition_variable>
#include <future>
#include <algorithm>
#include <mutex>
#include <optional>
#include <sstream>
#include <vector>

#include "CAPI/C_Port.h"
#include "CAPI/C_Transform.h"
#include "CAPI/C_Version.h"
#include <opendatacon/Translation.h>

#include "../PluginHelpers.h"
#include "../ThreadPool.h"

#include <spdlog/common.h>

extern spdlog::level::level_enum log_level;

// ---------------------------------------------------------------------------
//  Compile-time alignment checks between C API types and IOTypes.h
//  If any of these fail, the internal representation has changed and the
//  C API must be updated to match.
// ---------------------------------------------------------------------------

// --- EventType ---
static_assert(static_cast<uint8_t>(odc::EventType::Binary) == C_EventType_Binary, "");
static_assert(static_cast<uint8_t>(odc::EventType::DoubleBitBinary) == C_EventType_DoubleBitBinary, "");
static_assert(static_cast<uint8_t>(odc::EventType::Analog) == C_EventType_Analog, "");
static_assert(static_cast<uint8_t>(odc::EventType::Counter) == C_EventType_Counter, "");
static_assert(static_cast<uint8_t>(odc::EventType::FrozenCounter) == C_EventType_FrozenCounter, "");
static_assert(static_cast<uint8_t>(odc::EventType::BinaryOutputStatus) == C_EventType_BinaryOutputStatus, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputStatus) == C_EventType_AnalogOutputStatus, "");
static_assert(static_cast<uint8_t>(odc::EventType::BinaryCommandEvent) == C_EventType_BinaryCommandEvent, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogCommandEvent) == C_EventType_AnalogCommandEvent, "");
static_assert(static_cast<uint8_t>(odc::EventType::OctetString) == C_EventType_OctetString, "");
static_assert(static_cast<uint8_t>(odc::EventType::TimeAndInterval) == C_EventType_TimeAndInterval, "");
static_assert(static_cast<uint8_t>(odc::EventType::SecurityStat) == C_EventType_SecurityStat, "");
static_assert(static_cast<uint8_t>(odc::EventType::ControlRelayOutputBlock) == C_EventType_ControlRelayOutputBlock, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputInt16) == C_EventType_AnalogOutputInt16, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputInt32) == C_EventType_AnalogOutputInt32, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputFloat32) == C_EventType_AnalogOutputFloat32, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputDouble64) == C_EventType_AnalogOutputDouble64, "");
static_assert(static_cast<uint8_t>(odc::EventType::TimeSync) == C_EventType_TimeSync, "");
static_assert(static_cast<uint8_t>(odc::EventType::BinaryQuality) == C_EventType_BinaryQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::DoubleBitBinaryQuality) == C_EventType_DoubleBitBinaryQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogQuality) == C_EventType_AnalogQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::CounterQuality) == C_EventType_CounterQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::BinaryOutputStatusQuality) == C_EventType_BinaryOutputStatusQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::FrozenCounterQuality) == C_EventType_FrozenCounterQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::AnalogOutputStatusQuality) == C_EventType_AnalogOutputStatusQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::OctetStringQuality) == C_EventType_OctetStringQuality, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileAuth) == C_EventType_FileAuth, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileCommand) == C_EventType_FileCommand, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileCommandStatus) == C_EventType_FileCommandStatus, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileTransport) == C_EventType_FileTransport, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileTransportStatus) == C_EventType_FileTransportStatus, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileDescriptor) == C_EventType_FileDescriptor, "");
static_assert(static_cast<uint8_t>(odc::EventType::FileSpecString) == C_EventType_FileSpecString, "");
static_assert(static_cast<uint8_t>(odc::EventType::ConnectState) == C_EventType_ConnectState, "");

// --- CommandStatus ---
static_assert(static_cast<uint8_t>(odc::CommandStatus::SUCCESS) == C_CommandStatus_SUCCESS, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::TIMEOUT) == C_CommandStatus_TIMEOUT, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::NO_SELECT) == C_CommandStatus_NO_SELECT, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::FORMAT_ERROR) == C_CommandStatus_FORMAT_ERROR, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::NOT_SUPPORTED) == C_CommandStatus_NOT_SUPPORTED, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::ALREADY_ACTIVE) == C_CommandStatus_ALREADY_ACTIVE, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::HARDWARE_ERROR) == C_CommandStatus_HARDWARE_ERROR, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::LOCAL) == C_CommandStatus_LOCAL, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::TOO_MANY_OPS) == C_CommandStatus_TOO_MANY_OPS, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::NOT_AUTHORIZED) == C_CommandStatus_NOT_AUTHORIZED, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::AUTOMATION_INHIBIT) == C_CommandStatus_AUTOMATION_INHIBIT, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::PROCESSING_LIMITED) == C_CommandStatus_PROCESSING_LIMITED, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::OUT_OF_RANGE) == C_CommandStatus_OUT_OF_RANGE, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::DOWNSTREAM_LOCAL) == C_CommandStatus_DOWNSTREAM_LOCAL, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::ALREADY_COMPLETE) == C_CommandStatus_ALREADY_COMPLETE, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::BLOCKED) == C_CommandStatus_BLOCKED, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::CANCELLED) == C_CommandStatus_CANCELLED, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::BLOCKED_OTHER_MASTER) == C_CommandStatus_BLOCKED_OTHER_MASTER, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::DOWNSTREAM_FAIL) == C_CommandStatus_DOWNSTREAM_FAIL, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::NON_PARTICIPATING) == C_CommandStatus_NON_PARTICIPATING, "");
static_assert(static_cast<uint8_t>(odc::CommandStatus::UNDEFINED) == C_CommandStatus_UNDEFINED, "");

// --- ControlCode ---
static_assert(static_cast<uint8_t>(odc::ControlCode::NUL) == C_ControlCode_NUL, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::PULSE_ON) == C_ControlCode_PULSE_ON, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::PULSE_OFF) == C_ControlCode_PULSE_OFF, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::LATCH_ON) == C_ControlCode_LATCH_ON, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::LATCH_OFF) == C_ControlCode_LATCH_OFF, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::CLOSE_PULSE_ON) == C_ControlCode_CLOSE_PULSE_ON, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::TRIP_PULSE_ON) == C_ControlCode_TRIP_PULSE_ON, "");
static_assert(static_cast<uint8_t>(odc::ControlCode::UNDEFINED) == C_ControlCode_UNDEFINED, "");

// --- ConnectState ---
static_assert(static_cast<int>(odc::ConnectState::PORT_UP) == C_ConnectState_PORT_UP, "");
static_assert(static_cast<int>(odc::ConnectState::CONNECTED) == C_ConnectState_CONNECTED, "");
static_assert(static_cast<int>(odc::ConnectState::DISCONNECTED) == C_ConnectState_DISCONNECTED, "");
static_assert(static_cast<int>(odc::ConnectState::PORT_DOWN) == C_ConnectState_PORT_DOWN, "");
static_assert(static_cast<int>(odc::ConnectState::UNDEFINED) == C_ConnectState_UNDEFINED, "");

// --- QualityFlags ---
static_assert(static_cast<uint16_t>(odc::QualityFlags::NONE) == C_QualityFlags_NONE, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::ONLINE) == C_QualityFlags_ONLINE, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::RESTART) == C_QualityFlags_RESTART, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::COMM_LOST) == C_QualityFlags_COMM_LOST, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::REMOTE_FORCED) == C_QualityFlags_REMOTE_FORCED, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::LOCAL_FORCED) == C_QualityFlags_LOCAL_FORCED, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::OVERRANGE) == C_QualityFlags_OVERRANGE, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::REFERENCE_ERR) == C_QualityFlags_REFERENCE_ERR, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::ROLLOVER) == C_QualityFlags_ROLLOVER, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::DISCONTINUITY) == C_QualityFlags_DISCONTINUITY, "");
static_assert(static_cast<uint16_t>(odc::QualityFlags::CHATTER_FILTER) == C_QualityFlags_CHATTER_FILTER, "");

// --- C_Payload alignment is sufficient for largest scalar ---
static_assert(alignof(C_Payload) >= alignof(double), "");

// --- Log level #defines match spdlog level enum values ---
static_assert(SPDLOG_LEVEL_TRACE    == C_LogLevel_Trace, "");
static_assert(SPDLOG_LEVEL_DEBUG    == C_LogLevel_Debug, "");
static_assert(SPDLOG_LEVEL_INFO     == C_LogLevel_Info, "");
static_assert(SPDLOG_LEVEL_WARN     == C_LogLevel_Warn, "");
static_assert(SPDLOG_LEVEL_ERROR    == C_LogLevel_Error, "");
static_assert(SPDLOG_LEVEL_CRITICAL == C_LogLevel_Critical, "");
static_assert(SPDLOG_LEVEL_OFF      == C_LogLevel_Off, "");

// ---------------------------------------------------------------------------
//  Test helpers
// ---------------------------------------------------------------------------

extern "C" { extern struct C_ODC_HostAPI* c_odc; }

static void TestSetup()
{
	odc::spdlog_drop_all();
	auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
	// Logger for the "opendatacon" framework
	auto pLibLogger = std::make_shared<spdlog::logger>("opendatacon", console_sink);
	pLibLogger->set_level(log_level);
	odc::spdlog_register_logger(pLibLogger);
	// Logger for mock C ports constructed without a logger name (defaults to Type+"Port")
	auto pMockLogger = std::make_shared<spdlog::logger>("MockCPort", console_sink);
	pMockLogger->set_level(log_level);
	odc::spdlog_register_logger(pMockLogger);
	// Logger for mock C transforms constructed without a logger name (defaults to Type)
	auto pTxLogger = std::make_shared<spdlog::logger>("TestTxType", console_sink);
	pTxLogger->set_level(log_level);
	odc::spdlog_register_logger(pTxLogger);
	// Logger for mock C UI plugins constructed without a logger name (defaults to Type)
	auto pUILogger = std::make_shared<spdlog::logger>("TestUIType", console_sink);
	pUILogger->set_level(log_level);
	odc::spdlog_register_logger(pUILogger);
}

static void TestTearDown()
{
	odc::spdlog_flush_all();
}

TEST_CASE("C API datetime options")
{
	TestSetup();
	//the host API vtable is handed to the library on its init, which happens when a port of it is created
	auto port = std::make_shared<odc::C_Port>("MockC", "DateTimeHostPort", "conf.json", Json::Value(Json::objectValue), GetCurrentModule());
	REQUIRE(c_odc != nullptr);
	const auto& host = *c_odc;

	char buf[64]{};
	uint64_t ms = 99;
	C_DateTimeOptions options = C_DATETIME_OPTIONS_INIT;

	REQUIRE(host.ms_since_epoch_to_datetime(1784118896123,&options,buf,sizeof(buf)) == 0);
	CHECK(std::string(buf) == "2026-07-15T12:34:56.123+00:00");
	REQUIRE(host.datetime_to_ms_since_epoch("2026-07-15T12:34:56.123Z",&options,&ms) == 0);
	CHECK(ms == 1784118896123);

	options.zone = "+05:45";
	REQUIRE(host.ms_since_epoch_to_datetime(ms,&options,buf,sizeof(buf)) == 0);
	CHECK(std::string(buf) == "2026-07-15T18:19:56.123+05:45");
	CHECK(host.datetime_to_ms_since_epoch("2026-07-15T18:19:56.123+05:30",&options,&ms) != 0);
	CHECK(ms == 1784118896123);

	CHECK(host.ms_since_epoch_to_datetime(ms,&options,buf,2) != 0);
	CHECK(host.ms_since_epoch_to_datetime(ms,&options,nullptr,64) != 0);
	CHECK(host.datetime_to_ms_since_epoch(nullptr,&options,&ms) != 0);

	options.zone = "America/New_York";
	options.format = "%F %T";
	CHECK(host.datetime_to_ms_since_epoch("2024-11-03 01:30:00.000",&options,&ms) != 0);
	options.ambiguous = C_DateTimeAmbiguous_Latest;
	REQUIRE(host.datetime_to_ms_since_epoch("2024-11-03 01:30:00.000",&options,&ms) == 0);
	CHECK(ms == 1730615400000);

	options.ambiguous = 99;
	CHECK(host.datetime_to_ms_since_epoch("2024-11-03 01:30:00.000",&options,&ms) != 0);

	CHECK(host.ms_since_epoch_to_datetime(0,nullptr,buf,sizeof(buf)) == 0);
	CHECK(std::string(buf) == "1970-01-01T00:00:00.000+00:00");
	CHECK(host.datetime_to_ms_since_epoch("1970-01-01T00:00:00.000Z",nullptr,&ms) == 0);
	CHECK(ms == 0);

	//the translation functions have callbacks from 2.0, so a library that was built for 1.x doesn't load
	CHECK(odc::CAPIVersionCompatible("2.0"));
	CHECK_FALSE(odc::CAPIVersionCompatible("1.2"));
	CHECK_FALSE(odc::CAPIVersionCompatible("2.1"));

	TestTearDown();
}

// A minimal DataPort subclass for subscribing to events
struct TestSubPort: public odc::DataPort
{
	using odc::DataPort::DataPort;
	using odc::IOHandler::Subscribe;
	using odc::IOHandler::UnSubscribe;
	int received = 0;
	void Enable() override {}
	void Disable() override {}
	void Build() override {}
	void Event(std::shared_ptr<const odc::EventInfo>, const std::string&,
		odc::SharedStatusCallback_t cb) override
	{ received++; if(cb) (*cb)(odc::CommandStatus::SUCCESS);}
	void ProcessElements(const Json::Value&) override {}
};

// ---------------------------------------------------------------------------
//  Direct C API function tests (no C++ wrapper)
// ---------------------------------------------------------------------------

TEST_CASE("C_API - mock_c_port direct calls")
{
	// odc_c_api_version
	auto ver = odc_c_api_version();
	REQUIRE(ver != nullptr);
	REQUIRE(std::string(ver) == "2.0");
	REQUIRE(std::string(odc_module_version()) == "0.3.2");

	// Create port
	void* inst = odc_port_create("TestType", "TestPort", "{}");
	REQUIRE(inst != nullptr);

	// Build
	odc_port_build(inst);

	// Enable / Disable
	odc_port_enable(inst);
	odc_port_disable(inst);

	// Send event (null callback = no invoke needed)
	C_EventInfo evt = C_EVENT_INFO_INIT;
	evt.event_type = C_EventType_Binary;
	evt.index = 42;
	evt.timestamp = 1000;
	evt.payload.binary_val = 1;
	odc_port_event(inst, &evt, "sender", nullptr);

	// Optional: stats JSON
	const char* stats = odc_port_stats_json(inst);
	REQUIRE(stats != nullptr);
	odc_port_free_string(stats);

	odc_port_destroy(inst);
}

TEST_CASE("C_API - mock_c_transform direct calls")
{
	void* inst = odc_transform_create("TestType", "TestTransform", "{}");
	REQUIRE(inst != nullptr);
	odc_transform_enable(inst);
	odc_transform_disable(inst);
	odc_transform_destroy(inst);
}

// ---------------------------------------------------------------------------
//  C_Port wrapper lifecycle
// ---------------------------------------------------------------------------

TEST_CASE("C_API - C_Port wrapper lifecycle")
{
	TestSetup();

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "LifecycleTestPort", "conf.json", overrides, self);
	REQUIRE(port != nullptr);

	port->Build();
	CHECK_FALSE(port->Enabled());
	port->Enable();
	CHECK(port->Enabled());
	port->Disable();
	CHECK_FALSE(port->Enabled());

	REQUIRE(port->GetCInst() != nullptr);
	REQUIRE(port->GetType() == "MockC");

	TestTearDown();
}

// ---------------------------------------------------------------------------
//  C API module version reporting
// ---------------------------------------------------------------------------

TEST_CASE("C_API - module release versions are keyed by library")
{
	TestSetup();
	{
		auto self = GetCurrentModule();
		REQUIRE(self != nullptr);
		auto overrides = Json::Value(Json::objectValue);

		auto port1 = std::make_shared<odc::C_Port>("MockC", "VersionPort1", "conf.json", overrides, self, "MockLib");
		auto port2 = std::make_shared<odc::C_Port>("MockC", "VersionPort2", "conf.json", overrides, self, "MockLib");
		auto transform = std::make_shared<odc::C_Transform>("MockTx", "VersionTransform", Json::objectValue, self, "MockLib");

		Json::Value modules(Json::objectValue);
		port1->AddModuleVersion(modules);
		port2->AddModuleVersion(modules);
		transform->AddModuleVersion(modules);
		CHECK(modules.size() == 1);
		CHECK(modules["MockLib"] == "0.3.2");
	}
	TestTearDown();
}

TEST_CASE("C_API - module without release version reports unknown")
{
	auto legacyLibrary = LoadModule(LEGACY_C_API_LIBRARY);
	REQUIRE(legacyLibrary != nullptr);
	odc::CAPIModuleVersion legacy("LegacyLib");
	legacy.Read(legacyLibrary);
	UnLoadModule(legacyLibrary);
	Json::Value modules(Json::objectValue);
	legacy.AddTo(modules);
	CHECK(modules["LegacyLib"] == "unknown");
}

// ---------------------------------------------------------------------------
//  C_Port event passthrough (tests odc_InvokeStatusCallback path)
// ---------------------------------------------------------------------------

TEST_CASE("C_API - C_Port event passthrough")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "EventPort", "conf.json", overrides, self);
	port->Build();
	port->Enable();

	auto event = std::make_shared<odc::EventInfo>(odc::EventType::Binary, 1, "test",
		odc::QualityFlags::ONLINE, 12345);

	auto status_result = std::make_shared<odc::CommandStatus>(odc::CommandStatus::UNDEFINED);
	auto status_cb = std::make_shared<std::function<void(odc::CommandStatus)>>(
		[status_result](odc::CommandStatus s) { *status_result = s; });

	port->Event(event, "sender", status_cb);

	for(int i = 0; i < 100; i++)
	{
		if(*status_result != odc::CommandStatus::UNDEFINED) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	REQUIRE(*status_result == odc::CommandStatus::SUCCESS);
	port->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  odc_PublishEvent with C_StatusCallbackFunc_t
// ---------------------------------------------------------------------------

TEST_CASE("C_API - odc_PublishEvent callback")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);

	// Publisher C_Port
	auto pub = std::make_shared<odc::C_Port>("MockC", "Publisher", "conf.json", overrides, self);
	pub->Build();
	pub->Enable();

	// Subscriber
	auto sub = std::make_shared<TestSubPort>("Subscriber", "conf.json", overrides);
	sub->Build();
	sub->Enable();
	pub->Subscribe(sub.get(), "Subscriber");

	// Build C event to publish via odc_PublishEvent
	C_EventInfo cevt = C_EVENT_INFO_INIT;
	cevt.event_type = C_EventType_Binary;
	cevt.index = 99;
	cevt.timestamp = 5000;
	cevt.payload.binary_val = 1;

	// Track C callback
	bool cb_fired = false;

	auto callback = [](uint8_t status, void* handle)
			    {
				    (void)status;
				    auto* fired = static_cast<bool*>(handle);
				    *fired = true;
			    };

	// Publish using C API helper
	c_odc->publish_event(pub->GetCInst(), &cevt, callback, &cb_fired);

	// Wait for processing
	for(int i = 0; i < 100; i++)
	{
		if(cb_fired) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	REQUIRE(cb_fired);
	REQUIRE(sub->received == 1);

	pub->Disable();
	sub->Disable();
	TestTearDown();
}

TEST_CASE("C_API - odc_PublishEvent no callback")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto pub = std::make_shared<odc::C_Port>("MockC", "PubNoCB", "conf.json", overrides, self);
	pub->Build();
	pub->Enable();

	C_EventInfo cevt = C_EVENT_INFO_INIT;
	cevt.event_type = C_EventType_Analog;
	cevt.index = 7;
	cevt.payload.analog_val = 3.14;

	// Null callback — should not crash
	c_odc->publish_event(pub->GetCInst(), &cevt, nullptr, nullptr);

	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	pub->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  odc_PublishConnectState
// ---------------------------------------------------------------------------

TEST_CASE("C_API - odc_PublishConnectState")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "CStatePort", "conf.json", overrides, self);
	port->Build();
	port->Enable();

	c_odc->publish_connect_state(port->GetCInst(), C_ConnectState_CONNECTED);
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	port->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  odc_GetConfigJSON
// ---------------------------------------------------------------------------

TEST_CASE("C_API - odc_GetConfigJSON")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "ConfPort", "conf.json", overrides, self);
	port->Build();

	// Provide config via ProcessElements
	Json::Value config;
	config["TestKey"] = "TestValue";
	config["Number"] = 42;
	port->ProcessElements(config);
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	// Retrieve via C helper — returns JSON string
	const char* json = c_odc->get_config_json(port->GetCInst());
	REQUIRE(json != nullptr);
	REQUIRE(std::string(json).find("TestKey") != std::string::npos);
	REQUIRE(std::string(json).find("TestValue") != std::string::npos);

	port->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  odc_Log
// ---------------------------------------------------------------------------

TEST_CASE("C_API - c_odc log and should_log")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "LogPort", "conf.json", overrides, self);
	port->Build();
	port->Enable();
	auto cinst = port->GetCInst();

	// Transform instance
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "LogTx", Json::objectValue, self);
	tx->Enable();

	// log at various levels — verify no crash (port, transform)
	c_odc->log(cinst, C_LogLevel_Trace, "trace message");
	c_odc->log(cinst, C_LogLevel_Info, "info message");
	c_odc->log(cinst, C_LogLevel_Error, "error message");
	c_odc->log(cinst, C_LogLevel_Off, nullptr); // null message — no crash
	c_odc->log(tx->GetCInst(), C_LogLevel_Error, "tx error");

	// Null inst — no crash
	c_odc->log(nullptr, C_LogLevel_Info, "no instance");

	// should_log on both kinds
	if(log_level <= spdlog::level::err)
	{
		REQUIRE(c_odc->should_log(cinst, C_LogLevel_Error));
		REQUIRE(c_odc->should_log(cinst, C_LogLevel_Critical));
		REQUIRE(c_odc->should_log(tx->GetCInst(), C_LogLevel_Error));
	}
	// trace: positive when enabled, negative when not
	if(log_level <= spdlog::level::trace)
		REQUIRE(c_odc->should_log(cinst, C_LogLevel_Trace));
	else
		REQUIRE(!c_odc->should_log(cinst, C_LogLevel_Trace));
	// nullptr inst always returns false regardless of level
	REQUIRE(!c_odc->should_log(nullptr, C_LogLevel_Trace));
	REQUIRE(!c_odc->should_log(nullptr, C_LogLevel_Info));

	// Log via vtable at each level
	c_odc->log(cinst, C_LogLevel_Trace,    "trace via vtable");
	c_odc->log(cinst, C_LogLevel_Debug,    "debug via vtable");
	c_odc->log(cinst, C_LogLevel_Info,     "info via vtable");
	c_odc->log(cinst, C_LogLevel_Warn,     "warn via vtable");
	c_odc->log(cinst, C_LogLevel_Error,    "error via vtable");
	c_odc->log(cinst, C_LogLevel_Critical, "critical via vtable");

	// Wait for log posts to drain
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	port->Disable();
	tx->Disable();
	TestTearDown();
}

// The loader names the logger after the library, which can differ from the type
// (eg. Library "GoModbusPort" implements Types "GoModbusClient" and "GoModbusServer").
// Messages from the C library must go to that logger.
TEST_CASE("C_API - log goes to the library logger when it differs from the type")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto captured = std::make_shared<std::ostringstream>();
	auto capture_sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(*captured);
	capture_sink->set_pattern("%n|%v");
	for(const auto& name : {"MockLib", "TxLib"})
	{
		auto logger = std::make_shared<spdlog::logger>(name, capture_sink);
		logger->set_level(spdlog::level::trace);
		odc::spdlog_register_logger(logger);
	}

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "LibLogPort", "conf.json", overrides, self, "MockLib");
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "LibLogTx", Json::objectValue, self, "TxLib");

	REQUIRE(c_odc->should_log(port->GetCInst(), C_LogLevel_Trace));
	REQUIRE(c_odc->should_log(tx->GetCInst(), C_LogLevel_Trace));

	c_odc->log(port->GetCInst(), C_LogLevel_Info, "port message");
	c_odc->log(tx->GetCInst(), C_LogLevel_Info, "tx message");

	const auto out = captured->str();
	CHECK(out.find("MockLib|LibLogPort: port message") != std::string::npos);
	CHECK(out.find("TxLib|LibLogTx: tx message") != std::string::npos);

	// The level of the library logger is respected
	odc::spdlog_get("MockLib")->set_level(spdlog::level::off);
	odc::BumpLogRefreshSequenceNum(); //what the datacon does when log levels change
	CHECK(!c_odc->should_log(port->GetCInst(), C_LogLevel_Trace));
	CHECK(!c_odc->should_log(port->GetCInst(), C_LogLevel_Critical));

	TestTearDown();
}

// ---------------------------------------------------------------------------
//  odc_msTimerCallback + odc_cancelTimer
// ---------------------------------------------------------------------------

TEST_CASE("C_API - odc_msTimerCallback fires")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "TimerPort", "conf.json", overrides, self);
	port->Build();
	port->Enable();

	bool fired = false;

	auto callback = [](uint8_t status, void* handle)
			    {
				    (void)status;
				    auto* data = static_cast<bool*>(handle);
				    *data = true;
			    };

	void* handle = c_odc->ms_timer_callback(port->GetCInst(), 10, callback, &fired);
	REQUIRE(handle != nullptr);

	// Wait for timer to fire
	for(int i = 0; i < 200; i++)
	{
		if(fired) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	REQUIRE(fired);

	// Handle is stale after firing — calling cancel is safe (no-op)
	c_odc->cancel_timer(handle);

	port->Disable();
	TestTearDown();
}

TEST_CASE("C_API - odc_cancelTimer prevents callback")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "CancelPort", "conf.json", overrides, self);
	port->Build();
	port->Enable();

	bool fired = false;

	auto callback = [](uint8_t status, void* handle)
			    {
				    (void)status;
				    auto* data = static_cast<bool*>(handle);
				    *data = true;
			    };

	void* handle = c_odc->ms_timer_callback(port->GetCInst(), 10000, callback, &fired);
	REQUIRE(handle != nullptr);

	// Cancel immediately
	c_odc->cancel_timer(handle);

	// Wait a bit to ensure callback does NOT fire
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	REQUIRE(!fired);

	port->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  C_Transform wrapper
// ---------------------------------------------------------------------------

TEST_CASE("C_API - C_Transform wrapper")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto params = Json::Value(Json::objectValue);
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "TestTransform", params, self);
	REQUIRE(tx != nullptr);

	tx->Enable();
	std::this_thread::sleep_for(std::chrono::milliseconds(10));
	tx->Disable();
	std::this_thread::sleep_for(std::chrono::milliseconds(10));

	TestTearDown();
}

TEST_CASE("C_API - a transform passes, drops and delays events with its pass callback")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "PassTransform", Json::objectValue, self);
	tx->Enable();

	std::mutex mtx;
	std::vector<size_t> passed;
	auto allow = std::make_shared<std::function<void (std::shared_ptr<odc::EventInfo>)>>([&](std::shared_ptr<odc::EventInfo> event)
		{
			std::scoped_lock lck(mtx);
			passed.push_back(event->GetIndex());
		});
	for(size_t index : {1, 666, 777, 2})
	{
		auto event = std::make_shared<odc::EventInfo>(odc::EventType::Binary, index, "Source");
		event->SetPayload<odc::EventType::Binary>(true);
		tx->Event(event, allow);
	}

	//the delayed one comes last, from a timer: it has been changed, and the dropped one never comes
	for(int i = 0; i < 100; ++i)
	{
		{
			std::scoped_lock lck(mtx);
			if(passed.size() == 3)
				break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	{
		std::scoped_lock lck(mtx);
		REQUIRE(passed.size() == 3);
		CHECK(passed[0] == 1);
		CHECK(passed[1] == 2);
		CHECK(passed[2] == 1777);
	}
	tx->Disable();
	TestTearDown();
}

// ---------------------------------------------------------------------------
//  API version compatibility
// ---------------------------------------------------------------------------

TEST_CASE("C_API - version compatibility")
{
	int host_major = 0, host_minor = 0;
	REQUIRE(sscanf(ODC_C_API_VERSION, "%d.%d", &host_major, &host_minor) == 2);

	// the same version
	CHECK(odc::CAPIVersionCompatible(ODC_C_API_VERSION));
	// libraries built against older minor versions still load
	if(host_minor > 0)
		CHECK(odc::CAPIVersionCompatible(std::to_string(host_major)+"."+std::to_string(host_minor-1)));
	// but not a different major
	CHECK_FALSE(odc::CAPIVersionCompatible("1.0"));
	CHECK_FALSE(odc::CAPIVersionCompatible("1.2"));
	// but not a newer minor (the host's vtable would be too short for it)
	CHECK_FALSE(odc::CAPIVersionCompatible(std::to_string(host_major)+"."+std::to_string(host_minor+1)));
	CHECK_FALSE(odc::CAPIVersionCompatible("2.99"));
	// or a different major
	CHECK_FALSE(odc::CAPIVersionCompatible(std::to_string(host_major+1)+".0"));
	CHECK_FALSE(odc::CAPIVersionCompatible("0.0"));
	// or rubbish
	CHECK_FALSE(odc::CAPIVersionCompatible(""));
	CHECK_FALSE(odc::CAPIVersionCompatible("1"));
	CHECK_FALSE(odc::CAPIVersionCompatible("1."));
	CHECK_FALSE(odc::CAPIVersionCompatible("1.x"));
	CHECK_FALSE(odc::CAPIVersionCompatible("1.0.0"));
	CHECK_FALSE(odc::CAPIVersionCompatible("v1.0"));
}

// ---------------------------------------------------------------------------
//  Translation: the port's engine, and the host functions that use it
// ---------------------------------------------------------------------------

extern "C"
{
extern void (*mock_serialised_hook)(void* inst, const C_TranslationMessage* message);
extern void (*mock_deserialised_hook)(void* inst, const C_TranslationEvents* events);
extern void (*mock_translation_error_hook)(void* inst, const char* error);
extern void (*mock_disable_hook)(void* inst);
extern void (*mock_enable_hook)(void* inst);
}

namespace
{
//What the translation exports of the mock port collect, and whether they were called on the port's strand
struct TranslationResults
{
	std::mutex Mutex;
	std::condition_variable Cv;
	struct Msg { std::string Channel, Key, Value, Variant; void* Cookie; };
	struct Evt { uint8_t Type; size_t Index; double Analog; std::string Source; };
	std::vector<Msg> Messages;
	std::vector<std::vector<Evt>> Events;
	std::vector<std::vector<std::pair<std::string,int64_t>>> Dynamic;
	std::vector<void*> EventCookies;
	std::vector<std::vector<C_StatusCallback*>> StatusCallbacks;
	std::vector<std::string> Errors;
	std::optional<size_t> MessagesWhenDisabled;
	int OffStrand = 0;
	std::shared_ptr<odc::strand_t> Strand;

	template <typename V>
	bool Wait(const V& v, size_t n)
	{
		std::unique_lock lck(Mutex);
		return Cv.wait_for(lck, std::chrono::seconds(5), [&]{ return v.size() >= n; });
	}
	size_t MessageCount()
	{
		std::scoped_lock lck(Mutex);
		return Messages.size();
	}
};

//(the hooks are plain function pointers)
TranslationResults* g_results = nullptr;

//Sets the hooks for the life of the object
struct TranslationHooks
{
	TranslationHooks(TranslationResults& r, std::shared_ptr<odc::strand_t> strand)
	{
		r.Strand = std::move(strand);
		g_results = &r;
		mock_serialised_hook = [](void*, const C_TranslationMessage* m)
					     {
						     auto& r = *g_results;
						     std::scoped_lock lck(r.Mutex);
						     if(!r.Strand->running_in_this_thread())
							     ++r.OffStrand;
						     r.Messages.push_back({m->channel, std::string(reinterpret_cast<const char*>(m->key), m->key_size),
								               std::string(reinterpret_cast<const char*>(m->value), m->value_size), m->variant, m->cookie});
						     r.Cv.notify_all();
					     };
		mock_deserialised_hook = [](void*, const C_TranslationEvents* e)
						 {
							 auto& r = *g_results;
							 std::scoped_lock lck(r.Mutex);
							 if(!r.Strand->running_in_this_thread())
								 ++r.OffStrand;
							 std::vector<TranslationResults::Evt> events;
							 for(size_t i = 0; i < e->event_count; ++i)
								 events.push_back({e->events[i].event_type, e->events[i].index, e->events[i].payload.analog_val, e->events[i].source_port});
							 r.Events.push_back(events);
							 std::vector<std::pair<std::string,int64_t>> dyn;
							 for(size_t i = 0; i < e->dynamic_count; ++i)
								 dyn.emplace_back(e->dynamic[i].name, e->dynamic[i].value.integer);
							 r.Dynamic.push_back(dyn);
							 r.EventCookies.push_back(e->cookie);
							 r.StatusCallbacks.emplace_back();
							 if(e->status_callbacks)
								 r.StatusCallbacks.back().assign(e->status_callbacks, e->status_callbacks + e->event_count);
							 r.Cv.notify_all();
						 };
		mock_translation_error_hook = [](void*, const char* err)
							{
								auto& r = *g_results;
								std::scoped_lock lck(r.Mutex);
								if(!r.Strand->running_in_this_thread())
									++r.OffStrand;
								r.Errors.push_back(err);
								r.Cv.notify_all();
							};
		mock_disable_hook = [](void*)
					  {
						  auto& r = *g_results;
						  std::scoped_lock lck(r.Mutex);
						  r.MessagesWhenDisabled = r.Messages.size();
						  r.Cv.notify_all();
					  };
	}
	~TranslationHooks()
	{
		mock_serialised_hook = nullptr;
		mock_deserialised_hook = nullptr;
		mock_translation_error_hook = nullptr;
		mock_disable_hook = nullptr;
		g_results = nullptr;
	}
};

Json::Value ParseConf(const std::string& json)
{
	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(json);
	REQUIRE(Json::parseFromStream(builder, ss, &root, &errs));
	return root;
}

C_EventInfo AnalogEvent(size_t index, double value)
{
	C_EventInfo evt = C_EVENT_INFO_INIT;
	evt.event_type = C_EventType_Analog;
	evt.index = index;
	evt.timestamp = 1000;
	evt.quality = C_QualityFlags_ONLINE;
	evt.source_port = "src";
	evt.payload.analog_val = value;
	return evt;
}

const uint8_t* Bytes(const std::string& s)
{
	return reinterpret_cast<const uint8_t*>(s.data());
}
}

TEST_CASE("C_API - translation")
{
	TestSetup();
	ThreadPool pool(2); //the translators post their work

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	auto port = std::make_shared<odc::C_Port>("MockC", "TranslationPort", "conf.json", ParseConf(R"({
		"DefaultChannel": "chan",
		"Codecs": {
			"value": {"Type": "Template", "Template": "<PAYLOAD>"},
			"key": {"Type": "Template", "Template": "pt/<EVENTTYPE>/<INDEX>"}
		},
		"DefaultPayloadCodec": "value",
		"DefaultKeyCodec": "key",
		"PointTranslationMap": {
			"Analog": [ {"Range": {"Start": 1, "Stop": 3}}, {"Index": 9, "Channel": "other"} ]
		}
	})"), self);
	REQUIRE(c_odc != nullptr);
	TranslationResults results;
	TranslationHooks hooks(results, port->GetStrand());
	port->Build();
	auto inst = port->GetCInst();

	CHECK(c_odc->translation_channel_count(inst) == 2);
	CHECK(std::string(c_odc->translation_channel(inst, 0)) == "chan");
	CHECK(std::string(c_odc->translation_channel(inst, 1)) == "other");
	CHECK(c_odc->translation_channel(inst, 2) == nullptr);

	auto evt = AnalogEvent(2, 12.5);
	CHECK(c_odc->translation_is_mapped(inst, &evt, "") != 0);
	evt.index = 5;
	CHECK(c_odc->translation_is_mapped(inst, &evt, "") == 0);
	evt.index = 2;

	int cookie = 0;
	REQUIRE(c_odc->translation_serialise(inst, &evt, "sender", nullptr, 0, nullptr, &cookie) == 0);
	REQUIRE(results.Wait(results.Messages, 1));
	auto msg = results.Messages[0];
	CHECK(msg.Channel == "chan");
	CHECK(msg.Key == "pt/Analog/2");
	CHECK(msg.Value == "12.5");
	CHECK(msg.Variant.empty());
	CHECK(msg.Cookie == &cookie);

	// and back again
	REQUIRE(c_odc->translation_deserialise(inst, msg.Channel.c_str(), Bytes(msg.Key), msg.Key.size(), Bytes(msg.Value), msg.Value.size(), nullptr, &cookie) == C_TranslationResult_Ok);
	REQUIRE(results.Wait(results.Events, 1));
	CHECK(results.EventCookies[0] == &cookie);
	REQUIRE(results.Events[0].size() == 1);
	CHECK(results.Events[0][0].Type == C_EventType_Analog);
	CHECK(results.Events[0][0].Index == 2);
	CHECK(results.Events[0][0].Analog == 12.5);

	// a key that isn't known
	std::string unknown = "pt/Analog/77";
	CHECK(c_odc->translation_deserialise(inst, "chan", Bytes(unknown), unknown.size(), Bytes(msg.Value), msg.Value.size(), nullptr, nullptr) == C_TranslationResult_NoMatch);
	// a known key, but a payload that can't be parsed: an error, to the port
	std::string garbage = "not a number";
	CHECK(c_odc->translation_deserialise(inst, msg.Channel.c_str(), Bytes(msg.Key), msg.Key.size(), Bytes(garbage), garbage.size(), nullptr, nullptr) == C_TranslationResult_Ok);
	REQUIRE(results.Wait(results.Errors, 1));
	CHECK(results.Events.size() == 1);

	c_odc->translation_flush(inst);

	// disable: the messages of what was fed are out before the library is told
	port->Enable();
	for(int i = 0; i < 3; ++i)
	{
		evt.index = 1;
		REQUIRE(c_odc->translation_serialise(inst, &evt, "sender", nullptr, 0, nullptr, nullptr) == 0);
	}
	port->Disable();
	{
		std::unique_lock lck(results.Mutex);
		REQUIRE(results.Cv.wait_for(lck, std::chrono::seconds(5), [&]{ return results.MessagesWhenDisabled.has_value(); }));
		CHECK(*results.MessagesWhenDisabled == 4);
	}
	{
		std::scoped_lock lck(results.Mutex);
		CHECK(results.OffStrand == 0);
	}
	TestTearDown();
}

TEST_CASE("C_API - a port without translation config has no engine, and a bad config can't be built")
{
	TestSetup();
	ThreadPool pool(2);
	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	{
		auto port = std::make_shared<odc::C_Port>("MockC", "NoTranslationPort", "conf.json", Json::Value(Json::objectValue), self);
		port->Build();
		CHECK(port->Translation() == nullptr);
		auto evt = AnalogEvent(1, 1.0);
		CHECK(c_odc->translation_serialise(port->GetCInst(), &evt, "", nullptr, 0, nullptr, nullptr) != 0);
		CHECK(std::string(c_odc->translation_last_error()).find("no translation") != std::string::npos);
		CHECK(c_odc->translation_channel_count(port->GetCInst()) == 0);
		CHECK(c_odc->translation_is_mapped(port->GetCInst(), &evt, "") == 0);
		CHECK(c_odc->translation_is_mapped(nullptr, &evt, "") == 0);
	}
	{
		//a key that isn't static
		auto port = std::make_shared<odc::C_Port>("MockC", "BadTranslationPort", "conf.json", ParseConf(R"({"DefaultPayloadCodec": {"Type": "Template", "Template": "<PAYLOAD>"}, "DefaultKeyCodec": {"Type": "Template", "Template": "<TIMESTAMP>"}})"), self);
		CHECK_THROWS(port->Build());
	}
	TestTearDown();
}

TEST_CASE("C_API - translation of batches, dynamic values and variants")
{
	TestSetup();
	ThreadPool pool(2); //the translators post their work
	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	//items that say their type, and DYNAMIC (with no point map, a message is read by what's in it)
	auto port = std::make_shared<odc::C_Port>("MockC", "TranslationPort2", "conf.json", ParseConf(R"({
		"KeyClashDetection": "DYNAMIC",
		"Codecs": {
			"batch": {"Type": "JSON", "Envelope": {"seq": "<DYN:seq>", "points": "<ITEMS>"}, "Item": {"t": "<EVENTTYPE>", "i": "<INDEX>", "v": "<PAYLOAD>"},
				"Variants": {"short": {"Item": {"i": "<INDEX>"}}}}
		},
		"DefaultPayloadCodec": "batch"
	})"), self);
	TranslationResults results;
	TranslationHooks hooks(results, port->GetStrand());
	port->Build();
	auto inst = port->GetCInst();

	auto evt = AnalogEvent(4, 1.5);
	C_DynamicValue dyn{};
	dyn.name = "seq";
	dyn.type = C_DynamicValueType_Int;
	dyn.value.integer = 42;
	REQUIRE(c_odc->translation_serialise(inst, &evt, "", &dyn, 1, nullptr, nullptr) == 0);
	REQUIRE(c_odc->translation_serialise(inst, &evt, "", &dyn, 1, "short", nullptr) == 0);
	REQUIRE(results.Wait(results.Messages, 2));
	//(the two are made at the same time: either order)
	std::sort(results.Messages.begin(), results.Messages.end(), [](const auto& a, const auto& b) { return a.Variant < b.Variant; });
	CHECK(results.Messages[0].Value == R"({"points":[{"i":4,"t":"Analog","v":1.5}],"seq":42})");
	CHECK(results.Messages[1].Value == R"({"points":[{"i":4}],"seq":42})");
	CHECK(results.Messages[1].Variant == "short");

	//the envelope's dynamic values come back with the events
	const std::string typed_message = R"({"points":[{"t":"Analog","i":4,"v":1.5}],"seq":7})";
	REQUIRE(c_odc->translation_deserialise(inst, "", nullptr, 0, Bytes(typed_message), typed_message.size(), nullptr, nullptr) == C_TranslationResult_Ok);
	REQUIRE(results.Wait(results.Events, 1));
	REQUIRE(results.Events[0].size() == 1);
	CHECK(results.Events[0][0].Index == 4);
	CHECK(results.Events[0][0].Analog == 1.5);
	REQUIRE(results.Dynamic[0].size() == 1);
	CHECK(results.Dynamic[0][0].first == "seq");
	CHECK(results.Dynamic[0][0].second == 7);

	//errors: a bad dynamic value
	C_DynamicValue bad = dyn;
	bad.type = 99;
	CHECK(c_odc->translation_serialise(inst, &evt, "", &bad, 1, nullptr, nullptr) != 0);
	CHECK(c_odc->translation_serialise(inst, &evt, "", nullptr, 1, nullptr, nullptr) != 0);
	TestTearDown();
}

#ifdef ODC_LUA_CODECS
TEST_CASE("C_API - the status of a published event goes back to the codec that waits for it")
{
	TestSetup();
	ThreadPool pool(2); //the translators post their work
	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	LoadTranslationPlugin("LuaCodecs");
	auto port = std::make_shared<odc::C_Port>("MockC", "TranslationPort4", "conf.json", ParseConf(R"({
		"DefaultChannel": "chan", "KeyClashDetection": "DYNAMIC", "DefaultPayloadCodec": "lua",
		"Codecs": { "lua": {"Type": "Lua", "Code": "function deserialise(payload, key) odc.emit_events{items = {{event = {EventType = odc.EventType.Analog, Index = 1, Payload = 1.5}, on_status = function(status) odc.emit_message{payload = 'status ' .. status} end}}} end function serialise(context) end"} }
	})"), self);
	TranslationResults results;
	TranslationHooks hooks(results, port->GetStrand());
	port->Build();
	auto inst = port->GetCInst();

	REQUIRE(c_odc->translation_deserialise(inst, "chan", nullptr, 0, reinterpret_cast<const uint8_t*>("x"), 1, nullptr, nullptr) == C_TranslationResult_Ok);
	REQUIRE(results.Wait(results.StatusCallbacks, 1));
	C_StatusCallback* cb;
	{
		std::scoped_lock lck(results.Mutex);
		REQUIRE(results.StatusCallbacks[0].size() == 1);
		cb = results.StatusCallbacks[0][0];
	}
	REQUIRE(cb != nullptr);
	c_odc->invoke_status_callback(&cb, C_CommandStatus_TIMEOUT);
	CHECK(cb == nullptr);
	REQUIRE(results.Wait(results.Messages, 1));
	CHECK(results.Messages[0].Value == "status 1");
	TestTearDown();
}
#endif

TEST_CASE("C_API - nothing is called in a port once it's destroyed")
{
	TestSetup();
	ThreadPool pool(2); //the translators post their work
	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	TranslationResults results;
	{
		auto port = std::make_shared<odc::C_Port>("MockC", "TranslationPort3", "conf.json", ParseConf(R"({"DefaultChannel": "chan", "DefaultPayloadCodec": {"Type": "Template", "Template": "<PAYLOAD>"}})"), self);
		TranslationHooks hooks(results, port->GetStrand());
		port->Build();
		auto evt = AnalogEvent(1, 1.0);
		//plenty in flight when it's destroyed
		for(int i = 0; i < 500; ++i)
			REQUIRE(c_odc->translation_serialise(port->GetCInst(), &evt, "", nullptr, 0, nullptr, nullptr) == 0);
	}
	const auto at_destroy = results.MessageCount();
	//nothing more comes after
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	CHECK(results.MessageCount() == at_destroy);
	TestTearDown();
}

TEST_CASE("C_API - an enable waits for the disable that's draining")
{
	TestSetup();
	ThreadPool pool(2);
	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	auto port = std::make_shared<odc::C_Port>("MockC", "EnableDisablePort", "conf.json", ParseConf(R"({
		"DefaultChannel": "chan", "DefaultPayloadCodec": {"Type": "Template", "Template": "<PAYLOAD>"}
	})"), self);
	auto WaitFor = [](const std::function<bool ()>& cond)
			   {
				   for(int i = 0; i < 1000 && !cond(); ++i)
					   std::this_thread::sleep_for(std::chrono::milliseconds(5));
				   return cond();
			   };
	static std::mutex mtx;
	static std::vector<std::string> calls;
	static std::atomic<size_t> messages_at_disable{0};
	static std::atomic<size_t> messages{0};
	calls.clear();
	messages = 0;
	port->Build();
	mock_serialised_hook = [](void*, const C_TranslationMessage*) { ++messages; };
	mock_enable_hook = [](void*) { std::scoped_lock lck(mtx); calls.push_back("enable"); };
	mock_disable_hook = [](void*) { std::scoped_lock lck(mtx); messages_at_disable = messages.load(); calls.push_back("disable"); };

	port->Enable();
	auto evt = AnalogEvent(1, 1.0);
	for(int i = 0; i < 20; ++i)
		REQUIRE(c_odc->translation_serialise(port->GetCInst(), &evt, "", nullptr, 0, nullptr, nullptr) == 0);
	//straight after each other: the enable is after the disable, which is after the messages
	port->Disable();
	port->Enable();
	REQUIRE(WaitFor([&] { std::scoped_lock lck(mtx); return calls.size() == 3; }));
	{
		std::scoped_lock lck(mtx);
		CHECK(calls == std::vector<std::string>{"enable", "disable", "enable"});
	}
	CHECK(messages_at_disable == 20);

	//a disable that follows the enable cancels it
	port->Disable();
	port->Enable();
	port->Disable();
	REQUIRE(WaitFor([&] { std::scoped_lock lck(mtx); return calls.size() >= 4; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	{
		std::scoped_lock lck(mtx);
		CHECK(calls == std::vector<std::string>{"enable", "disable", "enable", "disable"});
	}
	mock_serialised_hook = nullptr;
	mock_enable_hook = nullptr;
	mock_disable_hook = nullptr;
	TestTearDown();
}
