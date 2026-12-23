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
 * RecordingPort.h
 *
 * A test port that records the events it receives and can publish events.
 * Header-only, so the plugin and the test that uses it share the definition.
 */

#ifndef RECORDINGPORT_H_
#define RECORDINGPORT_H_

#include <opendatacon/DataPort.h>
#include <atomic>
#include <mutex>
#include <vector>

class RecordingPort: public odc::DataPort
{
public:
	struct Record
	{
		odc::EventType type;
		size_t index;
		std::string source;
		std::string sender;
		//an OctetString's bytes, or the payload as text
		std::string payload;
		odc::QualityFlags quality;
	};

	RecordingPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides):
		DataPort(aName, aConfFilename, aConfOverrides),
		id(++last_id)
	{}
	void Enable() override { enables++; enabled = true; }
	void Disable() override { disables++; enabled = false; }
	void Build() override {}
	void ProcessElements(const Json::Value& JSONRoot) override {}

	void Event(std::shared_ptr<const odc::EventInfo> event, const std::string& SenderName, odc::SharedStatusCallback_t pStatusCallback) override
	{
		{
			std::lock_guard<std::mutex> lck(mtx);
			std::string payload;
			if(event->GetEventType() == odc::EventType::OctetString)
			{
				auto buf = event->GetPayload<odc::EventType::OctetString>();
				payload.assign(static_cast<const char*>(buf.data()), buf.size());
			}
			else if(event->HasPayload())
				payload = event->GetPayloadString();
			records.push_back({event->GetEventType(), event->GetIndex(), event->GetSourcePort(), SenderName, std::move(payload), event->GetQuality()});
		}
		(*pStatusCallback)(odc::CommandStatus::SUCCESS);
	}
	using DataPort::Event;

	//lets a test tell this port from the NullPort that gets loaded in its place if the plugin can't be found
	const Json::Value GetCurrentState() const override
	{
		Json::Value state;
		state["RecordingPort"] = true;
		return state;
	}
	void Publish(std::shared_ptr<odc::EventInfo> event, odc::SharedStatusCallback_t pStatusCallback)
	{
		PublishEvent(event, pStatusCallback);
	}
	bool DemandedBy(const std::string& demander)
	{
		auto demands = GetDemands();
		return demands.count("") && demands.at("").count(demander) && demands.at("").at(demander);
	}
	std::vector<Record> Records() const
	{
		std::lock_guard<std::mutex> lck(mtx);
		return records;
	}
	//just the events of one type: other ports can publish connection state events at any time
	std::vector<Record> Records(odc::EventType type) const
	{
		std::vector<Record> matching;
		for(const auto& record : Records())
			if(record.type == type)
				matching.push_back(record);
		return matching;
	}
	void Clear()
	{
		std::lock_guard<std::mutex> lck(mtx);
		records.clear();
	}

	//tell instances apart even if a new one gets the address of a deleted one
	const size_t id;
	std::atomic_size_t enables{0};
	std::atomic_size_t disables{0};

private:
	inline static std::atomic_size_t last_id{0};
	mutable std::mutex mtx;
	std::vector<Record> records;
};

#endif /* RECORDINGPORT_H_ */
