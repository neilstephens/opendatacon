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
 * LuaPort.h
 *
 *  Created on: 17/06/2023
 *      Author: Neil Stephens
 */

#ifndef LuaTransform_H_
#define LuaTransform_H_

#include <Lua/DynamicSymbols.h>
#include <Lua/CLua.h>
#include <opendatacon/Transform.h>
#include <opendatacon/asio.h>

using namespace odc;

class LuaTransform: public Transform
{
public:
	LuaTransform(const std::string& Name, const Json::Value& params);
	~LuaTransform();

	const Json::Value GetCurrentState() const override;
	const Json::Value GetStatistics() const override;
	const Json::Value GetStatus() const override;

	void Enable() override
	{
		pLuaSyncStrand->post([this,h{handler_tracker}]()
			{
				Enable_();
			});
	}

	void Disable() override
	{
		pLuaSyncStrand->post([this,h{handler_tracker}]()
			{
				Disable_(h);
			});
	}

	void Event(std::shared_ptr<EventInfo> event, EvtHandler_ptr pAllow) override
	{
		if(!event)
			return (*pAllow)(event);

		pLuaSyncStrand->post([this,event,pAllow,h{handler_tracker}]()
			{
				Event_(event,pAllow);
			});
	}

private:
	Json::Value GetLuaValue(const char* function) const;
	Json::Value GetLuaValue_(const char* function) const;
	Lua::DynamicSymbols lua_syms; //in case lua modules need to resolve symbols
	std::shared_ptr<odc::asio_service> pIOS = odc::asio_service::Get();
	//copy this to posted handlers so we can manage lifetime
	std::shared_ptr<void> handler_tracker = odc::make_shared(char {});
	std::shared_ptr<odc::strand_t> pLuaSyncStrand = odc::make_shared(pIOS->make_strand());

	//synchronised versions of pubilic counterpart above
	void Enable_();
	void Disable_(const std::shared_ptr<void>& tracker);
	void Event_(std::shared_ptr<EventInfo> event, EvtHandler_ptr pAllow);

	lua_State* LuaState = luaL_newstate();
};

#endif /* LuaTransform_H_ */
