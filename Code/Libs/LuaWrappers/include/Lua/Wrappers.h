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

#include "../../IOTypeWrappers.h"
#include "../../LogWrappers.h"
#include "../../UtilWrappers.h"
#include "../../NetWrappers.h"
#include "../../HttpWrappers.h"
#include "../../NetAccess.h"
#include "../../TranslationWrappers.h"
#include "../../TranslationObject.h"
#include "../../ProtobufModule.h"
#include <opendatacon/asio.h>
#include <string>

extern "C" void ExportMetaTables(lua_State* const L);

//network: whether the script gets the network objects (odc.TCPSocket, odc.TLSSocket, odc.HTTPServer, odc.HTTPClient, odc.HTTP): see NetAccess.h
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
	ExportTranslationObjects(L,pSyncStrand,handler_tracker,Name,LogName);
	//Protobuf (pb and protoc, by require)
	ExportProtobufModule(L);
}

#endif // WRAPPERS_H
