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
 * PluginHelpers.h
 *
 *  Author: Neil Stephens
 */

#ifndef PLUGINHELPERS_H
#define PLUGINHELPERS_H

#include <json/json.h>
#include <opendatacon/Platform.h>
#include <stdexcept>
#include <string>

//Loads a translation plugin the way opendatacon does for a "Plugins" entry of that Type: the library, and then its init_<Type>Translation().
//	The library stays loaded. Throws if there's no such plugin, or its init does.
inline void LoadTranslationPlugin(const std::string& type, const Json::Value& overrides = Json::Value(Json::objectValue))
{
	auto lib = LoadModule(GetLibFileName(type));
	if(!lib)
		throw std::runtime_error("Failed to load '" + GetLibFileName(type) + "': " + LastSystemError());
	auto init = reinterpret_cast<void (*)(const std::string&, const std::string&, const Json::Value&)>(LoadSymbol(lib, "init_" + type + "Translation"));
	if(!init)
		throw std::runtime_error("'" + GetLibFileName(type) + "' isn't a translation plugin");
	init(type, "", overrides);
}

#endif // PLUGINHELPERS_H
