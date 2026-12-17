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
 * LuaConversion.cpp
 *
 *  Conversions written in Lua: a script calls odc.register_conversion{Name=, Compile=, Write=, Read=}.
 *  A conversion is pure: each thread that runs one has its own Lua state, loaded from the script when it's first needed.
 *
 *  Author: Neil Stephens
 */

#include <Lua/Wrappers.h>
#include "LuaHelpers.h"
#include <Lua/DynamicSymbols.h>
#include <opendatacon/FieldModel.h>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace
{

void PushJson(lua_State* L, const Json::Value& j)
{
	switch(j.type())
	{
		case Json::nullValue: lua_pushnil(L); break;
		case Json::booleanValue: lua_pushboolean(L, j.asBool()); break;
		case Json::intValue: lua_pushinteger(L, static_cast<lua_Integer>(j.asInt64())); break;
		case Json::uintValue:
			//(a number that doesn't fit in a Lua integer is a float, not a negative integer)
			if(j.asUInt64() > static_cast<uint64_t>(std::numeric_limits<lua_Integer>::max()))
				lua_pushnumber(L, j.asDouble());
			else
				lua_pushinteger(L, static_cast<lua_Integer>(j.asUInt64()));
			break;
		case Json::realValue: lua_pushnumber(L, j.asDouble()); break;
		case Json::stringValue:
		{
			const auto& text = j.asString();
			lua_pushlstring(L, text.data(), text.size());
			break;
		}
		case Json::arrayValue:
			lua_createtable(L, static_cast<int>(j.size()), 0);
			for(Json::ArrayIndex i = 0; i < j.size(); ++i)
			{
				PushJson(L, j[i]);
				lua_rawseti(L, -2, i+1);
			}
			break;
		case Json::objectValue:
			lua_createtable(L, 0, static_cast<int>(j.size()));
			for(const auto& name : j.getMemberNames())
			{
				PushJson(L, j[name]);
				lua_setfield(L, -2, name.c_str());
			}
			break;
	}
}

void PushValue(lua_State* L, const odc::Value& v)
{
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				lua_pushnil(L);
			else if constexpr (std::is_same_v<T,bool>)
				lua_pushboolean(L, x);
			else if constexpr (std::is_same_v<T,int64_t> || std::is_same_v<T,uint64_t>)
				lua_pushinteger(L, static_cast<lua_Integer>(x));
			else if constexpr (std::is_same_v<T,double> || std::is_same_v<T,float>)
				lua_pushnumber(L, static_cast<lua_Number>(x));
			else if constexpr (std::is_same_v<T,std::string>)
				lua_pushlstring(L, x.data(), x.size());
			else if constexpr (std::is_same_v<T,odc::Bytes>)
				lua_pushlstring(L, reinterpret_cast<const char*>(x.data()), x.size());
			else if constexpr (std::is_same_v<T,odc::TimeValue>)
				lua_pushinteger(L, static_cast<lua_Integer>(x.Ms));
			else //enumerated values are text
			{
				const auto text = odc::ValueToText(odc::Value(x), {});
				lua_pushlstring(L, text.data(), text.size());
			}
		}, v);
}

bool ToValue(lua_State* L, int idx, odc::Value& out)
{
	switch(lua_type(L, idx))
	{
		case LUA_TNIL: out = std::monostate(); return true;
		case LUA_TBOOLEAN: out = lua_toboolean(L, idx) != 0; return true;
		case LUA_TNUMBER:
			if(lua_isinteger(L, idx))
				out = static_cast<int64_t>(lua_tointeger(L, idx));
			else
				out = static_cast<double>(lua_tonumber(L, idx));
			return true;
		case LUA_TSTRING:
		{
			size_t len;
			auto s = lua_tolstring(L, idx, &len);
			out = std::string(s, len);
			return true;
		}
	}
	return false;
}

//A script, and a Lua state for each thread that runs a conversion from it
class ConversionScript: public std::enable_shared_from_this<ConversionScript>
{
public:
	ConversionScript(std::string name, std::string content): Name(std::move(name)), Content(std::move(content)), Id(++NextId) {}
	~ConversionScript()
	{
		//each thread closes its Lua state for this script when it next runs any script
		std::scoped_lock lck(DeadMutex);
		DeadScripts.push_back(Id);
		DeadScriptCount = DeadScripts.size();
	}

	//The keys of the compiled conversions that are gone, from the nth. Each thread takes their states out of its Lua state when it next uses this script.
	void Forget(uint64_t key)
	{
		std::scoped_lock lck(DeadMutex);
		DeadKeys.push_back(key);
		DeadKeyCount = DeadKeys.size();
	}
	std::vector<uint64_t> TakeDeadKeys(size_t& from) const
	{
		std::scoped_lock lck(DeadMutex);
		std::vector<uint64_t> keys(DeadKeys.begin() + from, DeadKeys.end());
		from = DeadKeys.size();
		return keys;
	}
	std::atomic<size_t> DeadKeyCount {0};

	//Throws if the script is bad. Returns the names it registers.
	std::vector<std::string> Load()
	{
		auto& ts = ThreadState();
		std::vector<std::string> names;
		lua_getglobal(ts.L, "__odc_conversions");
		lua_pushnil(ts.L);
		while(lua_next(ts.L, -2))
		{
			names.push_back(lua_tostring(ts.L, -2));
			lua_pop(ts.L, 1);
		}
		lua_pop(ts.L, 1);
		return names;
	}

	struct Thread
	{
		lua_State* L = nullptr;
		size_t SweptKeys = 0;
		~Thread()
		{
			if(L)
				lua_close(L);
		}
	};

	//The Lua state for this thread, with the script loaded
	Thread& ThreadState()
	{
		thread_local std::unordered_map<uint64_t,std::unique_ptr<Thread>> states;
		thread_local size_t swept_scripts = 0;
		if(DeadScriptCount != swept_scripts)
		{
			std::scoped_lock lck(DeadMutex);
			for(; swept_scripts < DeadScripts.size(); ++swept_scripts)
				states.erase(DeadScripts[swept_scripts]);
		}
		auto& ts = states[Id];
		if(!ts)
		{
			ts = std::make_unique<Thread>();
			ts->L = luaL_newstate();
			if(!ts->L)
				throw std::runtime_error(Name + ": Failed to create a Lua state");
			auto L = ts->L;
			luaL_openlibs(L);
			lua_newtable(L);
			lua_setglobal(L, "__odc_conversions");
			lua_newtable(L);
			lua_pushcfunction(L, [](lua_State* L) -> int
				{
					luaL_checktype(L, 1, LUA_TTABLE);
					lua_getfield(L, 1, "Name");
					//(a string: a number would be converted when the names are listed, which breaks the traversal)
					if(lua_type(L, -1) != LUA_TSTRING)
						return luaL_error(L, "register_conversion needs a Name, which is a string");
					lua_getfield(L, 1, "Write");
					if(!lua_isfunction(L, -1))
						return luaL_error(L, "register_conversion needs a Write function");
					lua_pop(L, 1);
					lua_getglobal(L, "__odc_conversions");
					lua_pushvalue(L, -2);
					lua_pushvalue(L, 1);
					lua_settable(L, -3);
					return 0;
				});
			lua_setfield(L, -2, "register_conversion");
			lua_setglobal(L, "odc");
			if(luaL_loadbufferx(L, Content.data(), Content.size(), Name.c_str(), nullptr) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK)
			{
				std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error";
				states.erase(Id);
				throw std::runtime_error(Name + ": Failed to load the script: " + err);
			}
		}
		return *ts;
	}

	const std::string Name;
	const std::string Content;
	const uint64_t Id;
private:
	static inline std::atomic<uint64_t> NextId {0};
	static inline std::mutex DeadMutex;
	static inline std::vector<uint64_t> DeadScripts;
	static inline std::atomic<size_t> DeadScriptCount {0};
	std::vector<uint64_t> DeadKeys;
};

class LuaCompiledConversion: public odc::ICompiledConversion
{
public:
	LuaCompiledConversion(std::shared_ptr<ConversionScript> script, std::string name, std::string options_text):
		Script(std::move(script)), ConvName(std::move(name)), Options(std::move(options_text)), Key(++NextKey)
	{}
	~LuaCompiledConversion() override { Script->Forget(Key); }

	//compiles on this thread, so a script or options error is found when the config loads
	bool Check(std::string& error) const
	{
		lua_State* L = nullptr;
		int top = 0;
		try
		{
			L = Script->ThreadState().L;
			top = lua_gettop(L);
			State();
			//(State() leaves the state on the stack)
			lua_settop(L, top);
			return true;
		}
		catch(const std::exception& e)
		{
			if(L)
				lua_settop(L, top);
			error = e.what();
			return false;
		}
	}

	odc::ConvResult Write(const odc::Value& in, odc::Value& out) const override { return Call("Write", in, out); }
	odc::ConvResult Read(const odc::Value& in, odc::Value& out) const override { return Call("Read", in, out); }

private:
	std::shared_ptr<ConversionScript> Script;
	std::string ConvName;
	std::string Options;
	uint64_t Key;
	static inline std::atomic<uint64_t> NextKey {0};

	//Leaves the conversion's table on the stack, and the state that Compile() made (loading it into this thread first if need be)
	lua_State* Push(const char* function) const
	{
		auto& ts = Script->ThreadState();
		auto L = ts.L;
		lua_getglobal(L, "__odc_conversions");
		lua_getfield(L, -1, ConvName.c_str());
		lua_remove(L, -2);
		lua_getfield(L, -1, function);
		lua_remove(L, -2);
		return L;
	}

	int State() const
	{
		auto& ts = Script->ThreadState();
		auto L = ts.L;
		//the states of conversions that are gone (from a reload) aren't kept
		if(Script->DeadKeyCount != ts.SweptKeys)
			for(const auto key : Script->TakeDeadKeys(ts.SweptKeys))
			{
				lua_getglobal(L, "__odc_states");
				if(lua_istable(L, -1))
				{
					lua_pushnil(L);
					lua_rawseti(L, -2, static_cast<lua_Integer>(key));
				}
				lua_pop(L, 1);
			}
		lua_getglobal(L, "__odc_states");
		if(lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setglobal(L, "__odc_states");
		}
		lua_rawgeti(L, -1, static_cast<lua_Integer>(Key));
		if(lua_isnil(L, -1))
		{
			lua_pop(L, 1);
			//Compile(options): the state, or nil and the reason. A conversion without Compile has no state.
			lua_getglobal(L, "__odc_conversions");
			lua_getfield(L, -1, ConvName.c_str());
			lua_remove(L, -2);
			lua_getfield(L, -1, "Compile");
			lua_remove(L, -2);
			if(lua_isfunction(L, -1))
			{
				Json::Value json;
				Json::CharReaderBuilder builder;
				std::string errs;
				std::istringstream ss(Options);
				Json::parseFromStream(builder, ss, &json, &errs);
				PushJson(L, json);
				if(lua_pcall(L, 1, 2, 0) != LUA_OK)
				{
					std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error";
					lua_pop(L, 2);
					throw std::runtime_error(err);
				}
				if(lua_isnil(L, -2))
				{
					std::string err = lua_isstring(L, -1) ? lua_tostring(L, -1) : "Compile() failed";
					lua_pop(L, 3);
					throw std::runtime_error(err);
				}
				lua_pop(L, 1);
			}
			else
			{
				lua_pop(L, 1);
				lua_pushboolean(L, 1);
			}
			lua_pushvalue(L, -1);
			lua_rawseti(L, -3, static_cast<lua_Integer>(Key));
		}
		lua_remove(L, -2); //the states table
		return lua_gettop(L);
	}

	odc::ConvResult Call(const char* function, const odc::Value& in, odc::Value& out) const
	{
		lua_State* L = nullptr;
		int top = 0;
		try
		{
			//(this loads the script, the first time on a thread, which can throw)
			L = Script->ThreadState().L;
			top = lua_gettop(L);
			State();
			Push(function);
			if(lua_isnil(L, -1))
			{
				lua_settop(L, top);
				return odc::ConvResult::Fail("The conversion " + ConvName + " has no " + function + " function");
			}
			lua_pushvalue(L, -2);
			PushValue(L, in);
			if(lua_pcall(L, 2, 3, 0) != LUA_OK)
			{
				auto result = odc::ConvResult::Fail(lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error");
				lua_settop(L, top);
				return result;
			}
			odc::ConvResult result;
			if(lua_isnil(L, -3) && lua_isstring(L, -2))
				result = lua_toboolean(L, -1) ? odc::ConvResult::Range(lua_tostring(L, -2)) : odc::ConvResult::Fail(lua_tostring(L, -2));
			else if(!ToValue(L, -3, out))
				result = odc::ConvResult::Fail("The conversion " + ConvName + " returned a " + luaL_typename(L, -3) + ": it has to be a nil, boolean, number or string");
			lua_settop(L, top);
			return result;
		}
		catch(const std::exception& e)
		{
			if(L)
				lua_settop(L, top);
			return odc::ConvResult::Fail(e.what());
		}
	}
};

class LuaConversionType: public odc::IConversionType
{
public:
	LuaConversionType(std::shared_ptr<ConversionScript> script, std::string name): Script(std::move(script)), ConvName(std::move(name)) {}
	std::string Name() const override { return ConvName; }
	std::shared_ptr<const odc::ICompiledConversion> Compile(const odc::ConversionSpec& spec, std::string& error) const override
	{
		auto conversion = std::make_shared<LuaCompiledConversion>(Script, ConvName, Json::writeString(Json::StreamWriterBuilder(), spec.Options));
		if(!conversion->Check(error))
			return nullptr;
		return conversion;
	}
private:
	std::shared_ptr<ConversionScript> Script;
	std::string ConvName;
};

}

//Loads a script that registers conversions. Returns 0, or -1 with the reason in error.
//	(It doesn't throw: MSVC assumes that an extern "C" function doesn't, so a caller's catch can be skipped.)
extern "C" int odc_load_conversion_script(const char* path, char* error, size_t error_size)
{
	try
	{
		std::ifstream f(path, std::ios::binary);
		if(!f)
			throw std::runtime_error(std::string("Can't read the Lua conversion script '") + path + "'");
		std::stringstream ss;
		ss << f.rdbuf();
		auto script = std::make_shared<ConversionScript>(path, ss.str());
		const auto names = script->Load();
		if(names.empty())
			throw std::runtime_error(std::string("The Lua script '") + path + "' doesn't register a conversion");
		for(const auto& name : names)
			odc::ConversionRegistry::Register(std::make_shared<LuaConversionType>(script, name));
		return 0;
	}
	catch(const std::exception& e)
	{
		if(error && error_size)
			snprintf(error, error_size, "%s", e.what());
		return -1;
	}
}
