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
 * C_Instance.h
 *
 *  Base of the C API wrappers (ports, transforms): the library's instance and the host services for it (logging, timers, config).
 *
 *  Author: Neil Stephens
 */

#ifndef C_INSTANCE_H
#define C_INSTANCE_H

#include "CAPI/C_ModuleVersions.h"
#include <opendatacon/LogHelpers.h>
#include <opendatacon/Platform.h>
#include <opendatacon/asio.h>
#include <opendatacon/odc_c_api.h>
#include <json/json.h>
#include <memory>
#include <string>

namespace odc
{

class C_Instance
{
public:
	virtual ~C_Instance() = default;

	//The library's instance; the key of host calls. Null once destroyed.
	void* GetCInst() const { return c_inst; }
	void Log(int level, const std::string& msg);
	bool ShouldLog(int level) const;
	std::shared_ptr<odc::strand_t> GetStrand() const { return pSyncStrand; }
	std::shared_ptr<void> GetHandlerTracker() const { return handler_tracker; }
	const std::string& GetConfigStr() const { return ConfigStr; }
	const std::string& GetType() const { return Type; }
	void AddModuleVersion(Json::Value& modules) const { ModuleVersion.AddTo(modules); }

	//The wrapper of a library instance, or null
	static C_Instance* Find(void* inst);
	template <typename T>
	static T* Find(void* inst) { return dynamic_cast<T*>(Find(inst)); }

protected:
	//kind: name used in messages (eg. "C_Port"). aLoggerName: logger for the library's output, else logger_default.
	//Checks the library's C API version and gives it the host API. Throws std::runtime_error if unusable.
	C_Instance(const std::string& kind, const std::string& aType, const std::string& aName, module_ptr lib_handle,
		const std::string& aLoggerName, const std::string& logger_default);

	//Registers the odc_<kind>_create() result. Throws if it's NULL or already registered (calling destroy if non-NULL).
	void Created(void* inst, void (*destroy)(void*));
	//Waits for queued handlers, then has the library destroy the instance
	void Destroy();

	mutable std::shared_ptr<void> handler_tracker = std::make_shared<char>();
	std::shared_ptr<odc::asio_service> pCIOS = odc::asio_service::Get();
	mutable std::shared_ptr<odc::strand_t> pSyncStrand = pCIOS->make_strand();
	std::string ConfigStr;
	std::string CName;
	std::string Type;

private:
	std::string Kind;
	LogHelpers ModuleLog; //the library's logger
	CAPIModuleVersion ModuleVersion;
	void* c_inst = nullptr;
	void (*p_destroy)(void*) = nullptr;
};

//Compact JSON text
std::string JsonToCString(const Json::Value& json);

}

#endif // C_INSTANCE_H
