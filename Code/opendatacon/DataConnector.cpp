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
#include <iostream>

#include "CAPI/C_Transform.h"
#include <opendatacon/Platform.h>
#include <opendatacon/spdlog.h>
#include <opendatacon/util.h>

DataConnector::DataConnector(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides):
	IOHandler(aName),
	ConfigParser(aConfFilename, aConfOverrides)
{
	ProcessFile();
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
				auto ConName = JConnections[n]["Name"].asString();
				auto ConPort1 = JConnections[n]["Port1"].asString();
				auto ConPort2 = JConnections[n]["Port2"].asString();
				if ((GetIOHandlers().count(ConPort1) == 0) || (GetIOHandlers().count(ConPort2) == 0))
				{
					Log.Error("Invalid port on connection '{}' skipping...", ConName);
					continue;
				}
				//insert the connections in both directions
				SenderConnections.insert({ConPort1, std::make_pair(ConPort2, GetIOHandlers()[ConPort2])});
				SenderConnections.insert({ConPort2, std::make_pair(ConPort1, GetIOHandlers()[ConPort1])});
				//Subscribe to recieve events for the connection
				GetIOHandlers()[ConPort1]->Subscribe(this, this->Name);
				GetIOHandlers()[ConPort2]->Subscribe(this, this->Name);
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

				if(Transforms[n]["Sender"].isString())
					tx_senders.push_back(Transforms[n]["Sender"].asString());
				else if(Transforms[n]["Sender"].isArray())
				{
					for(auto const& sender : Transforms[n]["Sender"])
						tx_senders.push_back(sender.asString());
				}
				else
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
	for(auto& connection : SenderConnections)
	{
		if(connection.second.first == PortName)
			connection.second.second = Addr;
	}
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

	auto connection_count = SenderConnections.count(SenderName);
	//Do we have a connection for this sender?
	if(connection_count > 0)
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

				auto multi_callback = SyncMultiCallback(connection_count,pStatusCallback);
				auto bounds = SenderConnections.equal_range(SenderName);
				for(auto aMatch_it = bounds.first; aMatch_it != bounds.second; aMatch_it++)
				{
					if(Log.ShouldLog(spdlog::level::trace))
						Log.Trace("{} {} {} Payload {} Event {} => {}", evt->GetSourcePort(), ToString(evt->GetEventType()),evt->GetIndex(), evt->HasPayload() ? evt->GetPayloadString() : "", Name, aMatch_it->second.second->GetName());

					if(evt->GetEventType() == EventType::ConnectState)
					{
						auto state = evt->GetPayload<EventType::ConnectState>();
						auto& ReceiverName = aMatch_it->second.second->GetName();
						if(MuxConnectionEvents(state, SenderName,ReceiverName))
							aMatch_it->second.second->Event(state, Name);
					}

					aMatch_it->second.second->Event(evt, this->Name, OneShotWrap(multi_callback));
				}
			});
		ToDestination = OneShotWrap(ToDestination);
		if(SenderTransforms.find(SenderName) != SenderTransforms.end())
		{
			//create a chain of callbacks to the destination
			auto Tx_it = SenderTransforms.at(SenderName).rbegin();
			const auto rend = SenderTransforms.at(SenderName).rend();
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

void DataConnector::Build()
{}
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

