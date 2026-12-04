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
 * DataConnector.cpp
 *
 *  Created on: 15/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "DataConnector.h"
#include "IndexMapTransform.h"
#include "IndexOffsetTransform.h"
#include "LogicInvTransform.h"
#include "RandTransform.h"
#include "RateLimitTransform.h"
#include "ThresholdTransform.h"
#include "BlackHoleTransform.h"
#include "AnalogScalingTransform.h"
#include "TypeConversionTransform.h"
#include <algorithm>
#include <set>

#include "CAPI/C_Transform.h"
#include <opendatacon/Platform.h>
#include <opendatacon/spdlog.h>
#include <opendatacon/util.h>

//a string or an array of strings
static bool ParseStringList(const Json::Value& value, std::vector<std::string>& strings)
{
	if(value.isString())
	{
		strings.push_back(value.asString());
		return true;
	}
	if(!value.isArray())
		return false;
	for(const auto& item : value)
	{
		if(!item.isString())
			return false;
		strings.push_back(item.asString());
	}
	return true;
}

template<typename Map>
static const typename Map::mapped_type* FindOrNull(const Map& map, const std::string& key)
{
	const auto it = map.find(key);
	return it == map.end() ? nullptr : &it->second;
}

DataConnector::DataConnector(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides):
	IOHandler(aName),
	ConfigParser(aConfFilename, aConfOverrides)
{
	ProcessFile();
}

template<typename Flows>
static bool HasFlow(const Flows& flows, const std::string& destination)
{
	return std::any_of(flows.begin(), flows.end(), [&](const auto& flow) { return flow.first == destination; });
}

void DataConnector::AddFlow(Flows_t& flows, const std::string& Destination)
{
	if(HasFlow(flows, Destination))
		Log.Warn("Connections to {} being merged.", Destination);
	else
		flows.emplace_back(Destination, GetIOHandlers()[Destination]);
}

//Events from the sender's own name always pass
void DataConnector::AddRestrictedFlow(const std::string& Sender, const std::string& Destination, const std::vector<std::string>& SourcePorts)
{
	std::set<std::string> allowed(SourcePorts.begin(), SourcePorts.end());
	allowed.insert(Sender);
	for(const auto& source : allowed)
		AddFlow(SenderFlows[Sender].BySourcePort[source], Destination);
}

void DataConnector::ProcessElements(const Json::Value& JSONRoot)
{
	if(!JSONRoot.isObject()) return;
	if(JSONRoot.isMember("Connections"))
	{
		const Json::Value JConnections = JSONRoot["Connections"];

		for(Json::ArrayIndex n = 0; n < JConnections.size(); ++n)
		{
			try
			{
				if(!JConnections[n].isMember("Port1") || !JConnections[n].isMember("Port2"))
				{
					Log.Error("Invalid Connection config: need at least Port1 and Port2: \n'{}\n' : ignoring", JConnections[n].toStyledString());
					continue;
				}
				Connection_t connection{JConnections[n]["Name"].asString(), JConnections[n]["Port1"].asString(), JConnections[n]["Port2"].asString(),
					                  JConnections[n].isMember("EventSourceRestriction"), {}
				};
				if(connection.Restricted && !ParseStringList(JConnections[n]["EventSourceRestriction"], connection.Restriction))
				{
					Log.Error("Invalid EventSourceRestriction on connection '{}': should be a string or array of strings : skipping...", connection.Name);
					continue;
				}
				pendingConnections.push_back(std::move(connection));
			}
			catch (std::exception& e)
			{
				Log.Error("Exception raised when creating Connection from config: \n'{}\n' : ignoring", JConnections[n].toStyledString());
			}
		}
	}
	if(JSONRoot.isMember("Transforms"))
	{
		const Json::Value Transforms = JSONRoot["Transforms"];

		for(Json::ArrayIndex n = 0; n < Transforms.size(); ++n)
		{
			try
			{
				if(!Transforms[n].isMember("Type") || !Transforms[n].isMember("Sender"))
				{
					Log.Error("Invalid Transform config: need at least Type and Sender: \n'{}\n' : ignoring", Transforms[n].toStyledString());
					continue;
				}
				std::string txname = Transforms[n].isMember("Name") ? Transforms[n]["Name"].asString() : Name+" Transform "+std::to_string(n);
				std::vector<std::string> tx_senders;

				if(!ParseStringList(Transforms[n]["Sender"], tx_senders))
				{
					Log.Error("Invalid Transform config: 'Sender' should be a string or array of strings: \n'{}\n' : ignoring", Transforms[n].toStyledString());
					continue;
				}

				std::function<void(Transform*)> tx_delete = [] (Transform* pTx){delete pTx;};
				std::shared_ptr<Transform> tx_ptr;

				if(Transforms[n]["Type"].asString() == "IndexOffset")
					tx_ptr.reset(new IndexOffsetTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if(Transforms[n]["Type"].asString() == "IndexMap")
					tx_ptr.reset(new IndexMapTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if(Transforms[n]["Type"].asString() == "Threshold")
					tx_ptr.reset(new ThresholdTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if(Transforms[n]["Type"].asString() == "Rand")
					tx_ptr.reset(new RandTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if(Transforms[n]["Type"].asString() == "RateLimit")
					tx_ptr.reset(new RateLimitTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if(Transforms[n]["Type"].asString() == "LogicInv")
					tx_ptr.reset(new LogicInvTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if (Transforms[n]["Type"].asString() == "BlackHole")
					tx_ptr.reset(new BlackHoleTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if (Transforms[n]["Type"].asString() == "AnalogScaling")
					tx_ptr.reset(new AnalogScalingTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else if (Transforms[n]["Type"].asString() == "TypeConversion")
					tx_ptr.reset(new TypeConversionTransform(txname,Transforms[n]["Parameters"]), tx_delete);
				else
				{

					//Looks for a specific library (for libs that implement more than one class)
					std::string libname;
					if(Transforms[n].isMember("Library"))
					{
						libname = Transforms[n]["Library"].asString();
					}
					//Otherwise use the naming convention lib<Type>Transform.so to find the default lib that implements a type of transform
					else
					{
						libname = Transforms[n]["Type"].asString()+"Transform";
					}
					auto libfilename = GetLibFileName(libname);

					Log.Debug("Attempting to load library: {}, {}", libname, libfilename);

					//try to load the lib
					auto txlib = LoadModule(libfilename);

					if(txlib == nullptr)
					{
						Log.Error("Failed to load library '{}' (Error: {}) skipping transform...", libfilename,LastSystemError());
						continue;
					}

					//Create a logger if we haven't already (used by both C++ and C API transforms)
					if(!odc::spdlog_get(libname))
					{
						if(auto log = Log.GetLog())
						{
							auto pLogger = std::make_shared<spdlog::async_logger>(libname, log->sinks().begin(), log->sinks().end(),
								odc::spdlog_thread_pool(), spdlog::async_overflow_policy::overrun_oldest);
							pLogger->set_level(log->level());
							odc::spdlog_register_logger(pLogger);
						}
					}

					//Check for C API library
					auto c_api_version = reinterpret_cast<const char*(*)()>(LoadSymbol(txlib, "odc_c_api_version"));
					if(c_api_version != nullptr)
					{
						Log.Info("{} : Detected C API (v{}) transform library — creating C_Transform wrapper", txname, c_api_version());
						tx_ptr.reset(new odc::C_Transform(Transforms[n]["Type"].asString(), txname, Transforms[n]["Parameters"], txlib, libname), [txlib] (Transform* pTx){delete pTx; UnLoadModule(txlib);});
						//Continue to sender registration below (skip C++ symbol lookup)
					}
					else
					{

						//Our API says the library should export a creation function: Transform* new_<Type>Transform(Params)
						//it should return a pointer to a heap allocated instance of a descendant of Transform
						std::string new_funcname = "new_"+Transforms[n]["Type"].asString()+"Transform";
						auto new_tx_func = reinterpret_cast<Transform*(*)(const std::string&,const Json::Value&)>(LoadSymbol(txlib, new_funcname));
						std::string delete_funcname = "delete_"+Transforms[n]["Type"].asString()+"Transform";
						auto delete_tx_func = reinterpret_cast<void (*)(Transform*)>(LoadSymbol(txlib, delete_funcname));

						if(new_tx_func == nullptr)
							Log.Info("Failed to load symbol '{}' from library '{}' - {}" , new_funcname, libfilename, LastSystemError());
						if(delete_tx_func == nullptr)
							Log.Info("Failed to load symbol '{}' from library '{}' - {}" , delete_funcname, libfilename, LastSystemError());
						if(new_tx_func == nullptr || delete_tx_func == nullptr)
						{
							Log.Error("Failed to load transform '{}' : ignoring", Transforms[n]["Type"].asString());
							continue;
						}

						tx_delete = [=](Transform* tx)
								{
									delete_tx_func(tx);
									UnLoadModule(txlib);
								};

						//call the creation function and wrap the returned pointer
						tx_ptr.reset(new_tx_func(txname,Transforms[n]["Parameters"]),tx_delete);
					}
				}
				if(!tx_ptr)
				{
					Log.Error("Transform '{}' creation returned null - skipping", txname);
					continue;
				}
				transforms.push_back({n, Transforms[n], tx_ptr});
				//insert the transform into the chain of transforms for each applicable sender
				for(const auto& sender : tx_senders)
					SenderTransforms[sender].push_back(tx_ptr);
			}
			catch (std::exception& e)
			{
				Log.Error("Exception raised when creating Transform from config: \n'{}\n' Error: '{}' - skipping transform", Transforms[n].toStyledString(), e.what());
			}
		}
	}
}

//If the datacon re-creates a port with a new address,
//	it calls this so we can update our records
void DataConnector::ReplaceAddress(std::string PortName, IOHandler* Addr)
{
	ForEachFlow([&](Flow_t& flow)
		{
			if(flow.first == PortName)
				flow.second = Addr;
		});
}

void DataConnector::Event(ConnectState state, const std::string& SenderName)
{
	//handled in the main Event()
}

void DataConnector::Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback)
{
	if(!enabled)
	{
		(*pStatusCallback)(CommandStatus::UNDEFINED);
		return;
	}

	const auto pFlows = FindOrNull(SenderFlows, SenderName);
	//Do we have a connection for this sender?
	if(pFlows)
	{
		EvtHandler_ptr ToDestination = std::make_shared<EvtHandler_ptr::element_type>([=, this](std::shared_ptr<EventInfo> evt)
			{
				if(!evt)
				{
					if(Log.ShouldLog(spdlog::level::trace))
						Log.Trace("{} {} {} Payload {} Event {} => DROPPED by transform", event->GetSourcePort(), ToString(event->GetEventType()),event->GetIndex(), event->HasPayload() ? event->GetPayloadString() : "", Name);
					(*pStatusCallback)(CommandStatus::UNDEFINED);
					return;
				}

				const auto pRestricted = FindOrNull(pFlows->BySourcePort, evt->GetSourcePort());
				const auto flow_count = pFlows->All.size() + (pRestricted ? pRestricted->size() : 0);
				if(flow_count == 0)
				{
					if(Log.ShouldLog(spdlog::level::trace))
						Log.Trace("{} {} {} Payload {} Event {} => no connection for SourcePort", evt->GetSourcePort(), ToString(evt->GetEventType()),evt->GetIndex(), evt->HasPayload() ? evt->GetPayloadString() : "", Name);
					(*pStatusCallback)(CommandStatus::UNDEFINED);
					return;
				}

				auto multi_callback = SyncMultiCallback(flow_count,pStatusCallback);
				auto deliver = [&](const Flow_t& flow)
						   {
							   if(Log.ShouldLog(spdlog::level::trace))
								   Log.Trace("{} {} {} Payload {} Event {} => {}", evt->GetSourcePort(), ToString(evt->GetEventType()),evt->GetIndex(), evt->HasPayload() ? evt->GetPayloadString() : "", Name, flow.second->GetName());

							   auto flow_callback = OneShotWrap(multi_callback);
							   if(evt->GetEventType() == EventType::ConnectState)
							   {
								   auto state = evt->GetPayload<EventType::ConnectState>();
								   auto& ReceiverName = flow.second->GetName();
								   if(MuxConnectionEvents(state, SenderName,ReceiverName))
									   flow.second->Event(state, Name);
								   else if(dynamic_cast<DataConnector*>(flow.second))
								   {
									   //a connector routes the event on regardless, which would defeat the demand aggregation
									   (*flow_callback)(CommandStatus::SUCCESS);
									   return;
								   }
							   }

							   flow.second->Event(evt, this->Name, flow_callback);
						   };
				for(const auto& flow : pFlows->All)
					deliver(flow);
				if(pRestricted)
					for(const auto& flow : *pRestricted)
						deliver(flow);
			});
		ToDestination = OneShotWrap(ToDestination);
		if(const auto pTransforms = FindOrNull(SenderTransforms, SenderName))
		{
			//create a chain of callbacks to the destination
			auto Tx_it = pTransforms->rbegin();
			const auto rend = pTransforms->rend();
			while(Tx_it != rend)
			{
				ToDestination = std::make_shared<EvtHandler_ptr::element_type>([=, this](std::shared_ptr<EventInfo> evt)
					{
						auto src = (Tx_it+1 == rend) ? Name : (*(Tx_it+1))->Name;
						if(evt)
						{
							if(Log.ShouldLog(spdlog::level::trace))
								Log.Trace("{} {} {} Payload {} Event {} => {}", evt->GetSourcePort(), ToString(evt->GetEventType()),evt->GetIndex(), evt->HasPayload() ? evt->GetPayloadString() : "", src, (*Tx_it)->Name);
						}
						(*Tx_it)->Event(evt,ToDestination);
					});
				ToDestination = OneShotWrap(ToDestination);
				Tx_it++;
			}
		}
		auto new_event_obj = std::make_shared<EventInfo>(*event);
		(*ToDestination)(new_event_obj);
		return;
	}
	//no connection for sender if we get here
	Log.Warn("{}: discarding event from '{}' (No connection defined)", Name, SenderName);

	(*pStatusCallback)(CommandStatus::UNDEFINED);
}

//Ports tell a new connector their connection state again when they're enabled after a reload, but connectors
//	don't, so carry over what the old instance had been told by the connectors that send to it
void DataConnector::RestoreDemands(const std::map<std::string,Demands_t>& old_demands)
{
	auto has_flow = [this](const std::string& src, const std::string& dst)
			    {
				    const auto pFlows = FindOrNull(SenderFlows, src);
				    return pFlows && (HasFlow(pFlows->All, dst)
				                      || std::any_of(pFlows->BySourcePort.begin(), pFlows->BySourcePort.end(),
								    [&](const auto& source_flows) { return HasFlow(source_flows.second, dst); }));
			    };
	//the old demands are keyed by destination, then by the source that demanded
	for(const auto& dst_demands : old_demands)
		for(const auto& src_demand : dst_demands.second)
		{
			const auto src_it = GetIOHandlers().find(src_demand.first);
			if(src_it != GetIOHandlers().end() && dynamic_cast<DataConnector*>(src_it->second) && has_flow(src_demand.first, dst_demands.first))
				SetDemand(src_demand.first, dst_demands.first, src_demand.second);
		}
}

//Wire up connections in Build, because everything is constructed by then
void DataConnector::Build()
{
	for(const auto& connection : pendingConnections)
	{
		if((GetIOHandlers().count(connection.Port1) == 0) || (GetIOHandlers().count(connection.Port2) == 0))
		{
			Log.Error("Invalid port on connection '{}' skipping...", connection.Name);
			continue;
		}

		//connections are in both directions
		for(const auto& [sender, destination] : {std::make_pair(connection.Port1, connection.Port2), std::make_pair(connection.Port2, connection.Port1)})
		{
			if(connection.Restricted)
				AddRestrictedFlow(sender, destination, connection.Restriction);
			else
				AddFlow(SenderFlows[sender].All, destination);
			//Subscribe to recieve events for the connection
			GetIOHandlers()[sender]->Subscribe(this, this->Name);
		}
	}
	pendingConnections.clear();

	//a destination with an unrestricted flow already gets every event
	for(auto& sender_flows : SenderFlows)
	{
		auto& flows = sender_flows.second;
		for(auto& source_flows : flows.BySourcePort)
			std::erase_if(source_flows.second, [&](const auto& flow)
				{
					const bool covered = HasFlow(flows.All, flow.first);
					if(covered)
						Log.Warn("Dropping restricted flow to {}: there is an unrestricted flow to it.", flow.first);
					return covered;
				});
		std::erase_if(flows.BySourcePort, [](const auto& source_flows) { return source_flows.second.empty(); });
	}
}
void DataConnector::Enable()
{
	for(auto& st : SenderTransforms)
		for(auto& tx : st.second)
			if(tx)
				tx->Enable();
	enabled = true;
}
void DataConnector::Disable()
{
	enabled = false;
	for(auto& st : SenderTransforms)
		for(auto& tx : st.second)
			if(tx)
				tx->Disable();
}

