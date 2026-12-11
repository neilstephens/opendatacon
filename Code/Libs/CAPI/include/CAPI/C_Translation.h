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
 * C_Translation.h
 *
 *  Author: Neil Stephens
 */
#ifndef C_TRANSLATION_H
#define C_TRANSLATION_H

#include <json/json.h>

namespace odc
{
//Loads what the main config's "TranslationLibraries" lists: libraries (by name, as for a port's Library) and Lua scripts (a name ending in .lua)
//that register conversions (and codec types). Throws std::runtime_error if one can't be loaded. They stay loaded.
void LoadTranslationLibraries(const Json::Value& list);
}

#endif
