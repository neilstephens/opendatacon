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
 * RawAccess.h
 *
 *  Author: Neil Stephens
 */

#ifndef LUARAWACCESS_H
#define LUARAWACCESS_H

#include <Lua/CLua.h>

//Raw versions of the field and global accessors (see the rules in Lua/Wrappers.h). Idx can be relative.
//	GetFieldRaw and GetGlobalRaw push the value (nil if idx isn't a table), and return its type.
//	SetFieldRaw and SetGlobalRaw pop the value.
inline int GetFieldRaw(lua_State* const L, int idx, const char* key)
{
	if(!lua_istable(L,idx))
	{
		lua_pushnil(L);
		return LUA_TNIL;
	}
	idx = lua_absindex(L,idx);
	lua_pushstring(L,key);
	return lua_rawget(L,idx);
}

inline void SetFieldRaw(lua_State* const L, int idx, const char* key)
{
	idx = lua_absindex(L,idx);
	lua_pushstring(L,key);
	lua_insert(L,-2);
	lua_rawset(L,idx);
}

inline int GetGlobalRaw(lua_State* const L, const char* name)
{
	lua_rawgeti(L,LUA_REGISTRYINDEX,LUA_RIDX_GLOBALS);
	lua_pushstring(L,name);
	lua_rawget(L,-2);
	lua_remove(L,-2);
	return lua_type(L,-1);
}

inline void SetGlobalRaw(lua_State* const L, const char* name)
{
	lua_rawgeti(L,LUA_REGISTRYINDEX,LUA_RIDX_GLOBALS);
	lua_insert(L,-2);
	lua_pushstring(L,name);
	lua_insert(L,-2);
	lua_rawset(L,-3);
	lua_pop(L,1);
}

#endif // LUARAWACCESS_H
