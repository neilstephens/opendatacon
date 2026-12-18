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
 * LuaHelpers.h
 *
 *  Author: Neil Stephens
 */

#ifndef LUAHELPERS_H
#define LUAHELPERS_H

#include <Lua/CLua.h>

//Like lua_getfield(), but without metamethods: a script's __index can raise an error where nothing catches it, over the C++ frames.
//	Pushes the value, and returns its type. idx can be relative.
inline int GetFieldRaw(lua_State* const L, int idx, const char* key)
{
	idx = lua_absindex(L,idx);
	lua_pushstring(L,key);
	return lua_rawget(L,idx);
}

//Restores the size of the Lua stack when it goes out of scope
struct StackGuard
{
	explicit StackGuard(lua_State* const L): L(L), top(lua_gettop(L)) {}
	~StackGuard(){ lua_settop(L,top); }
	StackGuard(const StackGuard&) = delete;
	StackGuard& operator=(const StackGuard&) = delete;
	lua_State* const L;
	const int top;
};

//Like lua_pcall(), but a message that's an error has the traceback of the script in it. The function and its arguments are on the stack, as for lua_pcall().
inline int PCallTraceback(lua_State* const L, int nargs, int nresults)
{
	const int handler = lua_gettop(L) - nargs;
	lua_pushcfunction(L,[](lua_State* L) -> int
		{
			const char* message = lua_tostring(L,1);
			luaL_traceback(L,L,message ? message : "(error object is not a string)",1);
			return 1;
		});
	lua_insert(L,handler);
	const int result = lua_pcall(L,nargs,nresults,handler);
	lua_remove(L,handler);
	return result;
}

#endif // LUAHELPERS_H
