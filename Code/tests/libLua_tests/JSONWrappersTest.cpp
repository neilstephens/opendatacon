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
#include <Lua/CLua.h>
#include <Lua/Wrappers.h>
#include <catch.hpp>
#include <json/json.h>

TEST_CASE("Lua JSON conversion")
{
	auto L = std::unique_ptr<lua_State,decltype(&lua_close)>(luaL_newstate(),&lua_close);
	REQUIRE(L);
	luaL_openlibs(L.get());
	lua_newtable(L.get());
	lua_setglobal(L.get(),"odc");
	std::shared_ptr<odc::strand_t> strand = odc::asio_service::Get()->make_strand();
	ExportUtilWrappers(L.get(),strand,std::make_shared<char>(),"JSONTest","opendatacon");

	#if defined(_WIN32) && !defined(NDEBUG)
	lua_pushinteger(L.get(),250);
	lua_pushboolean(L.get(),0); //parsing up to the 1000 level limit overflows the stack
	#else
	lua_pushinteger(L.get(),990);
	lua_pushboolean(L.get(),1);
	#endif
	lua_setglobal(L.get(),"TEST_OVER_LIMIT");
	lua_setglobal(L.get(),"NEAR_LIMIT_DEPTH");

	const char* script = R"lua(
assert(odc.EncodeJSON(nil) == '"LUA_TNIL"')
assert(odc.EncodeJSON('Json::nullValue') == 'null')
assert(odc.EncodeJSON('abc\0def') == '"abc"')
assert(odc.EncodeJSON({}) == '{}')
local sparse = odc.DecodeJSON(odc.EncodeJSON({ [1] = 'a', [3] = 'c' }))
assert(sparse['1'] == 'a' and sparse['3'] == 'c')
local table_key = {}; table_key[table_key] = 5
assert(odc.EncodeJSON(table_key)) -- table keys are stringified, not traversed
local shared = { value = 5 }
local decoded = odc.DecodeJSON(odc.EncodeJSON({ first = shared, second = shared, mixed = { [1] = 'a', name = 'b' }, f = function() end }))
assert(decoded.first.value == 5 and decoded.second.value == 5)
assert(decoded.mixed['1'] == 'a' and decoded.mixed.name == 'b')
assert(decoded.f:find('LUA_TFUNCTION_', 1, true) == 1)
assert(odc.EncodeJSON({ 1, 2 }) == '[1,2]')
local cycle = { n = 7 }; cycle.self = cycle
local result = odc.DecodeJSON(odc.EncodeJSON(cycle, 2))
assert(result.n == 7 and result.self.n == 7 and result.self.self == 'ERROR_MAX_DEPTH')
assert(odc.EncodeJSON(cycle, 0) == '"ERROR_MAX_DEPTH"')
assert(odc.EncodeJSON(42, 0) == '42')
local branches = odc.DecodeJSON(odc.EncodeJSON({ 3, { 4 }, 5 }, 1))
assert(branches[1] == 3 and branches[2] == 'ERROR_MAX_DEPTH' and branches[3] == 5)
local default = odc.DecodeJSON(odc.EncodeJSON(cycle))
for i = 1, 128 do assert(default.n == 7); default = default.self end
assert(default == 'ERROR_MAX_DEPTH')
local deep = odc.DecodeJSON(string.rep('{"x":[', 200) .. '1' .. string.rep(']}', 200))
for i = 1, 200 do deep = deep.x[1] end
assert(deep == 1)
local nearLimit = odc.DecodeJSON(string.rep('{"x":', NEAR_LIMIT_DEPTH) .. '1' .. string.rep('}', NEAR_LIMIT_DEPTH))
for i = 1, NEAR_LIMIT_DEPTH do nearLimit = nearLimit.x end
assert(nearLimit == 1)
-- Nesting beyond the parser's limit is a failure (nil), not an exception.
if TEST_OVER_LIMIT then
	assert(odc.DecodeJSON(string.rep('{"x":', 5000) .. '1' .. string.rep('}', 5000)) == nil)
end
-- Invalid limits fall back to the default without failing the call.
assert(odc.EncodeJSON({ value = 42 }, -1) == '{"value":42}')
assert(odc.EncodeJSON({ value = 42 }, 'invalid') == '{"value":42}')
assert(odc.EncodeJSON({ value = 42 }, 1.5) == '{"value":42}')
assert(odc.EncodeJSON({ value = 42 }, nil) == '{"value":42}')
)lua";
	const int status = luaL_dostring(L.get(),script);
	INFO((status == LUA_OK ? "" : lua_tostring(L.get(),-1)));
	REQUIRE(status == LUA_OK);
	REQUIRE(luaL_dostring(L.get(),"return { name = 'example', items = { 1, 2 }, null = 'Json::nullValue' }") == LUA_OK);
	const int top = lua_gettop(L.get());
	const auto result = JSONFromLua(L.get(),-1);
	CHECK(result["name"] == "example");
	CHECK(result["items"].size() == 2);
	CHECK(result["null"].isNull());
	CHECK(lua_gettop(L.get()) == top);
	REQUIRE(luaL_dostring(L.get(),"local t = {}; t.self = t; return t") == LUA_OK);
	const int cycle_top = lua_gettop(L.get());
	const auto cycle = JSONFromLua(L.get(),-1,false,3);
	CHECK(cycle["self"]["self"]["self"] == "ERROR_MAX_DEPTH");
	CHECK(lua_gettop(L.get()) == cycle_top);

	// DecodeJSON returns nil if Lua cannot reserve enough stack space.
	lua_settop(L.get(),0);
	const int maxStack = -LUA_REGISTRYINDEX - 1000;
	REQUIRE(lua_checkstack(L.get(),maxStack-512));
	lua_settop(L.get(),maxStack-512);
	lua_getglobal(L.get(),"odc");
	lua_getfield(L.get(),-1,"DecodeJSON");
	lua_remove(L.get(),-2);
	lua_pushstring(L.get(),"{}");
	REQUIRE(lua_pcall(L.get(),1,1,0) == LUA_OK);
	CHECK(lua_isnil(L.get(),-1));
}
