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
 * KafkaConsumerPort.cpp
 *
 *  Created on: 26/07/2024
 *      Author: Neil Stephens
 */

#include "KafkaConsumerPort.h"
#include "KafkaPort.h"
#include <opendatacon/PortTranslation.h>
#include "kafka/Types.h"
#include <opendatacon/asio.h>
#include <opendatacon/spdlog.h>
#include <kafka/KafkaConsumer.h>
#include <chrono>
#include <memory>
#include <cstddef>

void KafkaConsumerPort::Build()
{
	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());

	//resolve keys and build the deserialisers
	//events (from any codec, at any time) are published as they come
	auto weak_self = weak_from_this();
	PortTranslation::Outputs outputs;
	outputs.Events = [weak_self,this](EventsOut&& events)
			     {
				     if(auto self = weak_self.lock())
					     PublishEvents(std::move(events));
			     };
	outputs.Errors = [weak_self,this](const std::string& err)
			     {
				     if(auto self = weak_self.lock())
					     Log.Error("{}: Failed to translate a kafka record to events: {}", Name, err);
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

	if(!pConf->NativeKafkaProperties.contains("client.id"))
	{
		Log.Warn("{}: Consumer client.id is not set in the properties, this may cause issues when reloading/restarting (can't resume from the same offset)", Name);
	}

	//the port commits offsets itself, once records are fed to the codecs, so the client mustn't as well
	if(const auto auto_commit = pConf->NativeKafkaProperties.getProperty("enable.auto.commit"); auto_commit && (*auto_commit == "true" || *auto_commit == "1"))
		Log.Warn("{}: Consumer enable.auto.commit is true in the properties: ignoring it, as the port commits offsets itself once records are fed to the codecs", Name);
	pConf->NativeKafkaProperties.put("enable.auto.commit", "false");

	if(pConf->ShareKafkaClient)
	{
		Log.Error("{}: Consumer ports cannot share a KafkaClient.", Name);
		pConf->ShareKafkaClient = false;
	}

	//find all the topics we need to subscribe to
	mTopics = pConf->pEngine->Channels();
}

void KafkaConsumerPort::Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback)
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

	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());
	//a codec that reads the messages and takes events too (a script that has both) is given the events. (What it writes isn't sent.)
	if(!pConf->pEngine->AcceptsEvents())
	{
		(*pStatusCallback)(odc::CommandStatus::NOT_SUPPORTED);
		return;
	}
	pConf->pEngine->Feed(event,SenderName,{},"",nullptr,[pStatusCallback](bool ok)
		{
			(*pStatusCallback)(ok ? odc::CommandStatus::SUCCESS : odc::CommandStatus::NOT_SUPPORTED);
		});
}

void KafkaConsumerPort::BuildConsumer()
{
	try
	{
		auto pConsumer = KafkaPort::Build<KCC::KafkaConsumer>("Consumer");
		if(!pConsumer)
			throw std::runtime_error("Build<KCC::KafkaConsumer> returned nullptr");
		pKafkaConsumer = pConsumer;
	}
	catch(const std::exception& e)
	{
		Log.Error("{}: Failed to create Kafka Consumer: {}", Name, e.what());
		return;
	}
}

//Called by the consumer, from polling and subscribing on the strand, or from closing it, on any thread: weak_consumer is gone by then
void KafkaConsumerPort::RebalanceCallback(const std::weak_ptr<KCC::KafkaConsumer>& weak_consumer, kafka::clients::consumer::RebalanceEventType et, const kafka::TopicPartitions& tps)
{
	auto pConsumer = weak_consumer.lock();
	if(!pConsumer)
		return;
	Log.Debug("{}: Partitions {}: {}", Name, et == kafka::clients::consumer::RebalanceEventType::PartitionsAssigned ? "assigned" : "revoked", kafka::toString(tps));
	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());
	if(et == kafka::clients::consumer::RebalanceEventType::PartitionsRevoked)
	{
		//the new owner starts from the committed offsets, so commit what's been fed to the codecs (they finish it)
		kafka::TopicPartitionOffsets offsets;
		for(const auto& tp : tps)
		{
			auto it = FedOffsets.find(tp);
			if(it != FedOffsets.end())
			{
				offsets[tp] = it->second;
				FedOffsets.erase(it);
			}
		}
		if(!offsets.empty())
		{
			try
			{
				pConsumer->commitSync(offsets);
			}
			catch(const std::exception& e)
			{
				Log.Error("{}: Failed to commit offsets of the revoked partitions: {}", Name, e.what());
			}
		}
	}
	if(pConf->ConsumerFastForwardOffset != 0
	   && et == kafka::clients::consumer::RebalanceEventType::PartitionsAssigned)
	{
		Log.Info("{}: Fast forwarding consumer partitions by {} records", Name, pConf->ConsumerFastForwardOffset);
		try
		{
			//TODO: check what happens if the we seek past the end/beginning
			std::map<kafka::TopicPartition,kafka::Offset> offsets;
			if(pConf->ConsumerFastForwardOffset < 0)
				offsets = pConsumer->endOffsets(tps);
			else
				offsets = pConsumer->beginningOffsets(tps);
			for(const auto& [tp, offset] : offsets)
				pConsumer->seek(tp, offset+pConf->ConsumerFastForwardOffset);
		}
		catch(const std::exception& e)
		{
			Log.Error("{}: Failed to seek consumer partitions: {}", Name, e.what());
			return;
		}
	}
}

void KafkaConsumerPort::Subscribe()
{
	if(subscribed) return;
	//(there's none if it couldn't be built, or the port is going down)
	auto pConsumer = pKafkaConsumer;
	if(!pConsumer)
		return;
	try
	{
		//FIXME: this is blocking and throws on timeout!
		//(the consumer can outlive the port, while the codecs finish: its callbacks mustn't use a port that's gone)
		auto weak_self = weak_from_this();
		std::weak_ptr<KCC::KafkaConsumer> weak_consumer = pConsumer;
		pConsumer->subscribe(mTopics,[weak_self,weak_consumer,this](kafka::clients::consumer::RebalanceEventType et, const kafka::TopicPartitions& tps)
			{
				if(auto self = weak_self.lock())
					RebalanceCallback(weak_consumer,et,tps);
			});
		subscribed = true;
		PublishEvent(ConnectState::CONNECTED);
		pConsumer->resume();
	}
	catch(const std::exception& e)
	{
		Log.Error("{}: Failed to subscribe to topics: {}", Name, e.what());
	}
}

//only call this on the pStateSync strand
void KafkaConsumerPort::PortUp()
{
	if(pPollTimer || pKafkaConsumer)
		return;

	BuildConsumer();
	Subscribe();

	pPollTimer = odc::asio_service::Get()->make_steady_timer();
	PollBackoff_ms = 1;
	Poll(pPollTimer);
}

//only call this on the pStateSync strand
void KafkaConsumerPort::PortDown()
{
	if(!pPollTimer)
		return;

	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());
	pPollTimer.reset();
	auto pConsumer = std::move(pKafkaConsumer);
	pKafkaConsumer.reset();
	subscribed = false;
	FedOffsets.clear();
	//(none, if it couldn't be built)
	if(!pConsumer)
		return;
	//what's been fed to the codecs is finished and published before the consumer is closed (its offsets were committed when it was fed)
	pConf->pEngine->Drain([pConsumer](bool){});
}

//only call this on the pStateSync strand
void KafkaConsumerPort::Poll(std::weak_ptr<asio::steady_timer> wTimer)
{
	//Polling timer chain
	//	fires immediately if events returned, otherwise (nothing to read, or the codecs are behind) exponentially back off to MaxPollIntervalms

	auto pTimer = wTimer.lock();
	if(!pTimer)
		return;

	if(!subscribed)
		Subscribe();

	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());
	//if the codecs are behind, don't poll: that's the same as there being nothing to poll, and backs off in the same way
	const bool codecs_behind = RecordsInFlight >= pConf->MaxRecordsInFlight;

	//(the records go before the consumer: they mustn't outlive it, and this can be the last reference to it)
	auto pConsumer = pKafkaConsumer;
	std::vector<KCC::ConsumerRecord> Records;

	if(subscribed && pConsumer && !codecs_behind)
	{
		try
		{
			Records = pConsumer->poll(std::chrono::milliseconds::zero());
		}
		catch(const std::exception& e)
		{
			//(and back off, as for nothing to read: polling carries on)
			Log.Error("{}: Failed to poll records: {}", Name, e.what());
		}
	}

	auto poll_delay = std::chrono::milliseconds(PollBackoff_ms);
	if(Records.size() == 0)
	{
		PollBackoff_ms *= 2;
		if(PollBackoff_ms > pConf->MaxPollIntervalms)
			PollBackoff_ms = pConf->MaxPollIntervalms;
	}
	else
	{
		if(Log.ShouldLog(spdlog::level::trace))
			Log.Trace("{}: Polled {} records from Kafka", Name, Records.size());

		poll_delay = std::chrono::milliseconds(0);
		PollBackoff_ms = 1;
	}

	//once the records are fed to the codecs they're the codecs' to finish, so their offsets are committed
	kafka::TopicPartitionOffsets offsets;
	RecordsInFlight += Records.size();
	for(const auto& record : Records)
	{
		ProcessRecord(record);
		offsets[kafka::TopicPartition(record.topic(), record.partition())] = record.offset() + 1;
	}
	if(!offsets.empty())
	{
		for(const auto& [tp, offset] : offsets)
			FedOffsets[tp] = offset;
		try
		{
			pConsumer->commitAsync(offsets);
		}
		catch(const std::exception& e)
		{
			Log.Error("{}: Failed to async commit offsets: {}", Name, e.what());
		}
	}

	pTimer->expires_from_now(poll_delay);
	pTimer->async_wait(pStateSync->wrap([weak_self = weak_from_this(),this,wTimer](asio::error_code err)
		{
			if(auto self = weak_self.lock(); self && !err)
				Poll(wTimer);
		}));
}

void KafkaConsumerPort::ProcessRecord(const KCC::ConsumerRecord& record)
{
	auto pConf = static_cast<KafkaPortConf*>(this->pConf.get());

	//the engine looks up the deserialiser using the topic and key, and the events go to PublishEvents()
	auto weak_self = weak_from_this();
	bool matched = pConf->pEngine->FeedPayload(
		record.topic(),
		static_cast<const uint8_t*>(record.key().data()), record.key().size(),
		static_cast<const uint8_t*>(record.value().data()), record.value().size(),
		"",
		nullptr,
		[weak_self,this](bool)
		{
			if(auto self = weak_self.lock())
				--RecordsInFlight;
		});

	if(!matched)
		Log.Warn("{}: No deserialiser found for topic '{}' and key '{}'", Name, record.topic(), record.key().toString());
}

void KafkaConsumerPort::PublishEvents(EventsOut&& events)
{
	//a record can hold many events: publish them in order
	for(auto& item : events.Items)
	{
		//if the source port is not set, claim it
		if(item.Event->GetSourcePort().empty())
			item.Event->SetSource(Name);

		//the codec can wait for the result (of a command, say)
		if(item.OnStatus)
			PublishEvent(item.Event,std::make_shared<std::function<void (CommandStatus)>>(item.OnStatus));
		else
			PublishEvent(item.Event);
	}
}
