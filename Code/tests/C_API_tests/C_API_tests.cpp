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

#include <catch.hpp>

#include <opendatacon/Platform.h>
#include <opendatacon/odc_c_api.h>
#include <opendatacon/IOHandler.h>
#include <opendatacon/LogHelpers.h>
#include <opendatacon/util.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <random>

#include "CAPI/C_Port.h"
#include "CAPI/C_Transform.h"
#include "CAPI/C_UI.h"
#include "CAPI/C_Version.h"
#include <opendatacon/Translation.h>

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

// --- C_ControlRelayOutputBlock layout matches ControlRelayOutputBlock ---
static_assert(sizeof(C_ControlRelayOutputBlock) == sizeof(odc::ControlRelayOutputBlock), "");
static_assert(alignof(C_ControlRelayOutputBlock) == alignof(odc::ControlRelayOutputBlock), "");
static_assert(offsetof(C_ControlRelayOutputBlock, function_code) == offsetof(odc::ControlRelayOutputBlock, functionCode), "");
static_assert(offsetof(C_ControlRelayOutputBlock, count) == offsetof(odc::ControlRelayOutputBlock, count), "");
static_assert(offsetof(C_ControlRelayOutputBlock, on_time_ms) == offsetof(odc::ControlRelayOutputBlock, onTimeMS), "");
static_assert(offsetof(C_ControlRelayOutputBlock, off_time_ms) == offsetof(odc::ControlRelayOutputBlock, offTimeMS), "");
static_assert(offsetof(C_ControlRelayOutputBlock, status) == offsetof(odc::ControlRelayOutputBlock, status), "");

// --- C_Payload alignment is sufficient for largest scalar ---
static_assert(alignof(C_Payload) >= alignof(double), "");

// --- Log level #defines match spdlog level enum values ---
static_assert(SPDLOG_LEVEL_TRACE    == C_LOG_LEVEL_TRACE, "");
static_assert(SPDLOG_LEVEL_DEBUG    == C_LOG_LEVEL_DEBUG, "");
static_assert(SPDLOG_LEVEL_INFO     == C_LOG_LEVEL_INFO, "");
static_assert(SPDLOG_LEVEL_WARN     == C_LOG_LEVEL_WARN, "");
static_assert(SPDLOG_LEVEL_ERROR    == C_LOG_LEVEL_ERROR, "");
static_assert(SPDLOG_LEVEL_CRITICAL == C_LOG_LEVEL_CRITICAL, "");
static_assert(SPDLOG_LEVEL_OFF      == C_LOG_LEVEL_OFF, "");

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
	REQUIRE(std::string(ver) == "1.0");

	// Create port
	void* inst = odc_port_create("TestType", "TestPort");
	REQUIRE(inst != nullptr);

	// Build
	odc_port_build(inst);

	// Enable / Disable
	odc_port_enable(inst);
	odc_port_disable(inst);

	// Send event (null callback = no invoke needed)
	C_EventInfo evt;
	memset(&evt, 0, sizeof(evt));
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
	void* inst = odc_transform_create("TestTransform", "{}");
	REQUIRE(inst != nullptr);
	odc_transform_enable(inst);
	odc_transform_disable(inst);
	odc_transform_destroy(inst);
}

TEST_CASE("C_API - mock_c_ui direct calls")
{
	void* inst = odc_plugin_create("TestUI", "conf.json", "{}");
	REQUIRE(inst != nullptr);
	odc_plugin_build(inst);
	odc_plugin_enable(inst);
	odc_plugin_disable(inst);
	odc_plugin_destroy(inst);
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
	port->Enable();
	port->Disable();

	REQUIRE(port->GetCInst() != nullptr);
	REQUIRE(port->GetType() == "MockC");

	TestTearDown();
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
	C_EventInfo cevt;
	memset(&cevt, 0, sizeof(cevt));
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

	C_EventInfo cevt;
	memset(&cevt, 0, sizeof(cevt));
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

	// Transform and UI instances
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "LogTx", Json::objectValue, self);
	tx->Enable();
	auto ux = std::make_shared<odc::C_UI>("TestUIType", "LogUI", "conf.json", overrides, self);
	ux->Build();
	ux->Enable();

	// log at various levels — verify no crash (port, transform, UI)
	c_odc->log(cinst, C_LOG_LEVEL_TRACE, "trace message");
	c_odc->log(cinst, C_LOG_LEVEL_INFO, "info message");
	c_odc->log(cinst, C_LOG_LEVEL_ERROR, "error message");
	c_odc->log(cinst, C_LOG_LEVEL_OFF, nullptr); // null message — no crash
	c_odc->log(tx->GetCInst(), C_LOG_LEVEL_ERROR, "tx error");
	c_odc->log(ux->GetCInst(), C_LOG_LEVEL_ERROR, "ui error");

	// Null inst — no crash
	c_odc->log(nullptr, C_LOG_LEVEL_INFO, "no instance");

	// should_log on all three types
	if(log_level <= spdlog::level::err)
	{
		REQUIRE(c_odc->should_log(cinst, C_LOG_LEVEL_ERROR));
		REQUIRE(c_odc->should_log(cinst, C_LOG_LEVEL_CRITICAL));
		REQUIRE(c_odc->should_log(tx->GetCInst(), C_LOG_LEVEL_ERROR));
		REQUIRE(c_odc->should_log(ux->GetCInst(), C_LOG_LEVEL_ERROR));
	}
	// trace: positive when enabled, negative when not
	if(log_level <= spdlog::level::trace)
		REQUIRE(c_odc->should_log(cinst, C_LOG_LEVEL_TRACE));
	else
		REQUIRE(!c_odc->should_log(cinst, C_LOG_LEVEL_TRACE));
	// nullptr inst always returns false regardless of level
	REQUIRE(!c_odc->should_log(nullptr, C_LOG_LEVEL_TRACE));
	REQUIRE(!c_odc->should_log(nullptr, C_LOG_LEVEL_INFO));

	// Log via vtable at each level
	c_odc->log(cinst, C_LOG_LEVEL_TRACE,    "trace via vtable");
	c_odc->log(cinst, C_LOG_LEVEL_DEBUG,    "debug via vtable");
	c_odc->log(cinst, C_LOG_LEVEL_INFO,     "info via vtable");
	c_odc->log(cinst, C_LOG_LEVEL_WARN,     "warn via vtable");
	c_odc->log(cinst, C_LOG_LEVEL_ERROR,    "error via vtable");
	c_odc->log(cinst, C_LOG_LEVEL_CRITICAL, "critical via vtable");

	// Wait for log posts to drain
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	port->Disable();
	tx->Disable();
	ux->Disable();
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
	for(const auto& name : {"MockLib", "TxLib", "UILib"})
	{
		auto logger = std::make_shared<spdlog::logger>(name, capture_sink);
		logger->set_level(spdlog::level::trace);
		odc::spdlog_register_logger(logger);
	}

	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "LibLogPort", "conf.json", overrides, self, "MockLib");
	auto tx = std::make_shared<odc::C_Transform>("TestTxType", "LibLogTx", Json::objectValue, self, "TxLib");
	auto ux = std::make_shared<odc::C_UI>("TestUIType", "LibLogUI", "conf.json", overrides, self, "UILib");

	REQUIRE(c_odc->should_log(port->GetCInst(), C_LOG_LEVEL_TRACE));
	REQUIRE(c_odc->should_log(tx->GetCInst(), C_LOG_LEVEL_TRACE));
	REQUIRE(c_odc->should_log(ux->GetCInst(), C_LOG_LEVEL_TRACE));

	c_odc->log(port->GetCInst(), C_LOG_LEVEL_INFO, "port message");
	c_odc->log(tx->GetCInst(), C_LOG_LEVEL_INFO, "tx message");
	c_odc->log(ux->GetCInst(), C_LOG_LEVEL_INFO, "ui message");

	const auto out = captured->str();
	CHECK(out.find("MockLib|LibLogPort: port message") != std::string::npos);
	CHECK(out.find("TxLib|LibLogTx: tx message") != std::string::npos);
	CHECK(out.find("UILib|ui message") != std::string::npos);

	// The level of the library logger is respected
	odc::spdlog_get("MockLib")->set_level(spdlog::level::off);
	odc::BumpLogRefreshSequenceNum(); //what the datacon does when log levels change
	CHECK(!c_odc->should_log(port->GetCInst(), C_LOG_LEVEL_TRACE));
	CHECK(!c_odc->should_log(port->GetCInst(), C_LOG_LEVEL_CRITICAL));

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

// ---------------------------------------------------------------------------
//  C_UI wrapper
// ---------------------------------------------------------------------------

TEST_CASE("C_API - C_UI wrapper")
{
	TestSetup();
	ThreadPool pool;

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);

	auto overrides = Json::Value(Json::objectValue);
	auto ui = std::make_shared<odc::C_UI>("TestUIType", "TestUI", "conf.json", overrides, self);
	REQUIRE(ui != nullptr);

	ui->Build();
	ui->Enable();
	std::this_thread::sleep_for(std::chrono::milliseconds(10));
	ui->Disable();
	std::this_thread::sleep_for(std::chrono::milliseconds(10));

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
	CHECK(odc::CAPIVersionCompatible("1.0"));
	CHECK(odc::CAPIVersionCompatible(std::to_string(host_major)+"."+std::to_string(host_minor-1)));
	// but not a newer minor (the host's vtable would be too short for it)
	CHECK_FALSE(odc::CAPIVersionCompatible(std::to_string(host_major)+"."+std::to_string(host_minor+1)));
	CHECK_FALSE(odc::CAPIVersionCompatible("1.99"));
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
//  Translation through the host API vtable
// ---------------------------------------------------------------------------

TEST_CASE("C_API - translation")
{
	TestSetup();

	auto self = GetCurrentModule();
	REQUIRE(self != nullptr);
	auto overrides = Json::Value(Json::objectValue);
	auto port = std::make_shared<odc::C_Port>("MockC", "TranslationPort", "conf.json", overrides, self);
	REQUIRE(c_odc != nullptr);
	REQUIRE(c_odc->translation_create != nullptr);

	const char* conf = R"({
		"DefaultChannel": "chan",
		"DefaultTemplate": "<PAYLOAD>",
		"KeyTranslationMethod": "Template",
		"DefaultKeyTemplate": "pt/<EVENTTYPE>/<INDEX>",
		"PointTranslationMap": {
			"Analog": [ {"Range": {"Start": 1, "Stop": 3}}, {"Index": 9, "Channel": "other"} ]
		}
	})";
	auto engine = c_odc->translation_create(conf, C_TRANSLATION_BOTH);
	INFO(c_odc->translation_last_error());
	REQUIRE(engine != nullptr);

	CHECK(c_odc->translation_channel_count(engine) == 2);
	CHECK(std::string(c_odc->translation_channel(engine, 0)) == "chan");
	CHECK(std::string(c_odc->translation_channel(engine, 1)) == "other");
	CHECK(c_odc->translation_channel(engine, 2) == nullptr);

	C_EventInfo evt;
	memset(&evt, 0, sizeof(evt));
	evt.event_type = C_EventType_Analog;
	evt.index = 2;
	evt.timestamp = 1000;
	evt.quality = C_QualityFlags_ONLINE;
	evt.source_port = "src";
	evt.payload.analog_val = 12.5;

	CHECK(c_odc->translation_is_mapped(engine, &evt, "") != 0);
	evt.index = 5;
	CHECK(c_odc->translation_is_mapped(engine, &evt, "") == 0);
	evt.index = 2;

	C_TranslationMessage msg;
	REQUIRE(c_odc->translation_serialise(engine, &evt, "sender", &msg) == 0);
	CHECK(std::string(msg.channel) == "chan");
	CHECK(std::string(reinterpret_cast<char*>(msg.key), msg.key_size) == "pt/Analog/2");
	CHECK(std::string(reinterpret_cast<char*>(msg.value), msg.value_size) == "12.500000");

	// and back again
	C_EventInfo out;
	void* owner = nullptr;
	REQUIRE(c_odc->translation_deserialise(engine, msg.channel, msg.key, msg.key_size, msg.value, msg.value_size, &out, &owner) == C_TRANSLATION_OK);
	CHECK(out.event_type == C_EventType_Analog);
	CHECK(out.index == 2);
	CHECK(out.payload.analog_val == 12.5);
	c_odc->translation_release_event(owner);

	// a key that isn't known
	std::string unknown = "pt/Analog/77";
	CHECK(c_odc->translation_deserialise(engine, "chan", reinterpret_cast<const uint8_t*>(unknown.data()), unknown.size(), msg.value, msg.value_size, &out, &owner) == C_TRANSLATION_NO_MATCH);
	// a known key, but a payload that can't be parsed
	std::string garbage = "not a number";
	CHECK(c_odc->translation_deserialise(engine, msg.channel, msg.key, msg.key_size, reinterpret_cast<const uint8_t*>(garbage.data()), garbage.size(), &out, &owner) == C_TRANSLATION_FAILED);

	c_odc->translation_free_message(&msg);
	CHECK(msg.channel == nullptr);
	c_odc->translation_destroy(engine);

	// config errors
	CHECK(c_odc->translation_create("not json", C_TRANSLATION_BOTH) == nullptr);
	CHECK(std::string(c_odc->translation_last_error()).size() > 0);
	CHECK(c_odc->translation_create(nullptr, C_TRANSLATION_BOTH) == nullptr);
	CHECK(c_odc->translation_create("{}", 0) == nullptr);
	// non-static key
	CHECK(c_odc->translation_create(R"({"KeyTranslationMethod": "Template", "DefaultKeyTemplate": "<TIMESTAMP>"})", C_TRANSLATION_FORWARD) == nullptr);

	// Lua is available if the LuaWrappers library can be loaded
	auto lua_engine = c_odc->translation_create(R"({"TranslationMethod": "Lua", "DefaultLua": "function serialise(event) return 'lua' end"})", C_TRANSLATION_FORWARD);
	if(odc::TranslationFactory::IsAvailable(odc::EventTranslationMethod::Lua))
	{
		INFO(c_odc->translation_last_error());
		REQUIRE(lua_engine != nullptr);
		C_EventInfo lua_evt;
		memset(&lua_evt, 0, sizeof(lua_evt));
		lua_evt.event_type = C_EventType_Analog;
		C_TranslationMessage lua_msg;
		REQUIRE(c_odc->translation_serialise(lua_engine, &lua_evt, "", &lua_msg) == 0);
		CHECK(std::string(reinterpret_cast<char*>(lua_msg.value), lua_msg.value_size) == "lua");
		c_odc->translation_free_message(&lua_msg);
	}
	else
	{
		CHECK(lua_engine == nullptr);
		CHECK(std::string(c_odc->translation_last_error()).find("LuaWrappers") != std::string::npos);
	}
	c_odc->translation_destroy(lua_engine);

	TestTearDown();
}

// ---------------------------------------------------------------------------
//  Network through the host API vtable
// ---------------------------------------------------------------------------

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <thread>

namespace
{
struct NetTestState
{
	std::mutex m;
	std::string received;
	std::atomic<int> opened{0};
	std::atomic<int> closed{0};
	C_Socket* sock = nullptr; //for echoing
};

template<typename F>
bool WaitFor(F&& f)
{
	for(int i = 0; i < 500 && !f(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	return f();
}
}

TEST_CASE("C_API - network sockets")
{
	TestSetup();
	ThreadPool pool;
	//creating a port gives the library the host API
	auto self = GetCurrentModule();
	auto port_ = std::make_shared<odc::C_Port>("MockC", "NetPort", "conf.json", Json::Value(Json::objectValue), self);
	REQUIRE(c_odc != nullptr);
	REQUIRE(c_odc->socket_create != nullptr);

	CHECK(c_odc->socket_create("not json", nullptr, nullptr) == nullptr);
	CHECK(std::string(c_odc->net_last_error()) != "");
	CHECK(c_odc->socket_create(R"({"host":"127.0.0.1","port":0})", nullptr, nullptr) == nullptr);
	CHECK(c_odc->socket_create(R"({"host":"127.0.0.1","port":7,"bogus_member":1,"retry_ms":-1})", nullptr, nullptr) == nullptr);

	const int port = 20000+(std::random_device()()%20000);
	const auto port_str = std::to_string(port);

	NetTestState server_state, client_state;
	C_SocketCallbacks server_cb{};
	server_cb.on_open = [](void* u, uint64_t) { ++static_cast<NetTestState*>(u)->opened; };
	server_cb.on_data = [](void* u, const uint8_t* d, size_t n)
				  {
					  auto st = static_cast<NetTestState*>(u);
					  c_odc->socket_write(st->sock, d, n); //echo
				  };
	server_cb.on_close = [](void* u, const char*) { ++static_cast<NetTestState*>(u)->closed; };
	C_SocketCallbacks client_cb{};
	client_cb.on_open = [](void* u, uint64_t)
				  {
					  auto st = static_cast<NetTestState*>(u);
					  ++st->opened;
					  const char* hello = "he\0llo";
					  c_odc->socket_write(st->sock, reinterpret_cast<const uint8_t*>(hello), 6);
				  };
	client_cb.on_data = [](void* u, const uint8_t* d, size_t n)
				  {
					  auto st = static_cast<NetTestState*>(u);
					  std::lock_guard<std::mutex> l(st->m);
					  st->received.append(reinterpret_cast<const char*>(d), n);
				  };
	client_cb.on_close = [](void* u, const char*) { ++static_cast<NetTestState*>(u)->closed; };

	server_state.sock = c_odc->socket_create(("{\"host\":\"127.0.0.1\",\"port\":"+port_str+",\"server\":true,\"auto_reopen\":true}").c_str(), &server_cb, &server_state);
	INFO(c_odc->net_last_error());
	REQUIRE(server_state.sock != nullptr);
	REQUIRE(c_odc->socket_open(server_state.sock) == 0);

	client_state.sock = c_odc->socket_create(("{\"host\":\"127.0.0.1\",\"port\":"+port_str+",\"auto_reopen\":true,\"retry_ms\":50}").c_str(), &client_cb, &client_state);
	REQUIRE(client_state.sock != nullptr);
	CHECK(c_odc->socket_write(client_state.sock, reinterpret_cast<const uint8_t*>("x"), 1) != 0); //not connected
	REQUIRE(c_odc->socket_open(client_state.sock) == 0);

	REQUIRE(WaitFor([&]{ std::lock_guard<std::mutex> l(client_state.m); return client_state.received.size() >= 6; }));
	{
		std::lock_guard<std::mutex> l(client_state.m);
		CHECK(client_state.received == std::string("he\0llo", 6)); //binary safe
	}
	CHECK(client_state.opened == 1);
	CHECK(server_state.opened == 1);

	c_odc->socket_close(client_state.sock);
	CHECK(WaitFor([&]{ return client_state.closed == 1 && server_state.closed == 1; }));

	c_odc->socket_destroy(client_state.sock);
	c_odc->socket_destroy(server_state.sock);

	TestTearDown();
}

TEST_CASE("C_API - network HTTP server and client")
{
	TestSetup();
	ThreadPool pool;
	//creating a port gives the library the host API
	auto self = GetCurrentModule();
	auto port_ = std::make_shared<odc::C_Port>("MockC", "NetPort", "conf.json", Json::Value(Json::objectValue), self);
	REQUIRE(c_odc != nullptr);
	REQUIRE(c_odc->http_server_create != nullptr);

	auto server = c_odc->http_server_create(R"({"address":"127.0.0.1","port":0})");
	INFO(c_odc->net_last_error());
	REQUIRE(server != nullptr);
	CHECK(c_odc->http_server_route(server, "GET", "(unclosed", [](void*, const C_HttpRequest*, C_HttpExchange*){}, nullptr) != 0);

	auto handler = [](void*, const C_HttpRequest* req, C_HttpExchange* ex)
			   {
				   std::string reply = std::string(req->method)+" "+req->path+"?"+req->query_string+" "+std::string(reinterpret_cast<const char*>(req->body), req->body_size);
				   C_HttpHeader h{"X-Test", "yes"};
				   CHECK(c_odc->http_server_respond(ex, 999, &h, 1, nullptr, 0) != 0); //not a status code: still to be answered
				   CHECK(c_odc->http_server_respond(ex, 201, &h, 1, reinterpret_cast<const uint8_t*>(reply.data()), reply.size()) == 0);
			   };
	REQUIRE(c_odc->http_server_route(server, "*", "/echo.*", handler, nullptr) == 0);
	uint16_t port = 0;
	REQUIRE(c_odc->http_server_start(server, &port) == 0);
	REQUIRE(port != 0);

	struct Result { std::promise<void> done; std::string error; int status = 0; std::string body; std::string header; };
	auto request = [&](const std::string& opts, const std::string& body)
			   {
				   Result r;
				   auto f = r.done.get_future();
				   REQUIRE(c_odc->http_request(opts.c_str(), reinterpret_cast<const uint8_t*>(body.data()), body.size(),
					   [](void* u, const C_HttpResponse* resp)
					   {
						   auto r = static_cast<Result*>(u);
						   if(resp->error)
							   r->error = resp->error;
						   r->status = resp->status;
						   r->body.assign(reinterpret_cast<const char*>(resp->body), resp->body_size);
						   for(size_t i = 0; i < resp->header_count; ++i)
							   if(std::string(resp->headers[i].name) == "X-Test")
								   r->header = resp->headers[i].value;
						   r->done.set_value();
					   }, &r) == 0);
				   REQUIRE(f.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
				   return r;
			   };

	const auto base = "http://127.0.0.1:"+std::to_string(port);
	auto r = request("{\"url\":\""+base+"/echo/a?b=c\",\"method\":\"POST\"}", "payload");
	CHECK(r.error.empty());
	CHECK(r.status == 201);
	CHECK(r.header == "yes");
	CHECK(r.body == "POST /echo/a?b=c payload");

	r = request("{\"url\":\""+base+"/nothing\"}", "");
	CHECK(r.error.empty());
	CHECK(r.status == 404);

	// bad requests are refused up front, without a callback
	auto never = [](void*, const C_HttpResponse*) { FAIL("callback called"); };
	CHECK(c_odc->http_request(R"({"url":"ftp://x/"})", nullptr, 0, never, nullptr) != 0);
	CHECK(c_odc->http_request(R"({"url":"http://x/","method":"GET\r\nX: y"})", nullptr, 0, never, nullptr) != 0);
	CHECK(c_odc->http_request(R"({"url":"http://x/","headers":{"A":"b\r\nC: d"}})", nullptr, 0, never, nullptr) != 0);

	c_odc->http_server_stop(server);
	c_odc->http_server_destroy(server);

	// nothing is listening now
	r = request("{\"url\":\""+base+"/echo\",\"timeout_ms\":5000}", "");
	CHECK_FALSE(r.error.empty());

	TestTearDown();
}
