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
 * IntegrationTests.h
 *
 *  Created on: 29/09/2020
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef INTEGRATIONTESTS_H
#define INTEGRATIONTESTS_H

#include "../Code/Plugins/ConsoleUI/ConsoleUI.h"
#include "../../../opendatacon/DataConcentrator.h"
#include <memory>
#include <string>
#include <thread>
#include <tuple>

extern std::string level_str;

using DataconHandles = std::tuple<std::shared_ptr<DataConcentrator>,std::shared_ptr<std::thread>,std::shared_ptr<spdlog::logger>,ConsoleUI*>;
DataconHandles StartupDatacon(std::string config_filename);
void ShutdownDatacon(DataconHandles& handles);

#endif // INTEGRATIONTESTS_H
