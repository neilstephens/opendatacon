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
 * ProtobufModule.h
 *
 *  Author: Neil Stephens
 */

/*
 *  The Lua modules of lua-protobuf (starwing, MIT): pb (descriptors, encode, decode), pb.io, pb.conv, pb.slice, pb.buffer and pb.unsafe, and protoc, which parses
 *  .proto text (it's protoc.lua, built in). ExportWrappersToLua() makes them available to scripts, by require: nothing is loaded until a script asks.
 *  A script's descriptors are its own (not the Protobuf codec's, which are shared between ports).
 */
#ifndef PROTOBUFMODULE_H
#define PROTOBUFMODULE_H

#include <Lua/CLua.h>

//Adds the modules to package.preload (the package library has to be open)
void ExportProtobufModule(lua_State* const L);

#endif // PROTOBUFMODULE_H
