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
 * RawField.h
 *
 *  Author: Neil Stephens
 */

#ifndef RAWFIELD_H
#define RAWFIELD_H

#include <Lua/CLua.h>

//Like lua_getfield(), but without metamethods: a script's __index can raise an error where nothing catches it, over the C++ frames.
//	Pushes the value, and returns its type. idx can be relative.
inline int GetFieldRaw(lua_State* const L, int idx, const char* key)
{
	idx = lua_absindex(L,idx);
	lua_pushstring(L,key);
	return lua_rawget(L,idx);
}

#endif // RAWFIELD_H
