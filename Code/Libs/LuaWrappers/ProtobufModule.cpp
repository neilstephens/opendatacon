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
 * ProtobufModule.cpp
 *
 *  Author: Neil Stephens
 */

#include "ProtobufModule.h"
#include "LuaHelpers.h"

//pb.c (compiled as C) and protoc.lua as bytes
extern "C"
{
int luaopen_pb(lua_State* L);
int luaopen_pb_io(lua_State* L);
int luaopen_pb_conv(lua_State* L);
int luaopen_pb_slice(lua_State* L);
int luaopen_pb_buffer(lua_State* L);
int luaopen_pb_unsafe(lua_State* L);
}
extern const unsigned char protoc_lua[];
extern const unsigned long protoc_lua_size;

namespace
{
int ProtocSource(lua_State* L)
{
	lua_pushlstring(L, reinterpret_cast<const char*>(protoc_lua), protoc_lua_size);
	return 1;
}

//require "protoc" loads and runs the embedded chunk. It's in Lua so that its errors don't cross C++ frames
const char* const ProtocLoader = "local source = ...; return function(name) return assert(load(source(), '=protoc', 't'))(name) end";
}

void ExportProtobufModule(lua_State* const L)
{
	GetGlobalRaw(L, "package");
	if(!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return;
	}
	GetFieldRaw(L, -1, "preload");
	if(lua_istable(L, -1))
	{
		const int preload_top = lua_gettop(L);
		const luaL_Reg modules[] =
		{
			{"pb", luaopen_pb}, {"pb.io", luaopen_pb_io}, {"pb.conv", luaopen_pb_conv}, {"pb.slice", luaopen_pb_slice},
			{"pb.buffer", luaopen_pb_buffer}, {"pb.unsafe", luaopen_pb_unsafe}, {nullptr, nullptr}
		};
		for(auto m = modules; m->name; ++m)
		{
			lua_pushcfunction(L, m->func);
			SetFieldRaw(L, -2, m->name);
		}
		lua_pushcfunction(L, ProtocSource);
		if(luaL_loadstring(L, ProtocLoader) == LUA_OK)
		{
			lua_insert(L, -2);
			if(lua_pcall(L, 1, 1, 0) == LUA_OK)
				SetFieldRaw(L, -2, "protoc");
		}
		lua_settop(L, preload_top);
	}
	lua_pop(L, 2);
}
