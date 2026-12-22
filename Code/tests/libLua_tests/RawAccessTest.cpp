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
 * RawAccessTest.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  The raw accessors never run script code, so a script's metamethods can't raise an error across C++ frames.
 */

#include <UtilWrappers.h>
#include <Lua/RawAccess.h>
#include <Lua/Wrappers.h>
#include <catch.hpp>
#include <memory>

#define SUITE(name) "LuaRawAccessTestSuite - " name

namespace
{
const char* const Hostile = "{__index = function() error('boom') end, __newindex = function() error('boom') end}";

struct LuaState
{
	std::unique_ptr<lua_State,decltype(&lua_close)> state{luaL_newstate(),lua_close};

	LuaState()
	{
		REQUIRE(state);
		luaL_openlibs(state.get());
	}
	lua_State* L(){ return state.get(); }
	void Run(const std::string& script)
	{
		const auto status = luaL_dostring(L(),script.c_str());
		INFO((status == LUA_OK ? "" : lua_tostring(L(),-1)));
		REQUIRE(status == LUA_OK);
	}
};
}

TEST_CASE(SUITE("Fields are read and written without metamethods"))
{
	LuaState lua;
	auto L = lua.L();
	lua.Run(std::string("t = setmetatable({a = 1}, ")+Hostile+") return t");
	CHECK(GetFieldRaw(L,-1,"a") == LUA_TNUMBER);
	CHECK(lua_tointeger(L,-1) == 1);
	lua_pop(L,1);
	CHECK(GetFieldRaw(L,-1,"missing") == LUA_TNIL);
	lua_pop(L,1);
	lua_pushinteger(L,7);
	SetFieldRaw(L,-2,"b");
	CHECK(GetFieldRaw(L,-1,"b") == LUA_TNUMBER);
	CHECK(lua_tointeger(L,-1) == 7);
	CHECK(lua_gettop(L) == 2);
}

TEST_CASE(SUITE("A field of something that isn't a table is nil"))
{
	LuaState lua;
	auto L = lua.L();
	lua_pushinteger(L,5);
	CHECK(GetFieldRaw(L,-1,"a") == LUA_TNIL);
	lua_pushstring(L,"text");
	CHECK(GetFieldRaw(L,-1,"len") == LUA_TNIL);
	CHECK(lua_gettop(L) == 4);
}

TEST_CASE(SUITE("Globals are read and written without metamethods"))
{
	LuaState lua;
	auto L = lua.L();
	lua.Run(std::string("present = 1 setmetatable(_G, ")+Hostile+")");
	CHECK(GetGlobalRaw(L,"present") == LUA_TNUMBER);
	lua_pop(L,1);
	CHECK(GetGlobalRaw(L,"missing") == LUA_TNIL);
	lua_pop(L,1);
	lua_pushinteger(L,9);
	SetGlobalRaw(L,"made");
	CHECK(GetGlobalRaw(L,"made") == LUA_TNUMBER);
	CHECK(lua_tointeger(L,-1) == 9);
	lua_pop(L,1);
	CHECK(lua_gettop(L) == 0);
}

TEST_CASE(SUITE("A script's options table with a failing metamethod is just empty"))
{
	LuaState lua;
	auto L = lua.L();
	lua_newtable(L);
	lua_setglobal(L,"odc");
	ExportUtilWrappers(L,nullptr,nullptr,"RawAccessTest","RawAccessTest");
	lua_settop(L,0);
	lua.Run(std::string("return odc.msSinceEpochToDateTime(0, setmetatable({}, ")+Hostile+"))");
	CHECK(lua_type(L,-1) == LUA_TSTRING);
}

TEST_CASE(SUITE("A shared pointer held as an upvalue is released when collected"))
{
	LuaState lua;
	auto L = lua.L();
	ExportMetaTables(L);
	auto owned = std::make_shared<int>(1);
	std::weak_ptr<int> watch = owned;
	{
		auto p = lua_newuserdatauv(L,sizeof(std::shared_ptr<void>),0);
		new(p) std::shared_ptr<void>(owned);
		luaL_getmetatable(L,"std_shared_ptr_void");
		lua_setmetatable(L,-2);
		lua_pushcclosure(L,[](lua_State*) -> int { return 0; },1);
	}
	owned.reset();
	CHECK_FALSE(watch.expired());

	SECTION("stored in a global")
	{
		SetGlobalRaw(L,"held");
		lua_gc(L,LUA_GCCOLLECT,0);
		CHECK_FALSE(watch.expired());
		lua_pushnil(L);
		SetGlobalRaw(L,"held");
	}
	SECTION("stored in a table field")
	{
		lua_newtable(L);
		lua_insert(L,-2);
		SetFieldRaw(L,-2,"held");
		lua_gc(L,LUA_GCCOLLECT,0);
		CHECK_FALSE(watch.expired());
		lua_pop(L,1);
	}
	lua_settop(L,0);
	lua_gc(L,LUA_GCCOLLECT,0);
	CHECK(watch.expired());
}
