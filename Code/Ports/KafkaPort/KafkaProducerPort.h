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
 * KafkaProducerPort.h
 *
 *  Created on: 09/07/2024
 *      Author: Neil Stephens
 */

#ifndef KAFKAPRODUCERPORT_H
#define KAFKAPRODUCERPORT_H

#include "KafkaPort.h"
#include <kafka/KafkaProducer.h>
#include <opendatacon/IOTypes.h>
#include <opendatacon/TranslationEngine.h>
#include <atomic>

using namespace odc;
namespace KCP = kafka::clients::producer;

class KafkaProducerPort: public KafkaPort
{
public:
	KafkaProducerPort(const std::string& Name, const std::string& Filename, const Json::Value& Overrides)
		:KafkaPort(Name,Filename,Overrides,true){};
	virtual ~KafkaProducerPort(){};

	virtual void Build() override;
	virtual void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override;

protected:
	void PortUp() override;
	void PortDown() override;

private:
	//What an event that's being translated is waiting for: its messages to be delivered, and the translation to be done
	struct FeedToken
	{
		SharedStatusCallback_t pStatusCallback;
		//a message to log, in place of sending it (trace level)
		std::string TraceSource;
		std::atomic<int> Pending {0};
		std::atomic_bool Done {false};
		std::atomic_bool Failed {false};
		std::atomic_bool Errored {false};
		std::atomic_flag Finished = ATOMIC_FLAG_INIT;
		void Finish()
		{
			if(Finished.test_and_set())
				return;
			if(pStatusCallback)
				(*pStatusCallback)(Errored ? odc::CommandStatus::NOT_SUPPORTED : Failed ? odc::CommandStatus::DOWNSTREAM_FAIL : odc::CommandStatus::SUCCESS);
		}
		void TranslationDone(bool ok)
		{
			if(!ok)
				Errored = true;
			Done = true;
			if(Pending == 0)
				Finish();
		}
		void Delivered(bool ok)
		{
			if(!ok)
				Failed = true;
			if(--Pending == 0 && Done)
				Finish();
		}
	};

	void Send(TranslationEngine::Message&& msg);
	void Send(const kafka::Topic& topic, const OctetStringBuffer& key_buffer, const OctetStringBuffer& val_buffer, const std::shared_ptr<FeedToken>& pToken);

	//used from the threads that serialisers run on: use std::atomic_load
	std::shared_ptr<KCP::KafkaProducer> pKafkaProducer;
	//the port is down, and the producer is kept until what the serialisers have been given is sent
	std::atomic<bool> ProducerClosing {false};
	//counts the times the port goes down (on the state strand)
	uint64_t CloseEpoch = 0;
};

#endif // KAFKAPRODUCERPORT_H
