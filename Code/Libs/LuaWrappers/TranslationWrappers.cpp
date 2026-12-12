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
 * TranslationWrappers.cpp
 *
 *  Author: Neil Stephens
 */
/*
 *  TranslationWrappers.cpp
 */

#include "TranslationWrappers.h"
#include "IOTypeWrappers.h"
#include <opendatacon/Translation.h>
#include <memory>
#include <sstream>
#include <string>

void PushFieldValue(lua_State* const L, const odc::Value& v)
{
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				lua_pushnil(L);
			else if constexpr (std::is_same_v<T,bool>)
				lua_pushboolean(L,x);
			else if constexpr (std::is_same_v<T,int64_t> || std::is_same_v<T,uint64_t>)
				lua_pushinteger(L,static_cast<lua_Integer>(x));
			else if constexpr (std::is_same_v<T,double> || std::is_same_v<T,float>)
				lua_pushnumber(L,static_cast<lua_Number>(x));
			else if constexpr (std::is_same_v<T,std::string>)
				lua_pushlstring(L,x.data(),x.size());
			else if constexpr (std::is_same_v<T,odc::Bytes>)
				lua_pushlstring(L,reinterpret_cast<const char*>(x.data()),x.size());
			else if constexpr (std::is_same_v<T,odc::EnumValue>)
				lua_pushinteger(L,static_cast<lua_Integer>(x.Num));
			else
				lua_pushinteger(L,static_cast<lua_Integer>(x.Ms));
		}, v);
}

odc::Value FieldValueFromLua(lua_State* const L, int idx)
{
	switch(lua_type(L,idx))
	{
		case LUA_TBOOLEAN: return static_cast<bool>(lua_toboolean(L,idx));
		case LUA_TNUMBER:
			if(lua_isinteger(L,idx))
				return static_cast<int64_t>(lua_tointeger(L,idx));
			return lua_tonumber(L,idx);
		case LUA_TSTRING:
		{
			size_t len;
			auto str = lua_tolstring(L,idx,&len);
			return std::string(str,len);
		}
		default: return {};
	}
}

namespace
{

odc::ExtraPointFields ExtraFieldsFromLua(lua_State* const L, int idx)
{
	odc::ExtraPointFields extra;
	if(idx < 0)
		idx = lua_gettop(L) + (idx+1);
	if(!lua_istable(L,idx))
		return extra;
	lua_pushnil(L);
	while(lua_next(L, idx) != 0)
	{
		//copy the key, so lua_tostring doesn't confuse lua_next
		lua_pushvalue(L,-2);
		const char* k = lua_tostring(L,-1);
		const char* v = lua_tostring(L,-2);
		if(k && v)
			extra[k] = v;
		lua_pop(L,2);
	}
	return extra;
}

enum class Kind { Template, CBOR };

//Does the work, and returns false (with an error message) rather than throwing, because
//	the caller has to raise the Lua error outside the scope of any C++ objects
bool Translate(lua_State* const L, Kind kind, std::string& err)
{
	try
	{
		auto pConf = static_cast<const odc::TranslationConfig*>(lua_touserdata(L, lua_upvalueindex(1)));
		//(no luaL_check*: they raise Lua errors, which would jump over the C++ objects here)
		if(lua_type(L, 1) != LUA_TSTRING)
		{
			err = "The first argument has to be the template or layout, as a string";
			return false;
		}
		if(!lua_isnoneornil(L, 3) && lua_type(L, 3) != LUA_TSTRING)
		{
			err = "The sender name has to be a string";
			return false;
		}
		size_t spec_len;
		const char* spec = lua_tolstring(L, 1, &spec_len);
		const char* sender = lua_isnoneornil(L, 3) ? "" : lua_tostring(L, 3);
		const int nargs = lua_gettop(L);
		auto event = EventInfoFromLua(L, "odc translation wrapper", pConf->LogName, 2);
		//(it leaves what it pushed on the stack: the arguments after the event are where they were)
		lua_settop(L, nargs);
		if(!event)
		{
			err = "The event argument is not a valid EventInfo";
			return false;
		}
		auto extra = ExtraFieldsFromLua(L, 4);

		Json::Value def(Json::objectValue);
		if(kind == Kind::Template)
		{
			def["Type"] = "Template";
			def["Template"] = std::string(spec, spec_len);
		}
		else
		{
			def["Type"] = "CBOR";
			Json::CharReaderBuilder builder;
			std::string errs;
			std::istringstream ss(std::string(spec, spec_len));
			if(!Json::parseFromStream(builder, ss, &def["Item"], &errs))
				throw odc::TranslationError("The CBOR layout isn't valid JSON: " + errs);
		}
		odc::CodecEnv env;
		env.Config = *pConf;
		env.Origin = "odc translation wrapper";
		auto pSer = odc::TranslationFactory::CreateSerialiser(def, env);
		odc::SerialiseContext ctx;
		ctx.Event = event;
		ctx.SenderName = sender;
		ctx.PointFields = pSer->TypePointFields(extra);
		auto bytes = pSer->SerialiseNow(ctx);
		lua_pushlstring(L, reinterpret_cast<const char*>(bytes.data()), bytes.size());
		return true;
	}
	catch(const std::exception& e)
	{
		err = e.what();
		return false;
	}
}

template <Kind K>
int LuaTranslate(lua_State* L)
{
	{
		std::string err;
		if(Translate(L, K, err))
			return 1;
		lua_pushstring(L, err.c_str());
	}
	return lua_error(L);
}

}

void ExportTranslationWrappers(lua_State* const L, const odc::TranslationConfig* pConf)
{
	static const odc::TranslationConfig default_config;
	if(!pConf)
		pConf = &default_config;

	lua_getglobal(L,"odc");
	lua_pushlightuserdata(L, const_cast<odc::TranslationConfig*>(pConf));
	lua_pushcclosure(L, LuaTranslate<Kind::Template>, 1);
	lua_setfield(L,-2,"FillTemplate");
	lua_pushlightuserdata(L, const_cast<odc::TranslationConfig*>(pConf));
	lua_pushcclosure(L, LuaTranslate<Kind::CBOR>, 1);
	lua_setfield(L,-2,"CBOREncode");
	lua_pop(L,1);
}
