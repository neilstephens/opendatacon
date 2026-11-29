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
//
//  DataConectorCollection.h
//  opendatacon
//
//  Created by Alan Murray on 13/09/2014.
//
//

#ifndef __opendatacon__DataConectorCollection__
#define __opendatacon__DataConectorCollection__
#include "DataConnector.h"
#include <iostream>
#include <opendatacon/ResponderMap.h>

using namespace odc;

class DataConnectorCollection: public ResponderMap<std::shared_ptr<DataConnector>>
{
public:
	DataConnectorCollection()
	{
		this->AddCommand("Configuration", [this](const ParamCollection &params)
			{
				if (auto target = GetTarget(params)) return target->GetConfiguration();
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("CurrentState", [this](const ParamCollection &params)
			{
				if (auto target = GetTarget(params)) return target->GetCurrentState();
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("Statistics", [this](const ParamCollection &params)
			{
				if (auto target = GetTarget(params)) return target->GetStatistics();
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("TransformList", [this](const ParamCollection &params) -> Json::Value
			{
				auto connector = GetTarget(params);
				if(!connector) return IUIResponder::GenerateResult("Bad parameter: connector not found");
				Json::Value result(Json::arrayValue);
				for(const auto& info : connector->GetTransforms())
				{
					Json::Value item(Json::objectValue);
					item["Index"] = info.index;
					item["Name"] = info.transform->Name;
					item["Type"] = info.configuration["Type"];
					item["Sender"] = info.configuration["Sender"];
					result.append(item);
				}
				return result;
			}, "Lists a connector's transforms in configuration order");
		this->AddCommand("TransformConfiguration", [this](const ParamCollection &params) -> Json::Value
			{
				std::string error;
				auto info = FindTransform(params, error);
				if(!info) return IUIResponder::GenerateResult(error);
				Json::Value result = info->configuration;
				result["Name"] = info->transform->Name;
				result["Index"] = info->index;
				result["Parameters"] = info->transform->GetConfiguration();
				return result;
			}, "Returns a transform's configuration; select by name or #index");
		this->AddCommand("TransformCurrentState", [this](const ParamCollection &params) -> Json::Value
			{
				std::string error;
				auto info = FindTransform(params, error);
				return info ? info->transform->GetCurrentState() : IUIResponder::GenerateResult(error);
			}, "Returns a transform's current state; select by name or #index");
		this->AddCommand("TransformStatistics", [this](const ParamCollection &params) -> Json::Value
			{
				std::string error;
				auto info = FindTransform(params, error);
				return info ? info->transform->GetStatistics() : IUIResponder::GenerateResult(error);
			}, "Returns a transform's statistics; select by name or #index");
		this->AddCommand("TransformStatus", [this](const ParamCollection &params) -> Json::Value
			{
				std::string error;
				auto info = FindTransform(params, error);
				return info ? info->transform->GetStatus() : IUIResponder::GenerateResult(error);
			}, "Returns a transform's status; select by name or #index");
		this->AddCommand("Status", [this](const ParamCollection &params) -> const Json::Value
			{
				if (auto target = GetTarget(params))
				{
					Json::Value result;
					result["Result"] = target->Enabled();
					return result;
				}
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("Enable", [this](const ParamCollection &params) -> const Json::Value
			{
				if (auto target = GetTarget(params))
				{
					target->Enable();
					return IUIResponder::GenerateResult("Success");
				}
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("Disable", [this](const ParamCollection &params) -> const Json::Value
			{
				if (auto target = GetTarget(params))
				{
					target->Disable();
					return IUIResponder::GenerateResult("Success");
				}
				return IUIResponder::GenerateResult("Bad parameter");
			});
		this->AddCommand("Restart", [this](const ParamCollection &params) -> const Json::Value
			{
				if (auto target = GetTarget(params))
				{
					target->Disable();
					target->Enable();
					return IUIResponder::GenerateResult("Success");
				}
				return IUIResponder::GenerateResult("Bad parameter");
			});
	}
	virtual ~DataConnectorCollection(){}

private:
	const DataConnector::TransformInfo* FindTransform(const ParamCollection& params, std::string& error)
	{
		auto connector = GetTarget(params);
		if(!connector)
		{
			error = "Bad parameter: connector not found";
			return nullptr;
		}
		auto index = params.find("TransformIndex");
		auto name = params.find("Transform");
		const bool positional = name == params.end();
		if(positional) name = params.find("0"); // console and URL positional argument
		std::string selector;
		bool by_index = index != params.end();
		if(by_index) selector = index->second;
		else if(name != params.end())
		{
			selector = name->second;
			if(positional && !selector.empty() && selector[0] == '#')
			{
				by_index = true;
				selector.erase(0,1);
			}
		}
		else
		{
			error = "Bad parameter: transform not specified";
			return nullptr;
		}
		const DataConnector::TransformInfo* found = nullptr;
		for(const auto& info : connector->GetTransforms())
		{
			if(by_index ? std::to_string(info.index) == selector : info.transform->Name == selector)
			{
				if(found)
				{
					error = "Ambiguous transform name: select by index";
					return nullptr;
				}
				found = &info;
			}
		}
		if(!found) error = "Bad parameter: transform not found";
		return found;
	}
};

#endif /* defined(__opendatacon__DataConectorCollection__) */
