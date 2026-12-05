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
#ifndef C_MODULE_VERSIONS_H
#define C_MODULE_VERSIONS_H

#include <opendatacon/Platform.h>
#include <json/json.h>
#include <string>

namespace odc
{

// A copy of the library's release version, owned by its wrapper.
class CAPIModuleVersion
{
public:
	CAPIModuleVersion(const std::string& library): Library(library), Version("unknown") {}
	void Read(module_ptr handle);
	void AddTo(Json::Value& modules) const { modules[Library] = Version; }

private:
	std::string Library;
	std::string Version;
};

}

#endif // C_MODULE_VERSIONS_H
