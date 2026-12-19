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
 * C_Instance.cpp
 *
 *  Author: Neil Stephens
 */

#include "CAPI/C_Instance.h"
#include "CAPI/C_Version.h"
#include "C_Internal.h"
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace odc
{

namespace
{
struct Registry
{
	std::mutex Mutex;
	std::unordered_map<void*, C_Instance*> Instances;
};
Registry& GetRegistry()
{
	static Registry registry;
	return registry;
}
}

std::string JsonToCString(const Json::Value& json)
{
	if(json.isNull())
		return "";
	Json::StreamWriterBuilder wbuilder;
	wbuilder["commentStyle"] = "None";
	wbuilder["indentation"] = "";
	return Json::writeString(wbuilder, json);
}

C_Instance::C_Instance(const std::string& kind, const std::string& aType, const std::string& aName, module_ptr lib_handle,
	const std::string& aLoggerName, const std::string& logger_default):
	CName(aName),
	Type(aType),
	Kind(kind),
	ModuleLog(aLoggerName.empty() ? logger_default : aLoggerName),
	ModuleVersion(aLoggerName.empty() ? logger_default : aLoggerName)
{
	auto fail = [&](const std::string& msg)
			{
				if(auto log = odc::spdlog_get("opendatacon"))
					log->error("{} '{}': {}", Kind, aName, msg);
				throw std::runtime_error(Kind + " " + msg);
			};
	auto c_api_version = reinterpret_cast<decltype(&odc_c_api_version)>(LoadSymbol(lib_handle, "odc_c_api_version"));
	if(!c_api_version)
		fail("missing C API version symbol");
	if(!CAPIVersionCompatible(c_api_version()))
		fail(std::string("C API version mismatch (host is ") + ODC_C_API_VERSION + ", library is " + c_api_version() + ")");
	if(auto lib_init = reinterpret_cast<void (*)(C_ODC_HostAPI*)>(LoadSymbol(lib_handle, "odc_library_init")))
		lib_init(&g_host_api);
	ModuleVersion.Read(lib_handle);
}

void C_Instance::Created(void* inst, void (*destroy)(void*))
{
	if(!inst)
	{
		if(auto log = odc::spdlog_get("opendatacon"))
			log->error("{} '{}': the library made no instance (odc_*_create() returned NULL)", Kind, CName);
		throw std::runtime_error(Kind + " create returned NULL");
	}
	auto& reg = GetRegistry();
	{
		std::scoped_lock lck(reg.Mutex);
		if(reg.Instances.emplace(inst, this).second)
		{
			c_inst = inst;
			p_destroy = destroy;
			return;
		}
	}
	if(auto log = odc::spdlog_get("opendatacon"))
		log->error("{} '{}': the library made an instance that is already in use (odc_*_create() has to return a unique pointer)", Kind, CName);
	if(destroy)
		destroy(inst);
	throw std::runtime_error(Kind + " create returned an instance that's in use");
}

void C_Instance::Destroy()
{
	if(!c_inst)
		return;
	std::weak_ptr<void> tracker = handler_tracker;
	handler_tracker.reset();
	while(!tracker.expired() && !pCIOS->stopped())
		if(!pCIOS->poll_one()) std::this_thread::yield();

	auto inst = std::exchange(c_inst, nullptr);
	if(p_destroy)
		p_destroy(inst);
	//(after: the library can use host calls while it's destroying the instance, and its pointer can only be made again once it's destroyed)
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	reg.Instances.erase(inst);
}

C_Instance* C_Instance::Find(void* inst)
{
	if(!inst)
		return nullptr;
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	auto it = reg.Instances.find(inst);
	return it == reg.Instances.end() ? nullptr : it->second;
}

void C_Instance::Log(int level, const std::string& msg)
{
	if(auto log = ModuleLog.GetLog())
		log->log(static_cast<spdlog::level::level_enum>(level), "{}: {}", CName, msg);
}

bool C_Instance::ShouldLog(int level) const
{
	return ModuleLog.ShouldLog(static_cast<spdlog::level::level_enum>(level));
}

}
