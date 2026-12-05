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
 * Transform.h
 *
 *  Created on: 30/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef TRANSFORM_H_
#define TRANSFORM_H_

#include <opendatacon/LogHelpers.h>
#include <opendatacon/IOHandler.h>
#include <opendatacon/IUIResponder.h>
#include <opendatacon/IOTypes.h>
#include <json/json.h>
#include <string>

namespace odc
{
using EvtHandler_ptr = std::shared_ptr<std::function<void (std::shared_ptr<EventInfo> event)>>;
class Transform: public IUIResponder
{
public:
	Transform(const std::string& Name, const Json::Value& params):
		Name(Name),
		params(params)
	{
		AddCommand("Configuration", [this](const ParamCollection&) { return GetConfiguration(); }, "Returns the transform parameters");
		AddCommand("CurrentState", [this](const ParamCollection&) { return GetCurrentState(); }, "Returns the transform's current state");
		AddCommand("Statistics", [this](const ParamCollection&) { return GetStatistics(); }, "Returns the transform's statistics");
		AddCommand("Status", [this](const ParamCollection&) { return GetStatus(); }, "Returns the transform's status");
	}
	virtual ~Transform(){}

	virtual const Json::Value GetConfiguration() const { return params; }
	virtual const Json::Value GetCurrentState() const { return Json::Value(); }
	virtual const Json::Value GetStatistics() const { return Json::Value(); }
	virtual const Json::Value GetStatus() const { return Json::Value(); }

	virtual void Enable() {}
	virtual void Disable() {}
	virtual void Event(std::shared_ptr<EventInfo> event, EvtHandler_ptr pAllow) = 0;

	const std::string Name;

protected:
	Json::Value params;
};

}

#endif /* TRANSFORM_H_ */
