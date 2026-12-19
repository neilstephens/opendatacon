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
 * C_Transform.cpp
 *
 *  Created on: 23/05/2026
 *      Author: Neil Stephens
 */

#include "CAPI/C_Transform.h"
#include "C_Internal.h"
#include "CAPI/C_Version.h"

namespace odc
{

C_Transform::C_Transform(const std::string& aType, const std::string& aName,
	const Json::Value& params, module_ptr lib_handle, const std::string& aLoggerName):
	Transform(aName, params),
	C_Instance("C_Transform", aType, aName, lib_handle, aLoggerName, aType),
	p_create(nullptr), p_destroy(nullptr),
	p_enable(nullptr), p_disable(nullptr), p_event(nullptr)
{
	p_create  = reinterpret_cast<decltype(p_create)>(LoadSymbol(lib_handle, "odc_transform_create"));
	p_destroy = reinterpret_cast<decltype(p_destroy)>(LoadSymbol(lib_handle, "odc_transform_destroy"));
	p_enable  = reinterpret_cast<decltype(p_enable)>(LoadSymbol(lib_handle, "odc_transform_enable"));
	p_disable = reinterpret_cast<decltype(p_disable)>(LoadSymbol(lib_handle, "odc_transform_disable"));
	p_event   = reinterpret_cast<decltype(p_event)>(LoadSymbol(lib_handle, "odc_transform_event"));

	if(!p_create || !p_destroy || !p_enable || !p_disable || !p_event)
	{
		if(auto log = odc::spdlog_get("opendatacon"))
			log->error("C_Transform '{}': missing required C API symbols", aName);
		throw std::runtime_error("C_Transform missing required C API symbols");
	}

	ConfigStr = JsonToCString(params);
	Created(p_create(Type.c_str(), aName.c_str(), ConfigStr.c_str()), p_destroy);
}

C_Transform::~C_Transform()
{
	Destroy();
}

void C_Transform::Enable_()
{
	if(p_enable)
		p_enable(GetCInst());
}

void C_Transform::Disable_()
{
	if(p_disable)
		p_disable(GetCInst());
}

void C_Transform::Event_(std::shared_ptr<EventInfo> event, EvtHandler_ptr pAllow)
{
	if(!p_event || !event)
	{
		if(pAllow)
			(*pAllow)(event);
		return;
	}

	C_EventInfo cevt = C_EVENT_INFO_INIT;
	EventToC(*event, cevt);

	//the library passes the event (or not) by invoking the callback, exactly once
	p_event(GetCInst(), &cevt, new C_PassCallback(std::move(pAllow)));
}

} // namespace odc
