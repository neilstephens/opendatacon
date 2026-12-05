/*
 * Copyright (c) 2026
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *     http://www.apache.org/licenses/LICENSE-2.0
 */

#include <UtilWrappers.h>
#include <opendatacon/util.h>
#include <catch.hpp>
#include <memory>
#include <string>

#define SUITE(name) "LuaDateTime - " name

namespace
{
struct LuaState
{
	std::unique_ptr<lua_State,decltype(&lua_close)> state{luaL_newstate(),lua_close};

	LuaState()
	{
		REQUIRE(state);
		luaL_openlibs(state.get());
		lua_newtable(state.get());
		lua_setglobal(state.get(),"odc");
		ExportUtilWrappers(state.get(),nullptr,nullptr,"DateTimeTest","DateTimeTest");
		lua_settop(state.get(),0);
	}

	lua_State* Run(const std::string& script)
	{
		auto L = state.get();
		lua_settop(L,0);
		const auto status = luaL_dostring(L,script.c_str());
		INFO((status == LUA_OK ? "" : lua_tostring(L,-1)));
		REQUIRE(status == LUA_OK);
		return L;
	}
};
} // namespace

TEST_CASE(SUITE("Optional UTC selector, default and custom formats"))
{
	LuaState lua;
	const std::string default_format = "%Y-%m-%d %H:%M:%S.%e";
	const std::string custom_format = "%Y/%m/%d %H:%M:%S.%e";

	// Exercise winter and summer. Run this suite with a DST-observing TZ as well as UTC.
	for(const auto& utc_text : {"2026-01-15 12:34:56.123","2026-07-15 12:34:56.987"})
	{
		const auto ms = odc::datetime_to_since_epoch(utc_text,default_format,true);
		const auto ms_str = std::to_string(ms);
		const auto local_text = odc::since_epoch_to_datetime(ms);
		const auto custom_utc = odc::since_epoch_to_datetime(ms,custom_format,true);
		const auto custom_local = odc::since_epoch_to_datetime(ms,custom_format,false);

		for(const auto& args : {"",", nil",", nil, false",", nil, nil",", nil, 'true'",", nil, 1"})
		{
			INFO(args);
			auto L = lua.Run("return odc.msSinceEpochToDateTime("+ms_str+args+")");
			REQUIRE(lua_type(L,-1) == LUA_TSTRING);
			CHECK(std::string(lua_tostring(L,-1)) == local_text);

			L = lua.Run("return odc.msSinceEpoch('"+local_text+"'"+args+")");
			REQUIRE(lua_isinteger(L,-1));
			CHECK(static_cast<odc::msSinceEpoch_t>(lua_tointeger(L,-1)) == ms);
		}

		auto L = lua.Run("return odc.msSinceEpochToDateTime("+ms_str+", nil, true)");
		REQUIRE(lua_type(L,-1) == LUA_TSTRING);
		CHECK(std::string(lua_tostring(L,-1)) == utc_text);

		L = lua.Run("return odc.msSinceEpoch('"+std::string(utc_text)+"', nil, true)");
		REQUIRE(lua_isinteger(L,-1));
		CHECK(static_cast<odc::msSinceEpoch_t>(lua_tointeger(L,-1)) == ms);

		for(const bool UTC : {false,true})
		{
			const std::string text = UTC ? custom_utc : custom_local;
			const std::string args = ", '"+custom_format+"', "+(UTC ? "true" : "false");

			L = lua.Run("return odc.msSinceEpochToDateTime("+ms_str+args+")");
			REQUIRE(lua_type(L,-1) == LUA_TSTRING);
			CHECK(std::string(lua_tostring(L,-1)) == text);

			L = lua.Run("return odc.msSinceEpoch('"+text+"'"+args+")");
			REQUIRE(lua_isinteger(L,-1));
			CHECK(static_cast<odc::msSinceEpoch_t>(lua_tointeger(L,-1)) == ms);
		}

		// The existing two-argument custom-format call stays local.
		L = lua.Run("return odc.msSinceEpochToDateTime("+ms_str+", '"+custom_format+"')");
		CHECK(std::string(lua_tostring(L,-1)) == custom_local);
		L = lua.Run("return odc.msSinceEpoch('"+custom_local+"', '"+custom_format+"')");
		CHECK(static_cast<odc::msSinceEpoch_t>(lua_tointeger(L,-1)) == ms);
	}
}

TEST_CASE(SUITE("UTC epoch zero"))
{
	LuaState lua;
	auto L = lua.Run("return odc.msSinceEpochToDateTime(0, nil, true)");
	REQUIRE(lua_type(L,-1) == LUA_TSTRING);
	CHECK(std::string(lua_tostring(L,-1)) == "1970-01-01 00:00:00.000");

	L = lua.Run("return odc.msSinceEpoch('1970-01-01 00:00:00.000', nil, true)");
	REQUIRE(lua_isinteger(L,-1));
	CHECK(lua_tointeger(L,-1) == 0);
}

TEST_CASE(SUITE("Datetime options"))
{
	LuaState lua;
	auto L = lua.Run("return odc.msSinceEpochToDateTime(1784118896123, {})");
	REQUIRE(lua_type(L,-1) == LUA_TSTRING);
	CHECK(std::string(lua_tostring(L,-1)) == "2026-07-15T12:34:56.123+00:00");

	L = lua.Run("return odc.msSinceEpoch('2026-07-15T12:34:56.123Z', {})");
	REQUIRE(lua_isinteger(L,-1));
	CHECK(lua_tointeger(L,-1) == 1784118896123);

	L = lua.Run("return odc.msSinceEpochToDateTime(1784118896123, {zone='+05:45'})");
	REQUIRE(lua_type(L,-1) == LUA_TSTRING);
	CHECK(std::string(lua_tostring(L,-1)) == "2026-07-15T18:19:56.123+05:45");

	L = lua.Run("return odc.msSinceEpochToDateTime(1784118896123, {zone='UTC', style='legacy'})");
	REQUIRE(lua_type(L,-1) == LUA_TSTRING);
	CHECK(std::string(lua_tostring(L,-1)) == "2026-07-15 12:34:56.123");

	L = lua.Run("return odc.msSinceEpoch('2026-07-15 12:34:56.123', {zone='UTC', style='legacy'})");
	REQUIRE(lua_isinteger(L,-1));
	CHECK(lua_tointeger(L,-1) == 1784118896123);

	L = lua.Run("return odc.msSinceEpochToDateTime(1784118896123, '%F %T', {zone='UTC'})");
	REQUIRE(lua_type(L,-1) == LUA_TSTRING);
	CHECK(std::string(lua_tostring(L,-1)) == "2026-07-15 12:34:56.123");

	L = lua.Run("return odc.msSinceEpoch('2024-11-03 01:30:00.000', {zone='America/New_York', format='%F %T', ambiguous='reject'})");
	CHECK(lua_isnil(L,-1));
	L = lua.Run("return odc.msSinceEpoch('2024-11-03 01:30:00.000', {zone='America/New_York', format='%F %T', ambiguous='latest'})");
	REQUIRE(lua_isinteger(L,-1));
	CHECK(lua_tointeger(L,-1) == 1730615400000);

	for(const auto* script : {
		"return odc.msSinceEpochToDateTime(-1,{})",
		"return odc.msSinceEpochToDateTime(0,{zone=3})",
		"return odc.msSinceEpochToDateTime(0,{},true)",
		"return odc.msSinceEpoch('2026', {ambiguous='bogus'})",
		"return odc.msSinceEpoch('2026-07-15T12:34:56.123Z',{},true)"})
	{
		L = lua.Run(script);
		CHECK(lua_isnil(L,-1));
	}
}

TEST_CASE(SUITE("Now and one-value nil errors remain unchanged"))
{
	LuaState lua;
	const auto before = odc::msSinceEpoch();
	auto L = lua.Run("return odc.msSinceEpoch()");
	const auto after = odc::msSinceEpoch();
	REQUIRE(lua_gettop(L) == 1);
	REQUIRE(lua_isinteger(L,-1));
	const auto now = static_cast<odc::msSinceEpoch_t>(lua_tointeger(L,-1));
	CHECK(now >= before);
	CHECK(now <= after);

	for(const auto& script : {
		"return odc.msSinceEpoch('not-a-date.000')",
		"return odc.msSinceEpoch('not-a-date.000', nil, true)",
		"return odc.msSinceEpochToDateTime('not-an-integer', nil, true)"})
	{
		L = lua.Run(script);
		REQUIRE(lua_gettop(L) == 1);
		CHECK(lua_isnil(L,-1));
	}
}
