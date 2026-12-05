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
 * DataConnector.h
 *
 *  Created on: 15/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef DATACONNECTOR_H_
#define DATACONNECTOR_H_

#include <opendatacon/IOHandler.h>
#include <opendatacon/ConfigParser.h>
#include <opendatacon/Transform.h>

using namespace odc;

class DataConcentrator;
class DataConnector: public IOHandler, public ConfigParser
{
	friend class DataConcentrator;
public:
	DataConnector(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides);
	~DataConnector() override {}

	void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override;

	void Event(ConnectState state, const std::string& SenderName) override;

	virtual const Json::Value GetStatistics() const
	{
		return Json::Value();
	}

	virtual const Json::Value GetCurrentState() const
	{
		return Json::Value();
	}

	void Enable() override;
	void Disable() override;
	void Build();
	void RestoreDemands(const std::map<std::string,Demands_t>& old_demands);

	// The index is the position in the connector's configured Transforms array.
	struct TransformInfo
	{
		Json::ArrayIndex index;
		Json::Value configuration;
		std::shared_ptr<Transform> transform;
	};
	const std::vector<TransformInfo>& GetTransforms() const { return transforms; }

protected:
	//destination name and address
	using Flow_t = std::pair<std::string,IOHandler*>;
	using Flows_t = std::vector<Flow_t>;
	struct SenderFlows_t
	{
		//flows that get every event
		Flows_t All;
		//flows that get events with a matching SourcePort
		std::unordered_map<std::string,Flows_t> BySourcePort;
	};
	using SenderTransforms_t = std::unordered_map<std::string,std::vector<std::shared_ptr<Transform>>>;

	void ProcessElements(const Json::Value& JSONRoot) override;

	template<typename Func>
	void ForEachFlow(Func&& func)
	{
		for(auto& sender_flows : SenderFlows)
		{
			for(auto& flow : sender_flows.second.All)
				func(flow);
			for(auto& source_flows : sender_flows.second.BySourcePort)
				for(auto& flow : source_flows.second)
					func(flow);
		}
	}

	void ReplaceAddress(std::string PortName, IOHandler* Addr);

	//The flows for each sender
	std::unordered_map<std::string,SenderFlows_t> SenderFlows;
	//The transforms to perform for each sender
	SenderTransforms_t SenderTransforms;

private:
	struct Connection_t
	{
		std::string Name;
		std::string Port1;
		std::string Port2;
		bool Restricted;
		std::vector<std::string> Restriction;
	};
	std::vector<Connection_t> pendingConnections;

	void AddFlow(Flows_t& flows, const std::string& Destination);
	void AddRestrictedFlow(const std::string& Sender, const std::string& Destination, const std::vector<std::string>& SourcePorts);

	std::vector<TransformInfo> transforms;
};

#endif /* DATACONNECTOR_H_ */
