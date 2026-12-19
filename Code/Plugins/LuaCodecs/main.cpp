/*	opendatacon
 *
 *	Copyright (c) 2026:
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
 *
 *	Author: Neil Stephens
 */

#include "LuaCodecs.h"
#include <opendatacon/ConfigParser.h>
#include <stdexcept>

extern "C" void init_LuaCodecsTranslation(const std::string& Name, const std::string& File, const Json::Value& Overrides)
{
	FlatConfig conf(File,Overrides);
	const auto& scripts = conf.Config["ConversionScripts"];
	if(!scripts.isNull() && !scripts.isArray())
		throw std::runtime_error("ConversionScripts has to be a list of Lua scripts");
	RegisterLuaCodec();
	for(const auto& script : scripts)
		LoadConversionScript(script.asString());
}
