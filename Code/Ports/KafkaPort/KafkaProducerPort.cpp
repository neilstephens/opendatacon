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
 * KafkaProducerPort.cpp
 *
 *  Created on: 09/07/2024
 *      Author: Neil Stephens
 */

#include "KafkaProducerPort.h"
#include "KafkaPort.h"
#include "KafkaPortConf.h"
#include "opendatacon/util.h"
#include <opendatacon/PortTranslation.h>
#include <kafka/Types.h>
#include <opendatacon/IOTypes.h>
#include <opendatacon/asio.h>
#include <opendatacon/spdlog.h>
#include <kafka/KafkaProducer.h>
#include <chrono>
#include <memory>
#include <string>

void KafkaProducerPort::Build()
{
	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());

	//resolve keys and build the serialisers
	//(a translator, a Lua script say, can emit at any time)
	auto weak_self = weak_from_this();
	PortTranslation::Outputs outputs;
	outputs.Messages = [weak_self,this](TranslationEngine::Message&& msg)
				 {
					 if(auto self = weak_self.lock())
						 Send(std::move(msg));
				 };
	outputs.Errors = [weak_self,this](const std::string& err)
			     {
				     if(auto self = weak_self.lock())
					     Log.Error("{}: Failed to serialise an event: {}", Name, err);
			     };
	try
	{
		static const PointTranslationMap empty_ptm;
		pConf->pEngine = PortTranslation::Create(pConf->Translation, pConf->pPointMap ? *pConf->pPointMap : empty_ptm, std::move(outputs));
	}
	catch(const std::exception& e)
	{
		Log.Error("{}: Failed to build the event translation: {}", Name, e.what());
		throw;
	}

	std::unordered_map<std::string,std::vector<std::shared_ptr<const EventInfo>>> init_events;
	if(pConf->pPointMap)
	{
		for(const auto& [tid, pte] : *pConf->pPointMap)
		{
			const auto& [source,index,ev_type] = tid;
			init_events[source].emplace_back(std::make_shared<const EventInfo>(ev_type,index,"",QualityFlags::RESTART));

			//Log a message for each PTM entry for verification purposes
			if(Log.ShouldLog(spdlog::level::trace))
			{
				auto dummy_event = std::make_shared<EventInfo>(*init_events[source].back());
				dummy_event->SetPayload();
				auto pToken = std::make_shared<FeedToken>();
				pToken->TraceSource = source;
				pConf->pEngine->Feed(dummy_event, "", {}, "", pToken);
			}
		}
	}
	for(const auto& [source,events] : init_events)
		pDBs[source] = std::make_unique<EventDB>(events);
}

//only call this on the pStateSync strand
void KafkaProducerPort::PortUp()
{
	if(pKafkaProducer)
	{
		//it was going down, and still has its producer
		if(ProducerClosing)
		{
			ProducerClosing = false;
			PublishEvent(ConnectState::CONNECTED);
		}
		return;
	}
	PublishEvent(ConnectState::CONNECTED);
	try
	{
		auto pProducer = KafkaPort::Build<KCP::KafkaProducer>("Producer");
		if(!pProducer)
			throw std::runtime_error(Name+": Failed to build KafkaProducer.");
		std::atomic_store(&pKafkaProducer, pProducer);
	}
	catch(const std::exception& e)
	{
		Log.Error("{}: Failed to create Kafka Producer: {}", Name, e.what());
		return;
	}
}

//only call this on the pStateSync strand
void KafkaProducerPort::PortDown()
{
	if(!pKafkaProducer || ProducerClosing) return;
	PublishEvent(ConnectState::DISCONNECTED);
	//what the serialisers have been given is serialised and sent before the producer goes
	ProducerClosing = true;
	//(an earlier drain that finishes after the port came up and went down again mustn't drop the producer)
	const auto epoch = ++CloseEpoch;
	auto pProducer = pKafkaProducer;
	auto weak_self = weak_from_this();
	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());
	pConf->pEngine->Drain([weak_self,this,pProducer,epoch](bool)
		{
			if(auto self = weak_self.lock())
				pStateSync->post([weak_self,this,pProducer,epoch]()
					{
						if(auto self = weak_self.lock())
							if(ProducerClosing && CloseEpoch == epoch && pKafkaProducer == pProducer)
							{
								ProducerClosing = false;
								std::atomic_store(&pKafkaProducer, std::shared_ptr<KCP::KafkaProducer>());
							}
					});
		});
}


void KafkaProducerPort::Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback)
{
	if(!enabled)
	{
		(*pStatusCallback)(odc::CommandStatus::UNDEFINED);
		return;
	}

	if(event->GetEventType() == EventType::ConnectState)
	{
		ConnectionEvent(event,pStatusCallback);
		return;
	}

	if(!std::atomic_load(&pKafkaProducer) || ProducerClosing)
	{
		(*pStatusCallback)(odc::CommandStatus::UNDEFINED);
		return;
	}

	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());

	std::shared_ptr<EventInfo> ultimate_event;

	auto DBkey = pConf->Translation.PointTranslationSource == SourceLookupMethod::None ? ""
	                  : pConf->Translation.PointTranslationSource == SourceLookupMethod::SenderName ? SenderName
	                        : event->GetSourcePort();
	auto pDB_it = pDBs.find(DBkey);

	if(pDB_it != pDBs.end())
	{
		switch(event->GetEventType())
		{
			case EventType::BinaryQuality:
			{
				auto old_event = pDB_it->second->Get(EventType::Binary,event->GetIndex());
				ultimate_event = std::make_shared<EventInfo>(old_event ? *old_event : EventInfo(EventType::Binary,event->GetIndex()));
				ultimate_event->SetQuality(event->GetPayload<EventType::BinaryQuality>());
				break;
			}
			case EventType::AnalogQuality:
			{
				auto old_event = pDB_it->second->Get(EventType::Analog,event->GetIndex());
				ultimate_event = std::make_shared<EventInfo>(old_event ? *old_event : EventInfo(EventType::Analog,event->GetIndex()));
				ultimate_event->SetQuality(event->GetPayload<EventType::AnalogQuality>());
				break;
			}
			case EventType::AnalogOutputStatusQuality:
			{
				auto old_event = pDB_it->second->Get(EventType::AnalogOutputStatus,event->GetIndex());
				ultimate_event = std::make_shared<EventInfo>(old_event ? *old_event : EventInfo(EventType::AnalogOutputStatus,event->GetIndex()));
				ultimate_event->SetQuality(event->GetPayload<EventType::AnalogOutputStatusQuality>());
				break;
			}
			case EventType::BinaryOutputStatusQuality:
			{
				auto old_event = pDB_it->second->Get(EventType::BinaryOutputStatus,event->GetIndex());
				ultimate_event = std::make_shared<EventInfo>(old_event ? *old_event : EventInfo(EventType::BinaryOutputStatus,event->GetIndex()));
				ultimate_event->SetQuality(event->GetPayload<EventType::BinaryOutputStatusQuality>());
				break;
			}
			case EventType::OctetStringQuality:
			{
				auto old_event = pDB_it->second->Get(EventType::OctetString,event->GetIndex());
				ultimate_event = std::make_shared<EventInfo>(old_event ? *old_event : EventInfo(EventType::OctetString,event->GetIndex()));
				ultimate_event->SetQuality(event->GetPayload<EventType::OctetStringQuality>());
				break;
			}
			default:
				ultimate_event = std::make_shared<EventInfo>(*event);
				break;
		}
		auto prev_event = pDB_it->second->Swap(ultimate_event);
		//TODO: provide more options for de-duplication. For example,
		//	the current logic compares timestamp, so an otherwise identical payload/quality isn't a duplicate
		//	if timestamp is the only exception, maybe overload the spaceship operator...
		if(pConf->DeduplicateEvents && prev_event && *ultimate_event == *prev_event)
		{
			(*pStatusCallback)(odc::CommandStatus::SUCCESS);
			return;
		}
	}
	else
		ultimate_event = std::make_shared<EventInfo>(*event);

	if(!ultimate_event->HasPayload())
	{
		// if the point isn't ONLINE or if it's RESTART qual, then it's OK to not have a payload,
		//	but we'll default it to avoid serialisation issues
		if((ultimate_event->GetQuality() & QualityFlags::ONLINE) == QualityFlags::NONE
		   || (ultimate_event->GetQuality() & QualityFlags::RESTART) != QualityFlags::NONE)
			ultimate_event->SetPayload();
		else //it doesn't have a payload when it should (probably), so we'll warn and drop it
		{
			Log.Warn("{}: Event from {}(Source: {}) does not have a payload: {}({}) Quality({})",
				Name, SenderName, ultimate_event->GetSourcePort(), ToString(ultimate_event->GetEventType()), ultimate_event->GetIndex(), ToString(ultimate_event->GetQuality()));
			(*pStatusCallback)(odc::CommandStatus::NOT_SUPPORTED);
			return;
		}
	}

	if(pConf->BlockUnknownPoints && !pConf->pEngine->IsMapped(ultimate_event, SenderName))
	{
		Log.Warn("{}: Event from unmapped point: SenderName({}), SourcePort({}), {}({})",
			Name, SenderName, ultimate_event->GetSourcePort(), ToString(ultimate_event->GetEventType()), ultimate_event->GetIndex());
		(*pStatusCallback)(odc::CommandStatus::NOT_SUPPORTED);
		return;
	}

	//the status callback is called once the event is translated and any messages are delivered
	auto pToken = std::make_shared<FeedToken>();
	pToken->pStatusCallback = pStatusCallback;
	pConf->pEngine->Feed(ultimate_event, SenderName, {}, "", pToken, [pToken](bool ok){ pToken->TranslationDone(ok); });
}

void KafkaProducerPort::Send(TranslationEngine::Message&& msg)
{
	auto pToken = std::static_pointer_cast<FeedToken>(msg.Cookie);
	if(!pToken)
		pToken = std::make_shared<FeedToken>(); //emitted by a translator, and not for an event
	if(!pToken->TraceSource.empty())
	{
		Log.Trace("{} -> {}: {} {}: {}", pToken->TraceSource, Name, msg.Channel, std::string(msg.Key.begin(),msg.Key.end()), std::string(msg.Value.begin(),msg.Value.end()));
		return;
	}
	Send(msg.Channel, OctetStringBuffer(std::move(msg.Key)), OctetStringBuffer(std::move(msg.Value)), pToken);
}

void KafkaProducerPort::Send(const kafka::Topic& topic, const OctetStringBuffer& key_buffer, const OctetStringBuffer& val_buffer, const std::shared_ptr<FeedToken>& pToken)
{
	auto pProducer = std::atomic_load(&pKafkaProducer);
	if(!pProducer)
	{
		pToken->Failed = true;
		return;
	}
	KCP::ProducerRecord record(topic, kafka::Key(key_buffer.data(),key_buffer.size()), kafka::Value(val_buffer.data(), val_buffer.size()));

	++pToken->Pending;
	//(the producer can outlive the port, while it finishes sending: only log while the port's there)
	auto deliveryCb = [weak_self = weak_from_this(),this,key_buffer,val_buffer,pToken](const KCP::RecordMetadata& metadata, const kafka::Error& error)
				{
					auto self = weak_self.lock();
					if (!error)
					{
						if(self && Log.ShouldLog(spdlog::level::trace))
							Log.Trace("{}: Message delivered: {}", Name, metadata.toString());
						pToken->Delivered(true);
					}
					else
					{
						if(self)
							Log.Error("{}: Message failed to be delivered: {}: {}", Name, metadata.toString(), error.toString());
						pToken->Delivered(false);
					}
				};

	kafka::Error err;
	pProducer->send(record, deliveryCb, err);
	if(err)
	{
		Log.Error("{}: Failed to send message: {}", Name, err.toString());
		pToken->Delivered(false);
	}

	// Poll events (e.g. message delivery callback)
	try
	{
		pProducer->pollEvents(std::chrono::milliseconds::zero());
	}
	catch (const std::exception& e)
	{
		Log.Error("{}: Failed to poll events: {}", Name, e.what());
	}
}
