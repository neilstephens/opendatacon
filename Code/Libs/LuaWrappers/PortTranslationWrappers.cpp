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
 * PortTranslationWrappers.cpp
 *
 *  Author: Neil Stephens
 */
#include "PortTranslationWrappers.h"
#include "LuaHelpers.h"
#include "IOTypeWrappers.h"
#include "TranslationWrappers.h"
#include "UtilWrappers.h"
#include <algorithm>

namespace
{
const char* const BindingMeta = "odc.PortTranslation";

struct LuaCookie
{
	odc::Value Val;
};

struct Binding
{
	const std::unique_ptr<odc::PortTranslation>* ppTranslation;
	std::string Name;
	std::string LogName;
};

int PushTrue(lua_State* L)
{
	lua_pushboolean(L,true);
	return 1;
}

int PushError(lua_State* L, const std::string& err)
{
	lua_pushnil(L);
	lua_pushstring(L,err.c_str());
	return 2;
}

//Optional string argument. Returns false (rather than raising a Lua error across C++ frames) if it isn't one
bool OptString(lua_State* L, int idx, std::string& out)
{
	out.clear();
	if(lua_isnoneornil(L,idx))
		return true;
	if(lua_type(L,idx) != LUA_TSTRING)
		return false;
	size_t len = 0;
	auto s = lua_tolstring(L,idx,&len);
	out.assign(s,len);
	return true;
}

//A cookie is a nil, boolean, number or string; it's returned with the message
bool CookieArg(lua_State* L, int idx, std::shared_ptr<void>& cookie)
{
	if(lua_isnoneornil(L,idx))
		return true;
	const int ct = lua_type(L,idx);
	if(!(ct == LUA_TBOOLEAN || ct == LUA_TNUMBER || ct == LUA_TSTRING))
		return false;
	cookie = std::make_shared<LuaCookie>(LuaCookie{FieldValueFromLua(L,idx)});
	return true;
}

//The binding is the functions' upvalue. Returns null (error pushed) if the port has no engine; raises no Lua error
odc::PortTranslation* Engine(lua_State* L, Binding*& binding, int& nret)
{
	binding = static_cast<Binding*>(lua_touserdata(L,lua_upvalueindex(1)));
	auto pTranslation = binding->ppTranslation->get();
	if(!pTranslation)
		nret = PushError(L,"The port has no translation (its config has no translation members)");
	return pTranslation;
}

int LuaSerialise(lua_State* L)
{
	Binding* b;
	int nret;
	auto pTranslation = Engine(L,b,nret);
	if(!pTranslation)
		return nret;
	auto event = EventInfoFromLua(L,b->Name,b->LogName,1);
	if(!event)
		return PushError(L,"invalid_options: event");
	std::string sender;
	if(!OptString(L,2,sender))
		return PushError(L,"invalid_options: sender");
	odc::DynamicFields dyn;
	if(!lua_isnoneornil(L,3))
	{
		if(!lua_istable(L,3))
			return PushError(L,"invalid_options: dynamic");
		lua_pushnil(L);
		while(lua_next(L,3))
		{
			const int vt = lua_type(L,-1);
			if(lua_type(L,-2) != LUA_TSTRING || !(vt == LUA_TBOOLEAN || vt == LUA_TNUMBER || vt == LUA_TSTRING))
			{
				lua_pop(L,2);
				return PushError(L,"invalid_options: dynamic");
			}
			dyn.emplace_back(lua_tostring(L,-2),FieldValueFromLua(L,-1));
			lua_pop(L,1);
		}
	}
	std::string variant;
	if(!OptString(L,4,variant))
		return PushError(L,"invalid_options: variant");
	std::shared_ptr<void> cookie;
	if(!CookieArg(L,5,cookie))
		return PushError(L,"invalid_options: cookie");
	try
	{
		pTranslation->Feed(event,sender,dyn,variant,cookie);
	}
	catch(const std::exception& e)
	{
		return PushError(L,e.what());
	}
	return PushTrue(L);
}

int LuaDeserialise(lua_State* L)
{
	Binding* b;
	int nret;
	auto pTranslation = Engine(L,b,nret);
	if(!pTranslation)
		return nret;
	std::string channel, key, value, variant;
	if(!OptString(L,1,channel))
		return PushError(L,"invalid_options: channel");
	if(!OptString(L,2,key))
		return PushError(L,"invalid_options: key");
	if(lua_type(L,3) != LUA_TSTRING || !OptString(L,3,value))
		return PushError(L,"invalid_options: value");
	if(!OptString(L,4,variant))
		return PushError(L,"invalid_options: variant");
	const bool has_key = !lua_isnoneornil(L,2);
	std::shared_ptr<void> cookie;
	if(!CookieArg(L,5,cookie))
		return PushError(L,"invalid_options: cookie");
	try
	{
		if(!pTranslation->FeedPayload(channel,has_key ? reinterpret_cast<const uint8_t*>(key.data()) : nullptr,key.size(),
			reinterpret_cast<const uint8_t*>(value.data()),value.size(),variant,cookie))
		{
			lua_pushboolean(L,false);
			lua_pushstring(L,"no_match");
			return 2;
		}
	}
	catch(const std::exception& e)
	{
		return PushError(L,e.what());
	}
	return PushTrue(L);
}

int LuaIsMapped(lua_State* L)
{
	Binding* b;
	int nret;
	auto pTranslation = Engine(L,b,nret);
	if(!pTranslation)
		return nret;
	auto event = EventInfoFromLua(L,b->Name,b->LogName,1);
	if(!event)
		return PushError(L,"invalid_options: event");
	std::string sender;
	if(!OptString(L,2,sender))
		return PushError(L,"invalid_options: sender");
	try
	{
		lua_pushboolean(L,pTranslation->IsMapped(event,sender));
	}
	catch(const std::exception& e)
	{
		return PushError(L,e.what());
	}
	return 1;
}

int LuaFlush(lua_State* L)
{
	Binding* b;
	int nret;
	auto pTranslation = Engine(L,b,nret);
	if(!pTranslation)
		return nret;
	try
	{
		pTranslation->Flush();
	}
	catch(const std::exception& e)
	{
		return PushError(L,e.what());
	}
	return PushTrue(L);
}

int LuaChannels(lua_State* L)
{
	Binding* b;
	int nret;
	auto pTranslation = Engine(L,b,nret);
	if(!pTranslation)
		return nret;
	const auto& channels = pTranslation->Channels();
	lua_createtable(L,static_cast<int>(channels.size()),0);
	lua_Integer i = 0;
	for(const auto& c : channels)
	{
		lua_pushlstring(L,c.data(),c.size());
		lua_rawseti(L,-2,++i);
	}
	return 1;
}

int BindingGC(lua_State* L)
{
	std::destroy_at(static_cast<Binding*>(lua_touserdata(L,1)));
	return 0;
}
}

void ExportPortTranslation(lua_State* const L, const std::unique_ptr<odc::PortTranslation>* ppTranslation, const std::string& Name, const std::string& LogName)
{
	GetGlobalRaw(L,"odc");
	if(!lua_istable(L,-1))
	{
		lua_pop(L,1);
		return;
	}
	if(luaL_newmetatable(L,BindingMeta))
	{
		lua_pushcfunction(L,BindingGC);
		SetFieldRaw(L,-2,"__gc");
	}
	lua_pop(L,1);

	static const luaL_Reg functions[] =
	{
		{"Serialise",LuaSerialise},
		{"Deserialise",LuaDeserialise},
		{"IsMapped",LuaIsMapped},
		{"TranslationFlush",LuaFlush},
		{"TranslationChannels",LuaChannels},
		{nullptr,nullptr}
	};
	for(const auto* f = functions; f->name; ++f)
	{
		auto p = lua_newuserdatauv(L,sizeof(Binding),0);
		new(p) Binding{ppTranslation,Name,LogName};
		luaL_setmetatable(L,BindingMeta);
		lua_pushcclosure(L,f->func,1);
		SetFieldRaw(L,-2,f->name);
	}
	lua_pop(L,1);
}

int PushTranslationMessage(lua_State* const L, const odc::TranslationEngine::Message& msg)
{
	lua_createtable(L,0,5);
	auto str = [L](const char* k, const char* d, size_t n){ lua_pushlstring(L,d,n); SetFieldRaw(L,-2,k); };
	str("channel",msg.Channel.data(),msg.Channel.size());
	str("key",reinterpret_cast<const char*>(msg.Key.data()),msg.Key.size());
	str("value",reinterpret_cast<const char*>(msg.Value.data()),msg.Value.size());
	str("variant",msg.Variant.data(),msg.Variant.size());
	if(auto cookie = static_cast<const LuaCookie*>(msg.Cookie.get()))
	{
		PushFieldValue(L,cookie->Val);
		SetFieldRaw(L,-2,"cookie");
	}
	return 1;
}

int PushTranslationEvents(lua_State* const L, const odc::EventsOut& events)
{
	lua_createtable(L,static_cast<int>(events.Items.size()),0);
	lua_Integer i = 0;
	for(const auto& item : events.Items)
	{
		PushEventInfo(L,item.Event);
		lua_rawseti(L,-2,++i);
	}
	lua_createtable(L,0,static_cast<int>(events.Envelope.size()));
	for(const auto& [k,v] : events.Envelope)
	{
		PushFieldValue(L,v);
		SetFieldRaw(L,-2,k.c_str());
	}
	if(auto cookie = static_cast<const LuaCookie*>(events.Cookie.get()))
		PushFieldValue(L,cookie->Val);
	else
		lua_pushnil(L);
	if(std::none_of(events.Items.begin(),events.Items.end(),[](const auto& i){ return bool(i.OnStatus); }))
		return 3;
	//callbacks[i]: function(status) for events[i]
	lua_createtable(L,static_cast<int>(events.Items.size()),0);
	i = 0;
	for(const auto& item : events.Items)
	{
		++i;
		if(!item.OnStatus)
			continue;
		auto p = lua_newuserdatauv(L,sizeof(std::shared_ptr<void>),0);
		new(p) std::shared_ptr<void>(std::make_shared<std::function<void (odc::CommandStatus)>>(item.OnStatus));
		luaL_getmetatable(L,"std_shared_ptr_void");
		lua_setmetatable(L,-2);
		lua_pushcclosure(L,[](lua_State* const L) -> int
			{
				auto cb_void = static_cast<std::shared_ptr<void>*>(lua_touserdata(L,lua_upvalueindex(1)));
				auto cb = std::static_pointer_cast<std::function<void (odc::CommandStatus)>>(*cb_void);
				int is_integer = 0;
				const auto status = lua_tointegerx(L,1,&is_integer);
				if(!is_integer)
					return ReturnError(L,"opendatacon","A status callback needs the status, an integer");
				(*cb)(static_cast<odc::CommandStatus>(status));
				return 0;
			},1);
		lua_rawseti(L,-2,i);
	}
	return 4;
}
