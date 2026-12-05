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
 * TestPorts.h
 *
 *  Created on: 05/06/2019
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef TESTPORTS_H_
#define TESTPORTS_H_

#include "../../../opendatacon/NullPort.h"
#include <mutex>
#include <vector>

namespace odc
{

class PublicPublishPort: public NullPort
{
public:
	PublicPublishPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides):
		NullPort(aName, aConfFilename, aConfOverrides)
	{}
	void PublicPublishEvent(std::shared_ptr<EventInfo> event, SharedStatusCallback_t pStatusCallback = std::make_shared<std::function<void (CommandStatus status)>>([] (CommandStatus status){}))
	{
		PublishEvent(event,pStatusCallback);
	}
};

class PayloadCheckPort: public NullPort
{
public:
	PayloadCheckPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides):
		NullPort(aName, aConfFilename, aConfOverrides)
	{}
	void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override
	{
		auto correct_payload = std::to_string(event->GetIndex())+"_"+
		                       event->GetSourcePort()+"_"+
		                       ToString(event->GetQuality())+"_"+
		                       std::to_string(event->GetTimestamp());
		if(event->GetEventType() == EventType::OctetString && ToString(event->GetPayload<EventType::OctetString>(),DataToStringMethod::Raw) == correct_payload)
		{
			(*pStatusCallback)(CommandStatus::SUCCESS);
			return;
		}

		(*pStatusCallback)(CommandStatus::FORMAT_ERROR);
	}
};

class AnalogCheckPort: public NullPort
{
public:
	AnalogCheckPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides, const double check):
		NullPort(aName, aConfFilename, aConfOverrides),
		check(check)
	{}
	void Event(std::shared_ptr<const EventInfo> event, const std::string&, SharedStatusCallback_t pStatusCallback) override
	{
		if(event->GetEventType() == EventType::Analog && event->GetPayload<EventType::Analog>() == check)
		{
			(*pStatusCallback)(CommandStatus::SUCCESS);
			return;
		}

		(*pStatusCallback)(CommandStatus::FORMAT_ERROR);
	}
private:
	const double check;
};

class RecordingPort: public NullPort
{
public:
	struct Record
	{
		EventType type;
		size_t index;
		std::string source;
		std::string sender;
		bool operator==(const Record& rhs) const
		{
			return type == rhs.type && index == rhs.index && source == rhs.source && sender == rhs.sender;
		}
	};

	RecordingPort(const std::string& aName, CommandStatus reply = CommandStatus::SUCCESS):
		NullPort(aName, "", Json::Value::nullSingleton()),
		reply(reply)
	{}
	using DataPort::Event;
	void Enable() override { enabled = true; }
	void Disable() override { enabled = false; }
	void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override
	{
		{
			std::lock_guard<std::mutex> lck(mtx);
			records.push_back({event->GetEventType(), event->GetIndex(), event->GetSourcePort(), SenderName});
			if(event->GetEventType() == EventType::ConnectState)
				state_demands.push_back(InDemand());
		}
		(*pStatusCallback)(reply);
	}
	std::vector<Record> Records() const
	{
		std::lock_guard<std::mutex> lck(mtx);
		return records;
	}
	size_t Count() const { return Records().size(); }
	//InDemand() as each ConnectState event arrived
	std::vector<bool> StateDemands() const
	{
		std::lock_guard<std::mutex> lck(mtx);
		return state_demands;
	}
	void Publish(std::shared_ptr<EventInfo> event, SharedStatusCallback_t pStatusCallback = nullptr)
	{
		PublishEvent(event,pStatusCallback);
	}
	void Clear()
	{
		std::lock_guard<std::mutex> lck(mtx);
		records.clear();
		state_demands.clear();
	}

	CommandStatus reply;
private:
	mutable std::mutex mtx;
	std::vector<Record> records;
	std::vector<bool> state_demands;
};

class CustomEventHandlerPort: public NullPort
{
private:
	std::function<void(std::shared_ptr<const EventInfo>, const std::string&, SharedStatusCallback_t)> CustomEvent;
public:
	explicit CustomEventHandlerPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides, decltype(CustomEvent) CEvent):
		NullPort(aName, aConfFilename, aConfOverrides),
		CustomEvent(CEvent)
	{}
	void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override
	{
		return CustomEvent(event,SenderName,pStatusCallback);
	}
};

}

#endif /* TESTPORTS_H_ */
