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
 * Wrappers.h
 *
 *  Created on: 18/06/2023
 *      Author: Neil Stephens
 */
#ifndef WRAPPERS_H
#define WRAPPERS_H

#include "RawAccess.h"
#include "../../IOTypeWrappers.h"
#include "../../LogWrappers.h"
#include "../../UtilWrappers.h"
#include "../../NetWrappers.h"
#include "../../HttpWrappers.h"
#include "../../NetAccess.h"
#include "../../TranslationWrappers.h"
#include "../../PortTranslationWrappers.h"
#include "../../ProtobufModule.h"
#include <opendatacon/asio.h>
#include <string>

//Lua is built as C, so a Lua error is a longjmp, which must never cross a C++ frame (it skips destructors, and MSVC fails fast).
//The rules for C++ that Lua calls, or that calls Lua (checked by the pre-commit hook):
//	Never raise: no lua_error, luaL_error, luaL_check*, luaL_opt* or luaL_arg*. Log, and return nil and the error message.
//		A call that the host drives (a codec callback, loading a script) records the error and fails that operation instead.
//	Never run script code unprotected. No lua_call, and nothing that can run a metamethod: lua_getfield, lua_setfield, lua_gettable,
//		lua_settable, lua_geti, lua_seti, lua_getglobal, lua_setglobal, lua_len, luaL_len, lua_concat, lua_arith, lua_compare, luaL_tolstring.
//		Use GetFieldRaw, SetFieldRaw, GetGlobalRaw, SetGlobalRaw and the lua_raw* functions.
//	Call script functions only through lua_pcall (PCallTraceback).
//Memory exhaustion is the one error left: any push can raise it.
extern "C" void ExportMetaTables(lua_State* const L);

//network: whether the script gets the network objects (odc.TCPSocket, odc.TLSSocket, odc.HTTPServer, odc.HTTPClient, odc.HTTP)
inline void ExportWrappersToLua(lua_State* const L,
	std::shared_ptr<odc::strand_t> pSyncStrand,
	std::shared_ptr<void> handler_tracker,
	const std::string& Name,
	const std::string& LogName,
	const bool network)
{
	//UserData Metatables
	ExportMetaTables(L);
	//IOTypes
	ExportEventTypes(L);
	ExportQualityFlags(L);
	ExportCommandStatus(L);
	ExportControlCodes(L);
	ExportConnectStates(L);
	ExportPayloadFactory(L);
	ExportToStringFunctions(L);
	//Logging
	ExportLogWrappers(L,Name,LogName);
	//Util
	ExportUtilWrappers(L,pSyncStrand,handler_tracker,Name,LogName);
	//Network
	if(network)
	{
		ExportNetWrappers(L,pSyncStrand,handler_tracker,Name,LogName);
		ExportHttpWrappers(L,pSyncStrand,handler_tracker,Name,LogName);
	}
	//Translation
	ExportTranslationWrappers(L);
	//Protobuf (pb and protoc via require)
	ExportProtobufModule(L);
}

#endif // WRAPPERS_H
