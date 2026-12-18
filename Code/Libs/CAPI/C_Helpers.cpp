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
 * C_Helpers.cpp
 *
 *  Created on: 23/05/2026
 *      Author: Neil Stephens
 */

#include "CAPI/C_Port.h"
#include "CAPI/C_Transform.h"
#include "CAPI/C_UI.h"
#include "CAPI/C_Translation.h"
#include "C_Internal.h"
#include "CAPI/C_Version.h"
#include <algorithm>
#include <functional>
#include <opendatacon/TranslationEngine.h>
#include <shared_mutex>
#include <opendatacon/util.h>
#include <opendatacon/IOTypes.h>
#include <whereami++.h>
#include <filesystem>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <json/json.h>

namespace odc
{
std::unordered_map<void*, C_Port*> C_Port_instances;
}

void SerializePayload(const odc::EventInfo& src, union C_Payload* dst)
{
	using namespace odc;
	switch(src.GetEventType())
	{
		case EventType::Binary:
			dst->binary_val = src.GetPayload<EventType::Binary>() ? 1 : 0;
			break;
		case EventType::BinaryOutputStatus:
			dst->binary_val = src.GetPayload<EventType::BinaryOutputStatus>() ? 1 : 0;
			break;
		case EventType::DoubleBitBinary:
		{
			auto dbb = src.GetPayload<EventType::DoubleBitBinary>();
			dst->dbb_val.a = dbb.first ? 1 : 0;
			dst->dbb_val.b = dbb.second ? 1 : 0;
			break;
		}
		case EventType::Analog:
			dst->analog_val = src.GetPayload<EventType::Analog>();
			break;
		case EventType::AnalogOutputStatus:
			dst->analog_val = src.GetPayload<EventType::AnalogOutputStatus>();
			break;
		case EventType::Counter:
			dst->counter_val = src.GetPayload<EventType::Counter>();
			break;
		case EventType::FrozenCounter:
			dst->counter_val = src.GetPayload<EventType::FrozenCounter>();
			break;
		case EventType::BinaryCommandEvent:
			dst->cmd_status = static_cast<uint8_t>(src.GetPayload<EventType::BinaryCommandEvent>());
			break;
		case EventType::AnalogCommandEvent:
			dst->cmd_status = static_cast<uint8_t>(src.GetPayload<EventType::AnalogCommandEvent>());
			break;
		case EventType::OctetString:
		{
			auto& osb = src.GetPayload<EventType::OctetString>();
			dst->octet_string.data = static_cast<const uint8_t*>(osb.data());
			dst->octet_string.size = osb.size();
			break;
		}
		case EventType::TimeAndInterval:
		{
			auto tai = src.GetPayload<EventType::TimeAndInterval>();
			dst->tai.time = std::get<0>(tai);
			dst->tai.interval = std::get<1>(tai);
			dst->tai.sequence = std::get<2>(tai);
			break;
		}
		case EventType::SecurityStat:
		{
			auto ss = src.GetPayload<EventType::SecurityStat>();
			dst->security_stat.assoc_id = ss.first;
			dst->security_stat.stat = ss.second;
			break;
		}
		case EventType::ControlRelayOutputBlock:
		{
			auto& crob = src.GetPayload<EventType::ControlRelayOutputBlock>();
			dst->crob.function_code = static_cast<uint8_t>(crob.functionCode);
			dst->crob.count = crob.count;
			dst->crob.on_time_ms = crob.onTimeMS;
			dst->crob.off_time_ms = crob.offTimeMS;
			dst->crob.status = static_cast<uint8_t>(crob.status);
			break;
		}
		case EventType::AnalogOutputInt16:
		{
			auto ao = src.GetPayload<EventType::AnalogOutputInt16>();
			dst->ao16.value = ao.first;
			dst->ao16.status = static_cast<uint8_t>(ao.second);
			break;
		}
		case EventType::AnalogOutputInt32:
		{
			auto ao = src.GetPayload<EventType::AnalogOutputInt32>();
			dst->ao32.value = ao.first;
			dst->ao32.status = static_cast<uint8_t>(ao.second);
			break;
		}
		case EventType::AnalogOutputFloat32:
		{
			auto ao = src.GetPayload<EventType::AnalogOutputFloat32>();
			dst->aof32.value = ao.first;
			dst->aof32.status = static_cast<uint8_t>(ao.second);
			break;
		}
		case EventType::AnalogOutputDouble64:
		{
			auto ao = src.GetPayload<EventType::AnalogOutputDouble64>();
			dst->aod64.value = ao.first;
			dst->aod64.status = static_cast<uint8_t>(ao.second);
			break;
		}
		case EventType::BinaryQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::BinaryQuality>());
			break;
		case EventType::DoubleBitBinaryQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::DoubleBitBinaryQuality>());
			break;
		case EventType::AnalogQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::AnalogQuality>());
			break;
		case EventType::CounterQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::CounterQuality>());
			break;
		case EventType::BinaryOutputStatusQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::BinaryOutputStatusQuality>());
			break;
		case EventType::FrozenCounterQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::FrozenCounterQuality>());
			break;
		case EventType::AnalogOutputStatusQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::AnalogOutputStatusQuality>());
			break;
		case EventType::OctetStringQuality:
			dst->quality_val = static_cast<uint16_t>(src.GetPayload<EventType::OctetStringQuality>());
			break;
		case EventType::ConnectState:
			dst->connect_state = static_cast<uint8_t>(src.GetPayload<EventType::ConnectState>());
			break;
		case EventType::TimeSync:
		{
			auto ts = src.GetPayload<EventType::TimeSync>();
			dst->time_sync.abs_time_ms = ts.first;
			dst->time_sync.sys_offset_ms = ts.second;
			break;
		}
		default:
			dst->stub = 0;
			break;
	}
}

std::shared_ptr<odc::EventInfo> EventFromC(const struct C_EventInfo* cevt)
{
	auto event_type = static_cast<odc::EventType>(cevt->event_type);
	auto event = std::make_shared<odc::EventInfo>(event_type, cevt->index,
		"", static_cast<odc::QualityFlags>(cevt->quality), cevt->timestamp);

	// Set source port
	if(cevt->source_port)
		event->SetSource(cevt->source_port);

	// Copy payload
	switch(event_type)
	{
		case odc::EventType::Binary:
			event->template SetPayload<odc::EventType::Binary>(cevt->payload.binary_val != 0);
			break;
		case odc::EventType::BinaryOutputStatus:
			event->template SetPayload<odc::EventType::BinaryOutputStatus>(cevt->payload.binary_val != 0);
			break;
		case odc::EventType::DoubleBitBinary:
		{
			auto dbb = odc::DBB(cevt->payload.dbb_val.a != 0, cevt->payload.dbb_val.b != 0);
			event->template SetPayload<odc::EventType::DoubleBitBinary>(std::move(dbb));
			break;
		}
		case odc::EventType::Analog:
		{
			auto tmp_a = cevt->payload.analog_val;
			event->template SetPayload<odc::EventType::Analog>(std::move(tmp_a));
			break;
		}
		case odc::EventType::AnalogOutputStatus:
		{
			auto tmp_aos = cevt->payload.analog_val;
			event->template SetPayload<odc::EventType::AnalogOutputStatus>(std::move(tmp_aos));
			break;
		}
		case odc::EventType::Counter:
		{
			auto tmp_c = cevt->payload.counter_val;
			event->template SetPayload<odc::EventType::Counter>(std::move(tmp_c));
			break;
		}
		case odc::EventType::FrozenCounter:
		{
			auto tmp_fc = cevt->payload.counter_val;
			event->template SetPayload<odc::EventType::FrozenCounter>(std::move(tmp_fc));
			break;
		}
		case odc::EventType::BinaryCommandEvent:
			event->template SetPayload<odc::EventType::BinaryCommandEvent>(
				static_cast<odc::CommandStatus>(cevt->payload.cmd_status));
			break;
		case odc::EventType::AnalogCommandEvent:
			event->template SetPayload<odc::EventType::AnalogCommandEvent>(
				static_cast<odc::CommandStatus>(cevt->payload.cmd_status));
			break;
		case odc::EventType::OctetString:
		{
			auto os_data = cevt->payload.octet_string;
			if(os_data.data && os_data.size > 0)
			{
				auto buf = std::string(reinterpret_cast<const char*>(os_data.data), os_data.size);
				event->template SetPayload<odc::EventType::OctetString>(odc::OctetStringBuffer(std::move(buf)));
			}
			else
			{
				event->template SetPayload<odc::EventType::OctetString>(odc::OctetStringBuffer());
			}
			break;
		}
		case odc::EventType::TimeAndInterval:
		{
			auto tai = odc::TAI(cevt->payload.tai.time, cevt->payload.tai.interval, cevt->payload.tai.sequence);
			event->template SetPayload<odc::EventType::TimeAndInterval>(std::move(tai));
			break;
		}
		case odc::EventType::SecurityStat:
		{
			auto ss = odc::SS(cevt->payload.security_stat.assoc_id, cevt->payload.security_stat.stat);
			event->template SetPayload<odc::EventType::SecurityStat>(std::move(ss));
			break;
		}
		case odc::EventType::ControlRelayOutputBlock:
		{
			odc::ControlRelayOutputBlock crob;
			crob.functionCode = static_cast<odc::ControlCode>(cevt->payload.crob.function_code);
			crob.count = cevt->payload.crob.count;
			crob.onTimeMS = cevt->payload.crob.on_time_ms;
			crob.offTimeMS = cevt->payload.crob.off_time_ms;
			crob.status = static_cast<odc::CommandStatus>(cevt->payload.crob.status);
			event->template SetPayload<odc::EventType::ControlRelayOutputBlock>(std::move(crob));
			break;
		}
		case odc::EventType::AnalogOutputInt16:
		{
			auto ao16 = odc::AO16(cevt->payload.ao16.value,
				static_cast<odc::CommandStatus>(cevt->payload.ao16.status));
			event->template SetPayload<odc::EventType::AnalogOutputInt16>(std::move(ao16));
			break;
		}
		case odc::EventType::AnalogOutputInt32:
		{
			auto ao32 = odc::AO32(cevt->payload.ao32.value,
				static_cast<odc::CommandStatus>(cevt->payload.ao32.status));
			event->template SetPayload<odc::EventType::AnalogOutputInt32>(std::move(ao32));
			break;
		}
		case odc::EventType::AnalogOutputFloat32:
		{
			auto aof = odc::AOF(cevt->payload.aof32.value,
				static_cast<odc::CommandStatus>(cevt->payload.aof32.status));
			event->template SetPayload<odc::EventType::AnalogOutputFloat32>(std::move(aof));
			break;
		}
		case odc::EventType::AnalogOutputDouble64:
		{
			auto aod = odc::AOD(cevt->payload.aod64.value,
				static_cast<odc::CommandStatus>(cevt->payload.aod64.status));
			event->template SetPayload<odc::EventType::AnalogOutputDouble64>(std::move(aod));
			break;
		}
		case odc::EventType::BinaryQuality:
			event->template SetPayload<odc::EventType::BinaryQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::DoubleBitBinaryQuality:
			event->template SetPayload<odc::EventType::DoubleBitBinaryQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::AnalogQuality:
			event->template SetPayload<odc::EventType::AnalogQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::CounterQuality:
			event->template SetPayload<odc::EventType::CounterQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::BinaryOutputStatusQuality:
			event->template SetPayload<odc::EventType::BinaryOutputStatusQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::FrozenCounterQuality:
			event->template SetPayload<odc::EventType::FrozenCounterQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::AnalogOutputStatusQuality:
			event->template SetPayload<odc::EventType::AnalogOutputStatusQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::OctetStringQuality:
			event->template SetPayload<odc::EventType::OctetStringQuality>(
				static_cast<odc::QualityFlags>(cevt->payload.quality_val));
			break;
		case odc::EventType::ConnectState:
			event->template SetPayload<odc::EventType::ConnectState>(
				static_cast<odc::ConnectState>(cevt->payload.connect_state));
			break;
		case odc::EventType::TimeSync:
		{
			auto ts = odc::AbsTime_n_SysOffs(cevt->payload.time_sync.abs_time_ms,
				cevt->payload.time_sync.sys_offset_ms);
			event->template SetPayload<odc::EventType::TimeSync>(std::move(ts));
			break;
		}
		default:
			// Stub types: no meaningful payload to copy
			break;
	}

	return event;
}

extern "C" void odc_InvokeStatusCallback(C_StatusCallback** cb, uint8_t status)
{
	if(!cb || !*cb)
	{
		if(auto log = odc::spdlog_get("opendatacon"))
			log->warn("odc_InvokeStatusCallback: null callback (already invoked?)");
		return;
	}
	auto* p = *cb;
	(*(p->cb))(static_cast<odc::CommandStatus>(status));
	delete p;
	*cb = nullptr;
}

extern "C" void odc_PublishEvent(void* inst, const struct C_EventInfo* cevt,
	C_StatusCallbackFunc_t callback, void* handle)
{
	if(!inst || !cevt)
		return;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end())
		return;

	// Deserialize C_EventInfo → EventInfo
	auto event = EventFromC(cevt);

	if(callback)
	{
		// Wrap the C function pointer + handle into a SharedStatusCallback_t
		auto sharedCb = std::make_shared<odc::SharedStatusCallback_t::element_type>(
			[callback, handle](odc::CommandStatus s)
			{
				callback(static_cast<uint8_t>(s), handle);
			});
		it->second->PublicPublishEvent(event, sharedCb);
	}
	else
	{
		it->second->PublicPublishEvent(event);
	}
}

extern "C" void* odc_msTimerCallback(void* inst, uint64_t ms,
	C_StatusCallbackFunc_t callback, void* handle)
{
	if(!inst || !callback)
		return nullptr;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end())
		return nullptr;

	auto* port = it->second;
	auto sync = port->GetStrand();
	auto tracker = port->GetHandlerTracker();

	auto timer = odc::asio_service::Get()->make_steady_timer();
	timer->expires_from_now(std::chrono::milliseconds(ms));

	auto active = std::make_shared<std::atomic<bool>>(true);

	auto pTimer = std::shared_ptr<asio::steady_timer>(std::move(timer));

	pTimer->async_wait(sync->wrap(
		[pTimer, active, callback, handle, tracker](asio::error_code err)
		{
			if(!active->exchange(false))
				return;
			callback(
				static_cast<uint8_t>(err ? odc::CommandStatus::UNDEFINED : odc::CommandStatus::SUCCESS),
				handle);
		}));

	return new C_TimerHandle{std::weak_ptr<asio::steady_timer>(pTimer), active};
}

extern "C" void odc_cancelTimer(void* timer_handle)
{
	if(!timer_handle)
		return;
	auto* handle = static_cast<C_TimerHandle*>(timer_handle);
	handle->active->store(false);
	if(auto timer = handle->weak_timer.lock())
		timer->cancel();
	delete handle;
}

extern "C" void odc_PublishConnectState(void* inst, int state)
{
	if(!inst)
		return;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end())
		return;

	auto cs = static_cast<odc::ConnectState>(state);
	auto event = std::make_shared<odc::EventInfo>(odc::EventType::ConnectState, 0, it->second->GetName());
	event->template SetPayload<odc::EventType::ConnectState>(std::move(cs));
	it->second->PublicPublishEvent(event);
}

extern "C" const char* odc_GetConfigJSON(void* inst)
{
	if(!inst)
		return nullptr;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end())
		return nullptr;

	return it->second->GetConfigStr().c_str();
}

extern "C" void odc_Log(void* inst, uint8_t level, const char* message)
{
	if(!inst || !message)
		return;
	{   auto it = odc::C_Port_instances.find(inst);
	    if(it != odc::C_Port_instances.end()) { it->second->Log(level, message); return; } }
	{   auto it = odc::C_Transform_instances.find(inst);
	    if(it != odc::C_Transform_instances.end()) { it->second->Log(level, message); return; } }
	{   auto it = odc::C_UI_instances.find(inst);
	    if(it != odc::C_UI_instances.end()) { it->second->Log(level, message); return; } }
}

extern "C" int odc_ShouldLog(void* inst, uint8_t level)
{
	if(!inst) return 0;
	{   auto it = odc::C_Port_instances.find(inst);
	    if(it != odc::C_Port_instances.end()) return it->second->ShouldLog(level) ? 1 : 0;}
	{   auto it = odc::C_Transform_instances.find(inst);
	    if(it != odc::C_Transform_instances.end()) return it->second->ShouldLog(level) ? 1 : 0;}
	{   auto it = odc::C_UI_instances.find(inst);
	    if(it != odc::C_UI_instances.end()) return it->second->ShouldLog(level) ? 1 : 0;}
	return 0;
}

/* ------------------------------------------------------------------ */
/*  Port introspection                                                  */
/* ------------------------------------------------------------------ */

extern "C" int odc_InDemand(void* inst)
{
	if(!inst) return 0;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end()) return 0;
	return it->second->PublicInDemand() ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/*  Date/time utilities                                                 */
/* ------------------------------------------------------------------ */

extern "C" uint64_t odc_msSinceEpoch(void)
{
	return odc::msSinceEpoch();
}

static odc::DateTimeOptions GetDateTimeOptions(const C_DateTimeOptions* options)
{
	odc::DateTimeOptions result;
	if(!options)
		return result;
	if(options->struct_size < sizeof(C_DateTimeOptions))
		throw std::invalid_argument("Invalid datetime options size");

	if(options->zone)
		result.zone = options->zone;
	if(options->format)
		result.format = options->format;

	if(options->style == C_DATETIME_LEGACY)
		result.style = odc::DateTimeFormatStyle::Legacy;
	else if(options->style != C_DATETIME_CHRONO)
		throw std::invalid_argument("Invalid datetime style");

	if(options->ambiguous == C_DATETIME_EARLIEST)
		result.ambiguous = odc::AmbiguousTimePolicy::Earliest;
	else if(options->ambiguous == C_DATETIME_LATEST)
		result.ambiguous = odc::AmbiguousTimePolicy::Latest;
	else if(options->ambiguous != C_DATETIME_REJECT)
		throw std::invalid_argument("Invalid ambiguity policy");

	return result;
}

static int odc_msSinceEpochToDateTime(uint64_t ms, const C_DateTimeOptions* options, char* buf, size_t buflen)
{
	if(!buf || !buflen)
		return -1;

	try
	{
		const auto result = odc::since_epoch_to_datetime(ms,GetDateTimeOptions(options));
		if(result.size() >= buflen)
			return -1;

		std::memcpy(buf,result.c_str(),result.size()+1);
		return 0;
	}
	catch(...)
	{
		return -1;
	}
}

static int odc_DateTimeToMsSinceEpoch(const char* datetime, const C_DateTimeOptions* options, uint64_t* out_ms)
{
	if(!datetime || !out_ms)
		return -1;

	try
	{
		*out_ms = odc::datetime_to_since_epoch(datetime,GetDateTimeOptions(options));
		return 0;
	}
	catch(...)
	{
		return -1;
	}
}

/* ------------------------------------------------------------------ */
/*  Hex encode / decode                                                 */
/* ------------------------------------------------------------------ */

extern "C" size_t odc_String2Hex(const uint8_t* data, size_t len,
	char* buf, size_t buflen)
{
	if(!data && len > 0) return 0;
	std::string hex = odc::buf2hex(data, len);
	if(buf && buflen > hex.size())
		std::memcpy(buf, hex.c_str(), hex.size() + 1);
	return hex.size();
}

extern "C" int odc_Hex2String(const char* hex, uint8_t* buf, size_t buflen)
{
	if(!hex) return -1;
	try
	{
		std::vector<uint8_t> result = odc::hex2buf(hex);
		if(!buf) return static_cast<int>(result.size());
		if(result.size() > buflen) return -1;
		std::memcpy(buf, result.data(), result.size());
		return static_cast<int>(result.size());
	}
	catch(...)
	{
		return -1;
	}
}

/* ------------------------------------------------------------------ */
/*  Path resolution                                                     */
/* ------------------------------------------------------------------ */

static int fill_buf(const std::string& s, char* buf, size_t buflen)
{
	if(!buf || s.size() + 1 > buflen) return -1;
	std::memcpy(buf, s.c_str(), s.size() + 1);
	return 0;
}

extern "C" int odc_GetWorkingDir(char* buf, size_t buflen)
{
	try
	{
		return fill_buf(std::filesystem::canonical(std::filesystem::current_path()).string(), buf, buflen);
	}
	catch(...)
	{
		return -1;
	}
}

extern "C" int odc_GetExecutableDir(char* buf, size_t buflen)
{
	try
	{
		return fill_buf(whereami::getExecutablePath().dirname(), buf, buflen);
	}
	catch(...)
	{
		return -1;
	}
}

/* ------------------------------------------------------------------ */
/*  Process spawning                                                    */
/* ------------------------------------------------------------------ */

// Build a std::vector<std::string> of extra args from a NULL-terminated argv
// (skip argv[0] — cmd is the executable, argv[0] is just convention)
static std::vector<std::string> argv_to_args(const char* const* argv)
{
	std::vector<std::string> args;
	if(!argv) return args;
	// skip argv[0]
	for(int i = 1; argv[i] != nullptr; ++i)
		args.push_back(argv[i]);
	return args;
}

extern "C" int64_t odc_SpawnDetached(const char* cmd, const char* const* argv)
{
	if(!cmd) return -1;
	try
	{
		return static_cast<int64_t>(spawn_detached(cmd, argv_to_args(argv)));
	}
	catch(...)
	{
		return -1;
	}
}

extern "C" int64_t odc_SpawnAttached(const char* cmd, const char* const* argv,
	FILE** stdin_file, FILE** stdout_file, FILE** stderr_file)
{
	if(stdin_file)  *stdin_file  = nullptr;
	if(stdout_file) *stdout_file = nullptr;
	if(stderr_file) *stderr_file = nullptr;
	if(!cmd) return -1;
	try
	{
		auto r = spawn_attached(cmd, argv_to_args(argv));
		if(stdin_file)  *stdin_file  = r.stdin_handle.to_file("w");
		if(stdout_file) *stdout_file = r.stdout_handle.to_file("r");
		if(stderr_file) *stderr_file = r.stderr_handle.to_file("r");
		return static_cast<int64_t>(r.pid);
	}
	catch(...)
	{
		return -1;
	}
}

extern "C" int odc_KillPid(int64_t pid, int sig)
{
	try
	{
		spawn_kill(static_cast<int>(pid), sig);
		return 0;
	}
	catch(...)
	{
		return -1;
	}
}

extern "C" int odc_WaitPid(int64_t pid, int nohang, int* exit_code)
{
	try
	{
		auto [exited, code] = spawn_wait(static_cast<int>(pid), nohang != 0);
		if(exited && exit_code) *exit_code = code;
		return exited ? 1 : 0;
	}
	catch(...)
	{
		return -1;
	}
}

/* ------------------------------------------------------------------ */
/*  Repeating timer                                                     */
/* ------------------------------------------------------------------ */

extern "C" void* odc_msRepeatingCallback(void* inst, uint64_t initial_ms,
	C_RepeatingCallbackFunc_t callback, void* handle)
{
	if(!inst || !callback) return nullptr;
	auto it = odc::C_Port_instances.find(inst);
	if(it == odc::C_Port_instances.end()) return nullptr;

	auto* port   = it->second;
	auto sync    = port->GetStrand();
	auto tracker = port->GetHandlerTracker();

	// make_steady_timer returns a unique_ptr; move into shared_ptr so the
	// lambda (stored in std::function) can capture it by copy.
	auto pTimer = std::shared_ptr<asio::steady_timer>(
		odc::asio_service::Get()->make_steady_timer());
	auto active = std::make_shared<std::atomic<bool>>(true);

	// pFn holds the handler std::function alive for the duration of the loop.
	// The lambda captures a weak_ptr to pFn — this breaks the ownership cycle
	// while still allowing the lambda to re-schedule itself.  pFn is stored in
	// C_TimerHandle::extra so it stays alive until the handle is cancelled/deleted.
	auto pFn = std::make_shared<std::function<void(asio::error_code)>>();
	std::weak_ptr<std::function<void(asio::error_code)>> weakFn(pFn);

	*pFn = [pTimer, active, callback, handle, sync, tracker, weakFn]
	       (asio::error_code err) mutable
		 {
			 if(!active->load() || err) return;

			 int64_t next_ms = callback(handle);
			 if(next_ms < 0 || !active->load()) return;

			 auto strongFn = weakFn.lock();
			 if(!strongFn) return;

			 pTimer->expires_from_now(std::chrono::milliseconds(next_ms));
			 pTimer->async_wait(sync->wrap(*strongFn));
		 };

	pTimer->expires_from_now(std::chrono::milliseconds(initial_ms));
	pTimer->async_wait(sync->wrap(*pFn));

	auto* th = new C_TimerHandle{
		std::weak_ptr<asio::steady_timer>(pTimer),
		active,
		pFn // keeps weakFn lockable for the life of the handle
	};
	return th;
}

/* ------------------------------------------------------------------ */
/*  Enum → string helpers                                               */
/* ------------------------------------------------------------------ */

extern "C" const char* odc_EventTypeToString(uint8_t event_type)
{
	static thread_local std::string buf;
	buf = odc::ToString(static_cast<odc::EventType>(event_type));
	return buf.c_str();
}

extern "C" const char* odc_CommandStatusToString(uint8_t status)
{
	static thread_local std::string buf;
	buf = odc::ToString(static_cast<odc::CommandStatus>(status));
	return buf.c_str();
}

extern "C" const char* odc_ControlCodeToString(uint8_t code)
{
	static thread_local std::string buf;
	buf = odc::ToString(static_cast<odc::ControlCode>(code));
	return buf.c_str();
}

extern "C" const char* odc_ConnectStateToString(uint8_t state)
{
	static thread_local std::string buf;
	buf = odc::ToString(static_cast<odc::ConnectState>(state));
	return buf.c_str();
}

extern "C" int odc_QualityFlagsToString(uint16_t flags, char* buf, size_t buflen)
{
	if(!buf || buflen == 0) return -1;
	std::string s = odc::ToString(static_cast<odc::QualityFlags>(flags));
	if(s.size() + 1 > buflen)
	{
		// truncate but always NUL-terminate
		std::memcpy(buf, s.c_str(), buflen - 1);
		buf[buflen - 1] = '\0';
		return -1;
	}
	std::memcpy(buf, s.c_str(), s.size() + 1);
	return 0;
}

/* ------------------------------------------------------------------ */
/*  C API version compatibility                                       */
/* ------------------------------------------------------------------ */
namespace odc
{
static bool ParseVersion(const std::string& str, int& major, int& minor)
{
	char extra;
	return std::sscanf(str.c_str(), "%d.%d%c", &major, &minor, &extra) == 2 && major >= 0 && minor >= 0;
}

bool CAPIVersionCompatible(const std::string& lib_version)
{
	int host_major, host_minor, lib_major, lib_minor;
	if(!ParseVersion(ODC_C_API_VERSION, host_major, host_minor) || !ParseVersion(lib_version, lib_major, lib_minor))
		return false;
	return lib_major == host_major && lib_minor <= host_minor;
}
}

/* ------------------------------------------------------------------ */
/*  Translation                                                       */
/* ------------------------------------------------------------------ */
namespace
{
//What the callbacks share with the engine: a callback isn't called once the engine is being destroyed
struct TranslationCallbackState
{
	std::shared_mutex Mutex;
	bool Closed = false;
	C_TranslationCallbacks Callbacks{};
};
}

struct C_TranslationEngine
{
	std::shared_ptr<TranslationCallbackState> pState;
	std::unique_ptr<odc::TranslationEngine> pEngine;
	std::vector<std::string> Channels;
};

static std::string& TranslationLastError()
{
	thread_local std::string last_error;
	return last_error;
}

static C_DynamicValue DynamicToC(const std::pair<std::string,odc::Value>& d, std::vector<std::string>& strings)
{
	C_DynamicValue out{};
	out.name = d.first.c_str();
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,bool>)
			{
				out.type = C_DYNAMIC_BOOL;
				out.value.boolean = x ? 1 : 0;
			}
			else if constexpr (std::is_same_v<T,int64_t>)
			{
				out.type = C_DYNAMIC_INT;
				out.value.integer = x;
			}
			else if constexpr (std::is_same_v<T,uint64_t>)
			{
				out.type = C_DYNAMIC_UINT;
				out.value.unsigned_integer = x;
			}
			else if constexpr (std::is_same_v<T,double> || std::is_same_v<T,float>)
			{
				out.type = C_DYNAMIC_DOUBLE;
				out.value.real = static_cast<double>(x);
			}
			else if constexpr (std::is_same_v<T,std::monostate>)
			{
				out.type = C_DYNAMIC_TEXT;
				out.value.text = "";
			}
			else
			{
				out.type = C_DYNAMIC_TEXT;
				strings.push_back(odc::ValueToText(odc::Value(x), odc::ConvContext{}));
				out.value.text = strings.back().c_str();
			}
		}, d.second);
	return out;
}

extern "C" C_TranslationEngine* odc_TranslationCreate(const char* config_json, int direction, const struct C_TranslationCallbacks* callbacks)
{
	try
	{
		if(!config_json)
			throw std::invalid_argument("config_json is null");
		if(direction < C_TRANSLATION_FORWARD || direction > C_TRANSLATION_BOTH)
			throw std::invalid_argument("Invalid translation direction");
		if(!callbacks || callbacks->struct_size < sizeof(C_TranslationCallbacks))
			throw std::invalid_argument("callbacks is null, or too small");

		Json::Value root;
		Json::CharReaderBuilder builder;
		std::string errs;
		std::istringstream ss(config_json);
		if(!Json::parseFromStream(builder, ss, &root, &errs) || !root.isObject())
			throw std::invalid_argument("config_json isn't a JSON object: "+errs);

		auto pHandle = std::make_unique<C_TranslationEngine>();
		pHandle->pState = std::make_shared<TranslationCallbackState>();
		pHandle->pState->Callbacks = *callbacks;
		pHandle->pEngine = odc::TranslationEngine::CreateFromConfig(root, static_cast<odc::TranslationEngine::Direction>(direction));
		for(const auto& ch : pHandle->pEngine->Channels())
			pHandle->Channels.push_back(ch);

		//the callbacks hold the state, not the engine, so they're safe while it's being destroyed
		std::weak_ptr<TranslationCallbackState> weak_state = pHandle->pState;
		pHandle->pEngine->SetOutputs(
			[weak_state](odc::TranslationEngine::Message&& msg)
			{
				auto state = weak_state.lock();
				if(!state)
					return;
				std::shared_lock lock(state->Mutex);
				if(state->Closed || !state->Callbacks.message)
					return;
				C_TranslationMessage out{};
				out.channel = msg.Channel.c_str();
				out.key = msg.Key.data();
				out.key_size = msg.Key.size();
				out.value = msg.Value.data();
				out.value_size = msg.Value.size();
				out.variant = msg.Variant.c_str();
				out.cookie = msg.Cookie.get();
				state->Callbacks.message(state->Callbacks.user, &out);
			},
			[weak_state](odc::EventsOut&& events)
			{
				auto state = weak_state.lock();
				if(!state)
					return;
				std::shared_lock lock(state->Mutex);
				if(state->Closed || !state->Callbacks.events)
					return;
				std::vector<C_EventInfo> cevents(events.Items.size());
				for(size_t i = 0; i < events.Items.size(); ++i)
				{
					const auto& evt = *events.Items[i].Event;
					auto& out = cevents[i];
					std::memset(&out, 0, sizeof(out));
					out.event_type = static_cast<uint8_t>(evt.GetEventType());
					out.index = evt.GetIndex();
					out.timestamp = evt.GetTimestamp();
					out.quality = static_cast<uint16_t>(evt.GetQuality());
					out.source_port = evt.GetSourcePort().c_str();
					if(evt.HasPayload())
						SerializePayload(evt, &out.payload);
				}
				std::vector<std::string> strings;
				strings.reserve(events.Envelope.size());
				std::vector<C_DynamicValue> dynamic;
				for(const auto& d : events.Envelope)
					dynamic.push_back(DynamicToC(d, strings));
				C_TranslationEvents out{};
				std::vector<C_StatusCallback*> status_callbacks;
				if(std::any_of(events.Items.begin(), events.Items.end(), [](const auto& i){ return bool(i.OnStatus); }))
				{
					for(const auto& item : events.Items)
						status_callbacks.push_back(item.OnStatus ? new C_StatusCallback(std::make_shared<std::function<void (odc::CommandStatus)>>(item.OnStatus)) : nullptr);
					out.status_callbacks = status_callbacks.data();
				}
				out.cookie = events.Cookie.get();
				out.event_count = cevents.size();
				out.events = cevents.data();
				out.dynamic_count = dynamic.size();
				out.dynamic = dynamic.data();
				state->Callbacks.events(state->Callbacks.user, &out);
			},
			[weak_state](const std::string& err)
			{
				auto state = weak_state.lock();
				if(!state)
					return;
				std::shared_lock lock(state->Mutex);
				if(!state->Closed && state->Callbacks.error)
					state->Callbacks.error(state->Callbacks.user, err.c_str());
			});
		return pHandle.release();
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
		return nullptr;
	}
}

extern "C" void odc_TranslationDestroy(C_TranslationEngine* engine)
{
	if(!engine)
		return;
	//wait for a callback that's running, and stop any more
	{
		std::unique_lock lock(engine->pState->Mutex);
		engine->pState->Closed = true;
	}
	delete engine;
}

extern "C" int odc_TranslationIsMapped(C_TranslationEngine* engine, const struct C_EventInfo* event, const char* sender_name)
{
	if(!engine || !event)
		return 0;
	try
	{
		return engine->pEngine->IsMapped(EventFromC(event), sender_name ? sender_name : "") ? 1 : 0;
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
		return 0;
	}
}

extern "C" int odc_TranslationFeed(C_TranslationEngine* engine, const struct C_EventInfo* event, const char* sender_name,
	const struct C_DynamicValue* dynamic, size_t dynamic_count, const char* variant, void* cookie)
{
	if(!engine || !event || (!dynamic && dynamic_count))
	{
		TranslationLastError() = "Null argument";
		return 1;
	}
	try
	{
		odc::DynamicFields dyn;
		for(size_t i = 0; i < dynamic_count; ++i)
		{
			const auto& d = dynamic[i];
			if(!d.name)
				throw std::invalid_argument("A dynamic value has no name");
			switch(d.type)
			{
				case C_DYNAMIC_BOOL: dyn.emplace_back(d.name, d.value.boolean != 0); break;
				case C_DYNAMIC_INT: dyn.emplace_back(d.name, d.value.integer); break;
				case C_DYNAMIC_UINT: dyn.emplace_back(d.name, d.value.unsigned_integer); break;
				case C_DYNAMIC_DOUBLE: dyn.emplace_back(d.name, d.value.real); break;
				case C_DYNAMIC_TEXT: dyn.emplace_back(d.name, std::string(d.value.text ? d.value.text : "")); break;
				default: throw std::invalid_argument("A dynamic value has an unknown type");
			}
		}
		//the cookie isn't ours to free
		std::shared_ptr<void> pCookie(cookie, [](void*){});
		engine->pEngine->Feed(EventFromC(event), sender_name ? sender_name : "", dyn, variant ? variant : "", cookie ? pCookie : nullptr);
		return 0;
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
		return 1;
	}
}

extern "C" int odc_TranslationFeedPayload(C_TranslationEngine* engine, const char* channel,
	const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size, const char* variant, void* cookie)
{
	if(!engine || (!value && value_size) || (!key && key_size))
	{
		TranslationLastError() = "Null argument";
		return C_TRANSLATION_NO_MATCH;
	}
	try
	{
		//the cookie isn't ours to free
		std::shared_ptr<void> pCookie(cookie, [](void*){});
		if(!engine->pEngine->FeedPayload(channel ? channel : "", key, key_size, value, value_size, variant ? variant : "", cookie ? pCookie : nullptr))
		{
			TranslationLastError() = "No deserialiser for the channel and key";
			return C_TRANSLATION_NO_MATCH;
		}
		return C_TRANSLATION_OK;
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
		return C_TRANSLATION_NO_MATCH;
	}
}

extern "C" void odc_TranslationFlush(C_TranslationEngine* engine)
{
	if(!engine)
		return;
	try
	{
		engine->pEngine->Flush();
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
	}
}

extern "C" void odc_TranslationDrain(C_TranslationEngine* engine, void (*done)(void*), void* user)
{
	if(!engine || !done)
		return;
	//like the callbacks: not called once the engine is being destroyed
	//(done is called with the lock held, so that it can't be called after translation_destroy(): so it can't destroy the engine itself)
	std::weak_ptr<TranslationCallbackState> weak_state = engine->pState;
	try
	{
		engine->pEngine->Drain([weak_state, done, user](bool)
			{
				auto state = weak_state.lock();
				if(!state)
					return;
				std::shared_lock lock(state->Mutex);
				if(!state->Closed)
					done(user);
			});
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
	}
}

extern "C" size_t odc_TranslationChannelCount(C_TranslationEngine* engine)
{
	return engine ? engine->Channels.size() : 0;
}

extern "C" const char* odc_TranslationChannel(C_TranslationEngine* engine, size_t index)
{
	if(!engine || index >= engine->Channels.size())
		return nullptr;
	return engine->Channels[index].c_str();
}

extern "C" const char* odc_TranslationLastError(void)
{
	return TranslationLastError().c_str();
}

/* ------------------------------------------------------------------ */
/*  Conversions from C                                                */
/* ------------------------------------------------------------------ */

namespace
{
//C_Value storage for a call
struct CValue
{
	C_Value Value{};
	std::string Text; //what Value points at, for an enumerated value
};

void ToCValue(const odc::Value& v, CValue& out)
{
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				out.Value.type = C_VALUE_NULL;
			else if constexpr (std::is_same_v<T,bool>)
			{
				out.Value.type = C_VALUE_BOOL;
				out.Value.value.boolean = x ? 1 : 0;
			}
			else if constexpr (std::is_same_v<T,int64_t>)
			{
				out.Value.type = C_VALUE_INT;
				out.Value.value.integer = x;
			}
			else if constexpr (std::is_same_v<T,uint64_t>)
			{
				out.Value.type = C_VALUE_UINT;
				out.Value.value.unsigned_integer = x;
			}
			else if constexpr (std::is_same_v<T,double>)
			{
				out.Value.type = C_VALUE_DOUBLE;
				out.Value.value.real = x;
			}
			else if constexpr (std::is_same_v<T,float>)
			{
				out.Value.type = C_VALUE_DOUBLE;
				out.Value.value.real = x;
			}
			else if constexpr (std::is_same_v<T,std::string>)
			{
				out.Value.type = C_VALUE_TEXT;
				out.Value.value.bytes = {x.c_str(), x.size()};
			}
			else if constexpr (std::is_same_v<T,odc::Bytes>)
			{
				out.Value.type = C_VALUE_BYTES;
				out.Value.value.bytes = {reinterpret_cast<const char*>(x.data()), x.size()};
			}
			else if constexpr (std::is_same_v<T,odc::TimeValue>)
			{
				out.Value.type = C_VALUE_TIME;
				out.Value.value.unsigned_integer = x.Ms;
			}
			else
			{
				out.Text = odc::ValueToText(odc::Value(x), {});
				out.Value.type = C_VALUE_TEXT;
				out.Value.value.bytes = {out.Text.c_str(), out.Text.size()};
			}
		}, v);
}

bool FromCValue(const C_Value& in, odc::Value& out)
{
	switch(in.type)
	{
		case C_VALUE_NULL: out = std::monostate(); return true;
		case C_VALUE_BOOL: out = in.value.boolean != 0; return true;
		case C_VALUE_INT: out = in.value.integer; return true;
		case C_VALUE_UINT: out = in.value.unsigned_integer; return true;
		case C_VALUE_DOUBLE: out = in.value.real; return true;
		case C_VALUE_TEXT:
			out = std::string(in.value.bytes.data ? in.value.bytes.data : "", in.value.bytes.data ? in.value.bytes.size : 0);
			return true;
		case C_VALUE_BYTES:
		{
			auto p = reinterpret_cast<const uint8_t*>(in.value.bytes.data);
			out = odc::Bytes(p, p + (p ? in.value.bytes.size : 0));
			return true;
		}
		case C_VALUE_TIME: out = odc::TimeValue{in.value.unsigned_integer}; return true;
	}
	return false;
}

class CCompiledConversion: public odc::ICompiledConversion
{
public:
	CCompiledConversion(const C_ConversionType& type, void* state): Type(type), State(state) {}
	~CCompiledConversion() override
	{
		if(Type.free_state)
			Type.free_state(State);
	}
	odc::ConvResult Write(const odc::Value& in, odc::Value& out) const override { return Call(Type.write, in, out); }
	odc::ConvResult Read(const odc::Value& in, odc::Value& out) const override { return Call(Type.read, in, out); }

private:
	C_ConversionType Type;
	void* State;

	odc::ConvResult Call(int (*func)(void*, const C_Value*, const C_ConversionResult*), const odc::Value& in, odc::Value& out) const
	{
		if(!func)
			return odc::ConvResult::Fail("This conversion can't be used in this direction");
		struct Result
		{
			odc::Value Out;
			bool Set = false;
			std::string Error;
		} result;
		CValue input;
		ToCValue(in, input);
		C_ConversionResult c_result;
		c_result.ctx = &result;
		c_result.set_value = [](void* ctx, const C_Value* value)
					   {
						   auto& r = *static_cast<Result*>(ctx);
						   r.Set = value && FromCValue(*value, r.Out);
					   };
		c_result.set_error = [](void* ctx, const char* message)
					   {
						   static_cast<Result*>(ctx)->Error = message ? message : "";
					   };
		const int rc = func(State, &input.Value, &c_result);
		if(rc == 0)
		{
			if(!result.Set)
				return odc::ConvResult::Fail("The conversion didn't give a value");
			out = std::move(result.Out);
			return {};
		}
		if(result.Error.empty())
			result.Error = "The conversion failed";
		return rc == 1 ? odc::ConvResult::Range(result.Error) : odc::ConvResult::Fail(result.Error);
	}
};
}

extern "C" int odc_RegisterConversion(const char* name, const C_ConversionType* type)
{
	if(!name || !type || type->struct_size < sizeof(C_ConversionType) || !type->compile || !type->write)
	{
		TranslationLastError() = "Invalid arguments to register_conversion()";
		return -1;
	}
	const C_ConversionType copy = *type;
	try
	{
		odc::ConversionRegistry::Register(odc::ConversionRegistry::FromFunctions(name,
			[copy](const odc::ConversionSpec& spec, std::string& error) -> std::shared_ptr<const odc::ICompiledConversion>
			{
				std::string options = Json::writeString(Json::StreamWriterBuilder(), spec.Options);
				char message[256] = "";
				void* state = copy.compile(copy.user, options.c_str(), message, sizeof(message));
				if(!state)
				{
					error = message[0] ? message : "The conversion can't be made";
					return nullptr;
				}
				return std::make_shared<CCompiledConversion>(copy, state);
			}));
		return 0;
	}
	catch(const std::exception& e)
	{
		TranslationLastError() = e.what();
		return -1;
	}
}

/* ------------------------------------------------------------------ */
/*  TranslationLibraries                                              */
/* ------------------------------------------------------------------ */

namespace odc
{

void LoadTranslationLibraries(const Json::Value& list)
{
	if(!list.isArray())
		throw std::runtime_error("TranslationLibraries has to be a list of library names and Lua scripts");
	for(const auto& entry : list)
	{
		if(!entry.isString())
			throw std::runtime_error("TranslationLibraries has to be a list of library names and Lua scripts");
		const auto name = entry.asString();
		const bool lua = name.size() > 4 && name.compare(name.size()-4, 4, ".lua") == 0;
		const auto lib_name = lua ? std::string("LuaWrappers") : name;
		auto lib = LoadModule(GetLibFileName(lib_name));
		if(!lib)
			throw std::runtime_error("TranslationLibraries: failed to load '" + lib_name + "'");
		if(lua)
		{
			auto load = reinterpret_cast<int (*)(const char*, char*, size_t)>(LoadSymbol(lib, "odc_load_conversion_script"));
			if(!load)
				throw std::runtime_error("TranslationLibraries: the Lua library can't load conversion scripts");
			char error[512] = "";
			if(load(name.c_str(), error, sizeof(error)) != 0)
				throw std::runtime_error(error);
			continue;
		}
		auto init = reinterpret_cast<void (*)(C_ODC_HostAPI*)>(LoadSymbol(lib, "odc_library_init"));
		auto version = reinterpret_cast<const char* (*)()>(LoadSymbol(lib, "odc_c_api_version"));
		//(a C++ library that links libODC registers directly, and needn't have either. One that uses the host table has to be built for this version of it)
		if(init || version)
		{
			if(!version)
				throw std::runtime_error("TranslationLibraries: '" + name + "' has odc_library_init() but no odc_c_api_version()");
			if(!CAPIVersionCompatible(version()))
				throw std::runtime_error("TranslationLibraries: '" + name + "' is built for C API " + version() + ", and this is " + ODC_C_API_VERSION);
		}
		if(init)
			init(&::g_host_api);
		auto reg = reinterpret_cast<void (*)()>(LoadSymbol(lib, "odc_translation_init"));
		if(!reg)
			throw std::runtime_error("TranslationLibraries: '" + name + "' has no odc_translation_init()");
		reg();
	}
}
}

/* ------------------------------------------------------------------ */
/*  Host API vtable — populated once, passed to port/transform/plugin */
/*  libraries via odc_library_init() so they have no link-time deps.  */
/* ------------------------------------------------------------------ */
C_ODC_HostAPI g_host_api = {
	odc_InvokeStatusCallback,
	odc_PublishEvent,
	odc_PublishConnectState,
	odc_GetConfigJSON,
	odc_Log,
	odc_ShouldLog,
	odc_msTimerCallback,
	odc_cancelTimer,
	odc_msRepeatingCallback,
	odc_InDemand,
	odc_msSinceEpoch,
	odc_msSinceEpochToDateTime,
	odc_DateTimeToMsSinceEpoch,
	odc_String2Hex,
	odc_Hex2String,
	odc_GetWorkingDir,
	odc_GetExecutableDir,
	odc_SpawnDetached,
	odc_SpawnAttached,
	odc_KillPid,
	odc_WaitPid,
	odc_EventTypeToString,
	odc_CommandStatusToString,
	odc_ControlCodeToString,
	odc_ConnectStateToString,
	odc_QualityFlagsToString,
	//translation
	odc_TranslationCreate,
	odc_TranslationDestroy,
	odc_TranslationIsMapped,
	odc_TranslationFeed,
	odc_TranslationFeedPayload,
	odc_TranslationFlush,
	odc_TranslationDrain,
	odc_TranslationChannelCount,
	odc_TranslationChannel,
	odc_TranslationLastError,
	odc_RegisterConversion
};
