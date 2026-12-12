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

//pb.c (compiled as C, with pb.h in it, privately), and protoc.lua as bytes (made by CMake)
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
//require "protoc": runs the built in chunk with the module's name, and gives what it returns
int LoadProtoc(lua_State* L)
{
	if(luaL_loadbufferx(L, reinterpret_cast<const char*>(protoc_lua), protoc_lua_size, "=protoc", "t") != LUA_OK)
		return lua_error(L);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	return 1;
}
}

void ExportProtobufModule(lua_State* const L)
{
	lua_getglobal(L, "package");
	if(!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return;
	}
	lua_getfield(L, -1, "preload");
	if(lua_istable(L, -1))
	{
		const luaL_Reg modules[] =
		{
			{"pb", luaopen_pb}, {"pb.io", luaopen_pb_io}, {"pb.conv", luaopen_pb_conv}, {"pb.slice", luaopen_pb_slice},
			{"pb.buffer", luaopen_pb_buffer}, {"pb.unsafe", luaopen_pb_unsafe}, {"protoc", LoadProtoc}, {nullptr, nullptr}
		};
		for(auto m = modules; m->name; ++m)
		{
			lua_pushcfunction(L, m->func);
			lua_setfield(L, -2, m->name);
		}
	}
	lua_pop(L, 2);
}
