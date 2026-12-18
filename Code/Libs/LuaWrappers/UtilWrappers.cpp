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
 *  UtilWrappers.cpp
 *
 *  Created on: 18/06/2023
 *      Author: Neil Stephens
 */
#include "UtilWrappers.h"
#include <whereami++.h>
#include <Lua/CLua.h>
#include <opendatacon/util.h>
#include <opendatacon/IOTypes.h>
#include <opendatacon/Platform.h>
#include <json/json.h>
#include <limits>

//Convert JSON to a Lua table on the Lua stack
void PushJSON(lua_State* const L, const Json::Value& JSON, bool nullAsText)
{
	if(JSON.isNull())
	{
		if(nullAsText)
			lua_pushstring(L,"Json::nullValue");
		else
			lua_pushnil(L);
		return;
	}
	if(JSON.isObject())
	{
		lua_newtable(L);
		for(const auto& m : JSON.getMemberNames())
		{
			lua_pushstring(L,m.c_str());
			PushJSON(L,JSON[m],nullAsText);
			lua_settable(L,-3);
		}
		return;
	}
	if(JSON.isArray())
	{
		lua_createtable(L, JSON.size(), 0);
		for(Json::ArrayIndex n=0; n<JSON.size(); n++)
		{
			PushJSON(L,JSON[n],nullAsText);
			lua_rawseti(L,-2,n+1);
		}
		return;
	}
	if(JSON.isBool())
	{
		lua_pushboolean(L,JSON.asBool());
		return;
	}
	if(JSON.isIntegral())
	{
		//(a number that doesn't fit in a Lua integer is a float, not a negative integer)
		if(JSON.isUInt64() && !JSON.isInt64())
			lua_pushnumber(L,JSON.asDouble());
		else
			lua_pushinteger(L,JSON.asInt64());
		return;
	}
	if(JSON.isNumeric())
	{
		lua_pushnumber(L,JSON.asDouble());
		return;
	}
	if(JSON.isString())
	{
		lua_pushstring(L,JSON.asCString());
		return;
	}
	lua_pushnil(L);
	return;
}

//A Lua value as JSON: a table is an array if its keys are 1..n, else an object (so an empty table is an empty object).
//	False, with the reason in why, if there's no JSON form (a function, a table of mixed keys, nested more than maxDepth deep ...)
bool LuaToJson(lua_State* L, int idx, Json::Value& out, std::string& why, int maxDepth)
{
	idx = lua_absindex(L,idx);
	switch(lua_type(L,idx))
	{
		case LUA_TNIL:
			out = Json::Value();
			return true;
		case LUA_TBOOLEAN:
			out = static_cast<bool>(lua_toboolean(L,idx));
			return true;
		case LUA_TNUMBER:
			if(lua_isinteger(L,idx))
				out = static_cast<Json::Int64>(lua_tointeger(L,idx));
			else
				out = lua_tonumber(L,idx);
			return true;
		case LUA_TSTRING:
		{
			size_t len = 0;
			auto s = lua_tolstring(L,idx,&len);
			out = std::string(s,len);
			return true;
		}
		case LUA_TTABLE:
			break;
		default:
			why = std::string("a ")+luaL_typename(L,idx)+" has no JSON form";
			return false;
	}
	//(each level of a table uses a few slots of the Lua stack)
	if(maxDepth < 0 || !lua_checkstack(L,4))
	{
		why = "it is nested too deeply";
		return false;
	}
	const auto n = static_cast<lua_Integer>(lua_rawlen(L,idx));
	size_t count = 0;
	bool seq = n > 0;
	lua_pushnil(L);
	while(lua_next(L,idx))
	{
		++count;
		if(lua_type(L,-2) == LUA_TSTRING)
			seq = false;
		else if(!(lua_isinteger(L,-2) && lua_tointeger(L,-2) >= 1 && lua_tointeger(L,-2) <= n))
		{
			lua_pop(L,2);
			why = "a table has a key that isn't a string or a list index";
			return false;
		}
		lua_pop(L,1);
	}
	if(seq && static_cast<lua_Integer>(count) != n)
	{
		why = "a table mixes a list and named members";
		return false;
	}
	if(seq)
	{
		out = Json::Value(Json::arrayValue);
		for(lua_Integer i = 1; i <= n; ++i)
		{
			lua_rawgeti(L,idx,i);
			Json::Value v;
			const bool ok = LuaToJson(L,-1,v,why,maxDepth-1);
			lua_pop(L,1);
			if(!ok)
				return false;
			out.append(v);
		}
		return true;
	}
	out = Json::Value(Json::objectValue);
	lua_pushnil(L);
	while(lua_next(L,idx))
	{
		if(lua_type(L,-2) != LUA_TSTRING)
		{
			lua_pop(L,2);
			why = "a table mixes a list and named members";
			return false;
		}
		const std::string k = lua_tostring(L,-2);
		Json::Value v;
		const bool ok = LuaToJson(L,-1,v,why,maxDepth-1);
		if(!ok)
		{
			lua_pop(L,2);
			return false;
		}
		out[k] = v;
		lua_pop(L,1);
	}
	return true;
}

Json::Value JSONFromTable(lua_State* const L, int idx, lua_Integer maxDepth)
{
	if(idx < 0)
		idx = lua_gettop(L) + (idx+1);

	if(!lua_istable(L,idx))
		return Json::Value::nullSingleton();

	//store both keys and values until we know if the table is an array
	std::vector<std::string> keys;
	std::vector<Json::Value> vals;
	bool isArr = false;
	lua_Integer arr_idx = 1;
	// push nil for lua_next to indicate it needs to pick the first key
	lua_pushnil(L);
	while (lua_next(L, idx) != 0)
	{
		isArr = ((isArr || arr_idx == 1) && lua_isinteger(L,-2) && lua_tointeger(L,-2) == arr_idx);
		keys.push_back(JSONFromLua(L,-2,true,maxDepth).asString());
		vals.push_back(JSONFromLua(L,-1,false,maxDepth));
		lua_pop(L,1);
		arr_idx++;
	}

	if(isArr)
	{
		Json::Value JSON(Json::arrayValue);
		for(Json::ArrayIndex n=0; n<vals.size(); n++)
			JSON[n] = vals[n];
		return JSON;
	}
	Json::Value JSON(Json::objectValue);
	size_t i=0;
	for(const auto& k : keys)
		JSON[k] = vals[i++];
	return JSON;
}

std::string ToString(const void* ptr)
{
	std::ostringstream oss;
	oss<<ptr;
	return oss.str();
}

Json::Value JSONFromLua(lua_State* const L, int idx, bool asKey, lua_Integer maxDepth)
{
	if(idx < 0)
		idx = lua_gettop(L) + (idx+1);

	//using a switch statement on lua_type()
	//	avoids accounting for lua_istype() conversion semantics (lua type coersion)
	//	especially important because this is called within lua_next (get's confused if lua_tostring converts something)
	switch(lua_type(L,idx))
	{
		case LUA_TNIL:
			return "LUA_TNIL";
		case LUA_TBOOLEAN:
			return static_cast<bool>(lua_toboolean(L,idx));
		case LUA_TNUMBER:
		{
			if(lua_isinteger(L,idx))
				return Json::Int64(lua_tointeger(L,idx));
			return lua_tonumber(L,idx);
		}
		case LUA_TSTRING:
		{
			auto s = lua_tostring(L,idx);
			if(strcmp(s,"Json::nullValue") == 0)
				return Json::Value::nullSingleton();
			return s;
		}
		case LUA_TTABLE:
		{
			if(asKey)
				return "LUA_TTABLE_"+ToString(lua_topointer(L,idx));
			if(maxDepth <= 0 || !lua_checkstack(L,2))
				return "ERROR_MAX_DEPTH";
			return JSONFromTable(L,idx,maxDepth-1);
		}
		case LUA_TLIGHTUSERDATA:
			return "LUA_TLIGHTUSERDATA_"+ToString(lua_topointer(L,idx));
		case LUA_TFUNCTION:
			return "LUA_TFUNCTION_"+ToString(lua_topointer(L,idx));
		case LUA_TUSERDATA:
			return "LUA_TUSERDATA_"+ToString(lua_topointer(L,idx));
		case LUA_TTHREAD:
			return "LUA_TTHREAD_"+ToString(lua_topointer(L,idx));
		default:
			return "LUA_UNKNOWN_TYPE";
	}
}

// Helper to repeatedly call a coroutine,
//  using the return/yield value as number of ms before calling again
//  the loop stops on a negative return or asio error (cancelled timer)
inline void CoroutineLoop(lua_State* const L,
	const std::string& Name,
	const std::string& LogName,
	const int LuaCRref,
	std::shared_ptr<asio::steady_timer> pTimer,
	std::shared_ptr<odc::strand_t> pSyncStrand)
{
	//get coroutine from the registry back on stack
	lua_rawgeti(L, LUA_REGISTRYINDEX, LuaCRref);

	//and call it
	const int argc = 0; const int retc = 1;
	auto ret = lua_pcall(L,argc,retc,0);
	if(ret == LUA_OK)
	{
		if(lua_isinteger(L,-1))
		{
			auto ms = lua_tointeger(L,-1);
			lua_pop(L,retc);
			if(ms >= 0)
			{
				pTimer->expires_from_now(std::chrono::milliseconds(ms));
				pTimer->async_wait(pSyncStrand->wrap([=](asio::error_code err)
					{
						if(!err)
							CoroutineLoop(L,Name,LogName,LuaCRref,pTimer,pSyncStrand);
					}));
				return;
			}
		}
		else
			lua_pop(L,retc);
	}
	else
	{
		std::string call_err = lua_tostring(L, -1);
		if(auto log = odc::spdlog_get(LogName))
			log->error("{}: Error calling lua coroutine: {}",Name,call_err);
		lua_pop(L,1);
	}
	//release the reference to the callback
	luaL_unref(L, LUA_REGISTRYINDEX, LuaCRref);
}

static odc::DateTimeOptions LuaDateTimeOptions(lua_State* L, int index)
{
	if(index == 2 && !lua_isnoneornil(L,3))
		throw std::runtime_error("Conflicting datetime options");

	odc::DateTimeOptions options;
	auto field = [&](const char* key)
			 {
				 lua_getfield(L,index,key);
				 if(lua_isnil(L,-1))
				 {
					 lua_pop(L,1);
					 return std::string{};
				 }

				 if(lua_type(L,-1) != LUA_TSTRING)
					 throw std::runtime_error(std::string("Invalid datetime option: ")+key);
				 std::string value(lua_tostring(L,-1));
				 lua_pop(L,1);
				 return value;
			 };

	options.zone = field("zone");
	options.format = field("format");

	const auto style = field("style");
	if(style == "legacy")
		options.style = odc::DateTimeFormatStyle::Legacy;
	else if(!style.empty() && style != "chrono")
		throw std::runtime_error("Invalid datetime style");

	const auto ambiguous = field("ambiguous");
	if(ambiguous == "earliest")
		options.ambiguous = odc::AmbiguousTimePolicy::Earliest;
	else if(ambiguous == "latest")
		options.ambiguous = odc::AmbiguousTimePolicy::Latest;
	else if(!ambiguous.empty() && ambiguous != "reject")
		throw std::runtime_error("Invalid ambiguity policy");

	return options;
}

extern "C" void ExportUtilWrappers(lua_State* const L,
	std::shared_ptr<odc::strand_t> pSyncStrand,
	std::shared_ptr<void> handler_tracker,
	const std::string& Name,
	const std::string& LogName)
{
	lua_getglobal(L,"odc");

	//Decode JSON
	//	We can already push JSON to the Lua stack for passing config
	//	So we might as well expose the jsoncpp parser too
	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(!lua_isstring(L,1))
			{
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: DecodeJSON() called by lua; Argument not string.",name);
				lua_pushnil(L);
				return 1;
			}
			std::istringstream json_ss(lua_tostring(L,1));
			Json::CharReaderBuilder JSONReader;
			std::string err_str;
			Json::Value JSON;
			bool parse_success = false;
			try
			{
				parse_success = Json::parseFromStream(JSONReader,json_ss, &JSON, &err_str);
			}
			catch(const std::exception& e) //eg. nesting exceeds stackLimit
			{
				err_str = e.what();
			}
			if (!parse_success)
			{
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: Failed to parse JSON: '{}'.",name,err_str);
				lua_pushnil(L);
				return 1;
			}
			// Each nested object can need a table and a key on the Lua stack.
			if(!lua_checkstack(L,2 * (JSONReader["stackLimit"].asInt()+1)))
			{
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: DecodeJSON() could not reserve Lua stack space.",name);
				lua_pushnil(L);
				return 1;
			}
			PushJSON(L,JSON);
			return 1;
		},2);
	lua_setfield(L,-2,"DecodeJSON");

	//EncodeJSON - wouldn't be nice to provide decode without encode
	lua_pushcfunction(L, [](lua_State* const L) -> int
		{
			auto maxDepth = lua_isinteger(L,2) && lua_tointeger(L,2) >= 0 ? lua_tointeger(L,2) : JSON_DEFAULT_MAX_DEPTH;
			auto json = JSONFromLua(L,1,false,maxDepth);

			Json::StreamWriterBuilder wbuilder;
			lua_getglobal(L,"PrettyPrintJSON");
			wbuilder["indentation"] = (lua_isboolean(L,-1) && lua_toboolean(L,-1)) ? "\t" : "";

			lua_pushstring(L,Json::writeString(wbuilder,json).c_str());
			return 1;
		});
	lua_setfield(L,-2,"EncodeJSON");

	//Expose msSinceEpoch([datetime, format, UTC]); local time (with automatic DST) is the default.
	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			if(lua_isstring(L,1)) //there's a datetime string to convert
			{
				try
				{
					odc::msSinceEpoch_t result;
					if(lua_istable(L,2) || lua_istable(L,3))
					{
						auto options = LuaDateTimeOptions(L,lua_istable(L,2) ? 2 : 3);
						if(lua_istable(L,3) && lua_isstring(L,2))
						{
							if(!options.format.empty())
								throw std::runtime_error("Conflicting datetime formats");
							options.format = lua_tostring(L,2);
						}

						result = odc::datetime_to_since_epoch(lua_tostring(L,1),options);
					}
					else
					{
						const bool UTC = lua_isboolean(L,3) && lua_toboolean(L,3);
						const std::string format = lua_isstring(L,2) ? lua_tostring(L,2) : "%Y-%m-%d %H:%M:%S.%e";
						result = odc::datetime_to_since_epoch(lua_tostring(L,1),format,UTC);
					}

					if(result > static_cast<odc::msSinceEpoch_t>(std::numeric_limits<lua_Integer>::max()))
						throw std::out_of_range("Timestamp exceeds Lua integer range");
					lua_pushinteger(L,static_cast<lua_Integer>(result));
					return 1;
				}
				catch(const std::exception& e)
				{
					std::string name(lua_tostring(L, lua_upvalueindex(1)));
					std::string logname(lua_tostring(L, lua_upvalueindex(2)));
					if(auto log = odc::spdlog_get(logname))
						log->error("{}: msSinceEpoch() called from lua; Exception: '{}'.",name,e.what());
					lua_pushnil(L);
					return 1;
				}
			}
			lua_pushinteger(L, odc::msSinceEpoch());
			return 1; //number of lua ret vals pushed onto the stack
		},2);
	lua_setfield(L,-2,"msSinceEpoch");

	//DateTime string conversion: msSinceEpochToDateTime(ms[, format, UTC]).
	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(!lua_isinteger(L,1))
			{
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: msSinceEpochToDateTime() called from lua; Argument not integer.",name);
				lua_pushnil(L);
				return 1;
			}
			try
			{
				if(lua_tointeger(L,1) < 0)
					throw std::out_of_range("Negative timestamp");

				std::string result;
				if(lua_istable(L,2) || lua_istable(L,3))
				{
					auto options = LuaDateTimeOptions(L,lua_istable(L,2) ? 2 : 3);
					if(lua_istable(L,3) && lua_isstring(L,2))
					{
						if(!options.format.empty())
							throw std::runtime_error("Conflicting datetime formats");
						options.format = lua_tostring(L,2);
					}

					result = odc::since_epoch_to_datetime(lua_tointeger(L,1),options);
				}
				else
				{
					const bool UTC = lua_isboolean(L,3) && lua_toboolean(L,3);
					const std::string format = lua_isstring(L,2) ? lua_tostring(L,2) : "%Y-%m-%d %H:%M:%S.%e";
					result = odc::since_epoch_to_datetime(lua_tointeger(L,1),format,UTC);
				}

				lua_pushstring(L,result.c_str());
			}
			catch(const std::exception& e)
			{
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: msSinceEpochToDateTime() called from lua; Exception '{}'.",name,e.what());
				lua_pushnil(L);
			}
			return 1; //number of lua ret vals pushed onto the stack
		},2);
	lua_setfield(L,-2,"msSinceEpochToDateTime");

	//GetPath
	static auto path_from_args = [](lua_State* const L) -> auto
					     {
						     int idx = 1;
						     std::filesystem::path result;
						     while(lua_isstring(L,idx))
							     result /= std::filesystem::path(lua_tostring(L,idx++));
						     return result;
					     };
	lua_newtable(L);
	{
		//WorkingDir
		lua_pushcfunction(L, [](lua_State* const L) -> int
			{
				auto result = std::filesystem::canonical(std::filesystem::current_path())/path_from_args(L);
				lua_pushstring(L, result.string().c_str());
				return 1;
			});
		lua_setfield(L,-2,"WorkingDir");

		//LibraryDir
		lua_pushcfunction(L, [](lua_State* const L) -> int
			{
				auto result = std::filesystem::canonical(whereami::getModulePath().dirname())/path_from_args(L);
				lua_pushstring(L, result.string().c_str());
				return 1;
			});
		lua_setfield(L,-2,"LibraryDir");

		//ExecutableDir
		lua_pushcfunction(L, [](lua_State* const L) -> int
			{
				auto result = std::filesystem::canonical(whereami::getExecutablePath().dirname())/path_from_args(L);
				lua_pushstring(L, result.string().c_str());
				return 1;
			});
		lua_setfield(L,-2,"ExecutableDir");

		//ScriptDir
		lua_pushstring(L,Name.c_str());
		lua_pushstring(L,LogName.c_str());
		lua_pushcclosure(L, [](lua_State* const L) -> int
			{
				std::string name(lua_tostring(L, lua_upvalueindex(1)));
				std::string logname(lua_tostring(L, lua_upvalueindex(2)));

				//populate info for the stack-frame 1 down (our caller)
				lua_Debug ar;
				lua_getstack(L,1,&ar);
				lua_getinfo(L,"S",&ar);
				if(ar.source[0] == '@')
				{
					try
					{

						auto result = std::filesystem::canonical(std::string(ar.source).substr(1)).parent_path()/path_from_args(L);
						lua_pushstring(L, result.string().c_str());
						return 1;
					}
					catch(const std::exception& e)
					{
						if(auto log = odc::spdlog_get(logname))
							log->error("{}: GetPath.ScriptDir() called from lua; Exception '{}'.",name,e.what());
					}
				}
				else
				{
					if(auto log = odc::spdlog_get(logname))
						log->error("{}: GetPath.ScriptDir() called from lua without source file.",name);
				}
				lua_pushnil(L);
				return 1;
			},2);
		lua_setfield(L,-2,"ScriptDir");
	}
	lua_setfield(L,-2,"GetPath");

	//String2Hex
	lua_pushcfunction(L, [](lua_State* const L) -> int
		{
			size_t len;
			auto buf = lua_tolstring(L,-1,&len);
			lua_pushstring(L,odc::buf2hex((uint8_t*)buf,len).c_str());
			return 1;
		});
	lua_setfield(L,-2,"String2Hex");

	//Hex2String
	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			auto hex = lua_tostring(L,-1);
			try
			{
				auto buf = odc::hex2buf(hex);
				lua_pushlstring(L,(char*)buf.data(),buf.size());
				return 1;
			}
			catch(const std::exception& e)
			{
				std::string name(lua_tostring(L, lua_upvalueindex(1)));
				std::string logname(lua_tostring(L, lua_upvalueindex(2)));
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: Hex2String() called from lua; Exception '{}'.",name,e.what());
				lua_pushnil(L);
				return 1;
			}
		},2);
	lua_setfield(L,-2,"Hex2String");


	//msTimerCallback() to get a callback after x ms
	//Two weak_ptr user data objects, plus two strings, makes 4 upvalues
	auto p = lua_newuserdatauv(L,sizeof(std::weak_ptr<void>),0);
	new(p) std::weak_ptr<void>(pSyncStrand);
	luaL_getmetatable(L, "std_weak_ptr_void");
	lua_setmetatable(L, -2);

	p = lua_newuserdatauv(L,sizeof(std::weak_ptr<void>),0);
	new(p) std::weak_ptr<void>(handler_tracker);
	luaL_getmetatable(L, "std_weak_ptr_void");
	lua_setmetatable(L, -2);

	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, ([](lua_State* const L) -> int
				   {
					   auto ppSync = static_cast<std::weak_ptr<void>*>(lua_touserdata(L, lua_upvalueindex(1)));
					   auto sync = std::static_pointer_cast<odc::strand_t>(ppSync->lock());
					   auto ppTracker = static_cast<std::weak_ptr<void>*>(lua_touserdata(L, lua_upvalueindex(2)));
					   auto tracker = ppTracker->lock();
					   std::string name(lua_tostring(L, lua_upvalueindex(3)));
					   std::string logname(lua_tostring(L, lua_upvalueindex(4)));

					   if(!tracker || !sync)
					   {
						   std::string msg("Something is terribly wrong. The Lua sync strand or the handler_tracker has been destroyed, while Lua is executing!");
						   if(auto log = odc::spdlog_get(logname))
							   log->error("{}: {}",name,msg);
						   throw std::runtime_error(msg);
					   }

					   if(lua_gettop(L) != 2 || !lua_isinteger(L,1) || !lua_isfunction(L,2))
					   {
						   if(auto log = odc::spdlog_get(logname))
							   log->error("{}: msTimerCallback() expects integer(ms) and function as parameters",name);
						   lua_pushnil(L);
						   return 1;
					   }
					   auto timer_ms = lua_tointeger(L,1);
					   auto LuaCBref = luaL_ref(L, LUA_REGISTRYINDEX);

					   std::shared_ptr<asio::steady_timer> pTimer = odc::asio_service::Get()->make_steady_timer();
					   pTimer->expires_from_now(std::chrono::milliseconds(timer_ms));
					   pTimer->async_wait(sync->wrap([L,tracker,name,logname,LuaCBref,pTimer](asio::error_code err)
						   {
							   //get callback from the registry back on stack
							   lua_rawgeti(L, LUA_REGISTRYINDEX, LuaCBref);
							   lua_pushstring(L,err.message().c_str());

							   //now call
							   const int argc = 1; const int retc = 0;
							   auto ret = lua_pcall(L,argc,retc,0);
							   if(ret != LUA_OK)
							   {
								   std::string call_err = lua_tostring(L, -1);
								   if(auto log = odc::spdlog_get(logname))
									   log->error("{}: Error calling timer lua callback: {}",name,call_err);
								   lua_pop(L,1);
							   }
							   //release the reference to the callback
							   luaL_unref(L, LUA_REGISTRYINDEX, LuaCBref);
						   }));
					   //return a cancel function
					   auto p = lua_newuserdatauv(L,sizeof(std::weak_ptr<void>),0);
					   new(p) std::weak_ptr<void>(pTimer);
					   luaL_getmetatable(L, "std_weak_ptr_void");
					   lua_setmetatable(L, -2);
					   lua_pushcclosure(L, [](lua_State* const L) -> int
						   {
							   auto ppTimer = static_cast<std::weak_ptr<void>*>(lua_touserdata(L, lua_upvalueindex(1)));
							   auto pTimer = std::static_pointer_cast<asio::steady_timer>(ppTimer->lock());
							   if(pTimer) pTimer->cancel();
							   return 0;
						   },1);
					   return 1;
				   }),4);
	lua_setfield(L,-2,"msTimerCallback");

	//msCoroutineLoop() to run a coroutine in a timer loop
	//One weak_ptr user data object, plus two strings, makes 3 upvalues
	auto pUD = lua_newuserdatauv(L,sizeof(std::weak_ptr<void>),0);
	new(pUD) std::weak_ptr<void>(pSyncStrand);
	luaL_getmetatable(L, "std_weak_ptr_void");
	lua_setmetatable(L, -2);

	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, ([](lua_State* const L) -> int
				   {
					   auto ppSync = static_cast<std::weak_ptr<void>*>(lua_touserdata(L, lua_upvalueindex(1)));
					   auto sync = std::static_pointer_cast<odc::strand_t>(ppSync->lock());
					   std::string name(lua_tostring(L, lua_upvalueindex(2)));
					   std::string logname(lua_tostring(L, lua_upvalueindex(3)));

					   if(!sync)
					   {
						   std::string msg("Something is terribly wrong. The Lua sync strand has been destroyed, while Lua is executing!");
						   if(auto log = odc::spdlog_get(logname))
							   log->error("{}: {}",name,msg);
						   throw std::runtime_error(msg);
					   }

					   if(lua_gettop(L) != 1 || !lua_isfunction(L,1))
					   {
						   if(auto log = odc::spdlog_get(logname))
							   log->error("{}: msCoroutineLoop() expects a single function/coroutine (that returns/yields ms to wait before re-calling/resuming)",name);
						   lua_pushnil(L);
						   return 1;
					   }
					   auto LuaCRref = luaL_ref(L, LUA_REGISTRYINDEX);

					   //TODO: work out if it's cheaper to store the logging names in the Lua registry,
					   //  instead of repeatedly capturing them in the timer handlers
					   std::shared_ptr<asio::steady_timer> pTimer = odc::asio_service::Get()->make_steady_timer();
					   sync->post([=]()
						   {
							   CoroutineLoop(L,name,logname,LuaCRref,pTimer,sync);
						   });

					   //return a cancel function
					   auto p = lua_newuserdatauv(L,sizeof(std::weak_ptr<void>),0);
					   new(p) std::weak_ptr<void>(pTimer);
					   luaL_getmetatable(L, "std_weak_ptr_void");
					   lua_setmetatable(L, -2);
					   lua_pushcclosure(L, [](lua_State* const L) -> int
						   {
							   auto ppTimer = static_cast<std::weak_ptr<void>*>(lua_touserdata(L, lua_upvalueindex(1)));
							   auto pTimer = std::static_pointer_cast<asio::steady_timer>(ppTimer->lock());
							   if(pTimer) pTimer->cancel();
							   return 0;
						   },1);
					   return 1;
				   }),3);
	lua_setfield(L,-2,"msCoroutineLoop");

	//SpawnDetached
	lua_pushstring(L,Name.c_str());
	lua_pushstring(L,LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string err_msg;
			int idx = 1;
			if(lua_isstring(L,idx))
			{
				std::string cmd = lua_tostring(L,idx++);
				std::vector<std::string> args;
				while(lua_isstring(L,idx))
					args.push_back(lua_tostring(L,idx++));
				try
				{
					lua_pushinteger(L,spawn_detached(cmd,args));
					return 1;
				}
				catch(const std::exception& e)
				{
					err_msg = e.what();
				}
			}
			else
				err_msg = "No command string provided.";

			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(auto log = odc::spdlog_get(logname))
				log->error("{}: SpawnDetached() called from lua; Exception '{}'.",name,err_msg);
			lua_pushnil(L);
			return 1;
		},2);
	lua_setfield(L,-2,"SpawnDetached");

	//SpawnAttached
	lua_pushstring(L, Name.c_str());
	lua_pushstring(L, LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string err_msg;
			int idx = 1;
			if(lua_isstring(L, idx))
			{
				std::string cmd = lua_tostring(L, idx++);
				std::vector<std::string> args;
				while(lua_isstring(L, idx))
					args.push_back(lua_tostring(L, idx++));
				try
				{
					auto result = spawn_attached(cmd, args);

					// Push pid
					lua_pushinteger(L, result.pid);

					// lua_pushpipe is our custom extension in lua54,
					//   so we don't have to pass FILE* across library boundaries
					lua_pushpipe(L, result.stdin_handle.take(), "w");
					lua_pushpipe(L, result.stdout_handle.take(), "r");
					lua_pushpipe(L, result.stderr_handle.take(), "r");

					return 4; // pid, stdin, stdout, stderr
				}
				catch(const std::exception& e)
				{
					err_msg = e.what();
				}
			}
			else
				err_msg = "No command string provided.";

			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(auto log = odc::spdlog_get(logname))
				log->error("{}: SpawnAttached() called from lua; Exception '{}'.", name, err_msg);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushnil(L);
			return 4;
		}, 2);
	lua_setfield(L, -2, "SpawnAttached");

	// Lua binding for KillPid
	// KillPid(pid, [signal]) - send signal to process (default: 0 to check if alive)
	// Returns: true on success, false on fail
	lua_pushstring(L, Name.c_str());
	lua_pushstring(L, LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string err_msg;
			if(lua_isinteger(L, 1))
			{
				int pid = lua_tointeger(L, 1);
				int sig = 0; // Default: check if process exists
				if(lua_isinteger(L, 2))
					sig = lua_tointeger(L, 2);
				try
				{
					spawn_kill(pid, sig);
					lua_pushboolean(L, 1);
					return 1;
				}
				catch(const std::exception& e)
				{
					err_msg = e.what();
				}
			}
			else
			{
				err_msg = "First argument must be a PID (integer)";
			}

			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(auto log = odc::spdlog_get(logname))
				log->error("{}: Kill() called from lua; Error '{}'.", name, err_msg);
			lua_pushboolean(L, 0);
			return 1;
		}, 2);
	lua_setfield(L, -2, "KillPid");

	//KillSignal
	lua_newtable(L);
	struct SigDef { const char* name; int value; };
	const SigDef sigs[] =
	{
		#ifdef SIGSTOP
		{ "SIGSTOP", SIGSTOP },
		#endif
		#ifdef SIGCONT
		{ "SIGCONT", SIGCONT },
		#endif
		#ifdef SIGKILL
		{ "SIGKILL", SIGKILL },
		#endif
		#ifdef SIGQUIT
		{ "SIGQUIT", SIGQUIT },
		#endif
		#ifdef SIGHUP
		{ "SIGHUP", SIGHUP },
		#endif
		{ "SIGINT",  SIGINT  },
		{ "SIGABRT", SIGABRT },
		{ "SIGTERM", SIGTERM },
		{ "SIGEXIT", 0 },
	};

	for (const auto& s : sigs)
	{
		lua_pushstring(L, s.name);
		lua_pushinteger(L, s.value);
		lua_settable(L, -3);
	}
	lua_setfield(L, -2, "Kill");

	// Lua binding for WaitPid
	// WaitPid(pid, [nohang]) - wait for process to exit
	// If nohang is true, returns immediately if child hasn't exited
	// Returns on success: true, exit_code
	// Returns if not exited yet (with nohang): false, nil
	// Returns on error: nil, nil
	lua_pushstring(L, Name.c_str());
	lua_pushstring(L, LogName.c_str());
	lua_pushcclosure(L, [](lua_State* const L) -> int
		{
			std::string err_msg;
			if(lua_isinteger(L, 1))
			{
				int pid = lua_tointeger(L, 1);
				bool nohang = 0; // Default: wait
				if(lua_isboolean(L, 2))
					nohang = lua_toboolean(L, 2);
				try
				{
					auto [exited,status] = spawn_wait(pid,nohang);
					lua_pushboolean(L,exited);
					if(exited)
						lua_pushinteger(L,status);
					else
						lua_pushnil(L);
					return 2;
				}
				catch(const std::exception& e)
				{
					err_msg = e.what();
				}
			}
			else
			{
				err_msg = "First argument must be a PID (integer)";
			}

			std::string name(lua_tostring(L, lua_upvalueindex(1)));
			std::string logname(lua_tostring(L, lua_upvalueindex(2)));
			if(auto log = odc::spdlog_get(logname))
				log->error("{}: WaitPid() called from lua; Error '{}'.", name, err_msg);
			lua_pushnil(L);
			lua_pushstring(L, err_msg.c_str());
			return 2;
		}, 2);
	lua_setfield(L, -2, "WaitPid");

	lua_pop(L,1); //pop odc global

	// Now hide some unsafe Lua std lib functions

	//io.popen()
	lua_getglobal(L,"io");
	if(lua_istable(L,-1))
	{
		lua_pushstring(L,Name.c_str());
		lua_pushstring(L,LogName.c_str());
		lua_pushcclosure(L, [](lua_State* const L) -> int
			{
				std::string name(lua_tostring(L, lua_upvalueindex(1)));
				std::string logname(lua_tostring(L, lua_upvalueindex(2)));
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: Standard Lua io.popen() is unsafe for use in opendatacon (not threadsafe). Please use odc.SpawnAttached()+odc.WaitPid() instead.", name);
				return 0;
			},2);
		lua_setfield(L,-2,"popen");
	}
	lua_pop(L,1);

	//oe.execute()
	lua_getglobal(L,"os");
	if(lua_istable(L,-1))
	{
		lua_pushstring(L,Name.c_str());
		lua_pushstring(L,LogName.c_str());
		lua_pushcclosure(L, [](lua_State* const L) -> int
			{
				std::string name(lua_tostring(L, lua_upvalueindex(1)));
				std::string logname(lua_tostring(L, lua_upvalueindex(2)));
				if(auto log = odc::spdlog_get(logname))
					log->error("{}: Standard Lua os.execute is unsafe for use in opendatacon (not threadsafe). Please use odc.SpawnAttached()+odc.WaitPid() or odc.SpawnDetached() instead.", name);
				return 0;
			},2);
		lua_setfield(L,-2,"execute");
	}
	lua_pop(L,1);
}

