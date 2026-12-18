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
 * TranslationTestHelpers.h
 *
 *  Author: Neil Stephens
 */

/*
 * TranslationTestHelpers.h
 *
 *  Helpers for the translation tests: building events and codecs, and driving an engine. Feeding is a post (the outputs are called
 *  later, from the io threads), so the harnesses wait for each input's done callback before they look at the outputs.
 */

#ifndef TRANSLATIONTESTHELPERS_H
#define TRANSLATIONTESTHELPERS_H

#include <opendatacon/TranslationEngine.h>
#include "Layout.h"
#include "ThreadPool.h"
#include <catch.hpp>
#include <chrono>
#include <future>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace odctest
{
using namespace odc;

//2023-11-14T22:13:20.123Z
constexpr msSinceEpoch_t TS = 1700000000123ULL;

//The translators post their work to the io pool, so something has to run it. (Scoped: other tests run the io service to completion themselves.)
class IoThreads: public ThreadPool
{
public:
	IoThreads(): ThreadPool(3) {}
};

//The threads are shared by the harnesses that exist at the same time, and stop when the last one goes (the work guard of one would keep the threads of another from stopping)
inline std::shared_ptr<IoThreads> AcquireIoThreads()
{
	static std::mutex mtx;
	static std::weak_ptr<IoThreads> current;
	std::scoped_lock lck(mtx);
	auto threads = current.lock();
	if(!threads)
	{
		threads = std::make_shared<IoThreads>();
		current = threads;
	}
	return threads;
}

//Waits for the done callback of an input (which is after its outputs). Throws if it doesn't come.
class DoneWaiter
{
public:
	DoneWaiter(): Future(Promise.get_future()) {}
	DoneCallback Callback()
	{
		return [this](bool ok){ Promise.set_value(ok); };
	}
	bool Wait()
	{
		if(Future.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
			throw std::runtime_error("The input wasn't finished");
		return Future.get();
	}
private:
	std::promise<bool> Promise;
	std::future<bool> Future;
};

inline Json::Value ParseJSON(const std::string& str)
{
	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(str);
	REQUIRE(Json::parseFromStream(builder, ss, &root, &errs));
	return root;
}

inline std::shared_ptr<EventInfo> MakeAnalog(size_t index, double value, const std::string& source = "SrcPort", msSinceEpoch_t ts = TS)
{
	auto event = std::make_shared<EventInfo>(EventType::Analog, index, source, QualityFlags::ONLINE, ts);
	event->SetPayload<EventType::Analog>(std::move(value));
	return event;
}

inline std::shared_ptr<EventInfo> MakeBinary(size_t index, bool value, const std::string& source = "SrcPort", msSinceEpoch_t ts = TS)
{
	auto event = std::make_shared<EventInfo>(EventType::Binary, index, source, QualityFlags::ONLINE, ts);
	event->SetPayload<EventType::Binary>(std::move(value));
	return event;
}

inline std::shared_ptr<EventInfo> MakeOctets(size_t index, const std::string& bytes)
{
	auto event = std::make_shared<EventInfo>(EventType::OctetString, index, "SrcPort", QualityFlags::ONLINE, TS);
	event->SetPayload<EventType::OctetString>(OctetStringBuffer(std::string(bytes)));
	return event;
}

inline std::shared_ptr<EventInfo> MakeCROB(size_t index, ControlCode code, uint8_t count = 1, uint32_t on_ms = 100, uint32_t off_ms = 100)
{
	auto event = std::make_shared<EventInfo>(EventType::ControlRelayOutputBlock, index, "SrcPort", QualityFlags::ONLINE, TS);
	ControlRelayOutputBlock crob;
	crob.functionCode = code;
	crob.count = count;
	crob.onTimeMS = on_ms;
	crob.offTimeMS = off_ms;
	event->SetPayload<EventType::ControlRelayOutputBlock>(std::move(crob));
	return event;
}

inline std::string Str(const std::vector<uint8_t>& v)
{
	return std::string(v.begin(), v.end());
}

inline std::string Hex(const std::vector<uint8_t>& v)
{
	return buf2hex(v.data(), v.size());
}

inline const uint8_t* RawBytes(const std::string& s)
{
	return reinterpret_cast<const uint8_t*>(s.data());
}

inline void CheckSameEvent(const std::shared_ptr<EventInfo>& got, const std::shared_ptr<EventInfo>& expected)
{
	REQUIRE(got);
	CHECK(got->GetEventType() == expected->GetEventType());
	CHECK(got->GetIndex() == expected->GetIndex());
	CHECK(got->GetQuality() == expected->GetQuality());
	CHECK(got->GetTimestamp() == expected->GetTimestamp());
	CHECK(got->GetSourcePort() == expected->GetSourcePort());
	CHECK(got->GetPayloadString() == expected->GetPayloadString());
}

inline PointTranslationMap ParsePTM(const std::string& json, const PointMemberHandler& handler = nullptr)
{
	PointTranslationMap ptm;
	ParsePointTranslationMap(ParseJSON(json), ptm, false, false, "opendatacon", handler);
	return ptm;
}

//Settings from the config members that a port has
inline TranslationSettings MakeSettings(const std::string& json = "{}")
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(json), s);
	return s;
}

//A codec made from a definition, whose output is collected
struct SerialiserHarness
{
	std::shared_ptr<IoThreads> Threads = AcquireIoThreads();
	std::shared_ptr<ISerialiser> Ser;
	//(the outputs of codecs that run in parallel are called at the same time)
	std::mutex Mutex;
	std::vector<MessageOut> Out;
	std::vector<std::string> Errors;
	TranslationConfig Config;

	explicit SerialiserHarness(const std::string& definition, const TranslationConfig& config = TranslationConfig(), const CodecParams& params = {},
		TranslationRole role = TranslationRole::Payload):
		Config(config)
	{
		CodecEnv env;
		env.Config = config;
		env.Role = role;
		env.Origin = "test";
		auto def = ParseJSON(definition);
		env.Params = ResolveCodecParams(def, Json::Value(), params, env.Origin);
		Ser = TranslationFactory::CreateSerialiser(def, env);
		Ser->SetOutput([this](MessageOut&& m){ std::scoped_lock lck(Mutex); Out.push_back(std::move(m)); },
			[this](const std::string& e){ std::scoped_lock lck(Mutex); Errors.push_back(e); });
	}

	//Feeds a batch and waits for it
	void FeedBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant = "")
	{
		DoneWaiter waiter;
		Ser->FeedBatch(items, envelope, variant, waiter.Callback());
		waiter.Wait();
	}

	SerialiseContext Context(const std::shared_ptr<const EventInfo>& event, const std::string& sender = "", const ExtraPointFields& extra = {},
		const DynamicFields& dyn = {}, const std::string& variant = "") const
	{
		SerialiseContext ctx;
		ctx.Event = event;
		ctx.SenderName = sender;
		ctx.PointFields = Ser->TypePointFields(extra);
		ctx.Dynamic = dyn;
		ctx.Variant = variant;
		return ctx;
	}

	//Feeds one event, and returns the one message (or throws if there's an error or not exactly one)
	std::string Serialise(const std::shared_ptr<const EventInfo>& event, const std::string& sender = "", const ExtraPointFields& extra = {},
		const DynamicFields& dyn = {}, const std::string& variant = "")
	{
		Out.clear();
		Errors.clear();
		DoneWaiter waiter;
		Ser->Feed(Context(event, sender, extra, dyn, variant), waiter.Callback());
		waiter.Wait();
		if(!Errors.empty())
			throw std::runtime_error(Errors.front());
		if(Out.size() != 1)
			throw std::runtime_error("Expected one message, got " + std::to_string(Out.size()));
		return Str(Out.front().Payload);
	}
	std::vector<uint8_t> SerialiseBytes(const std::shared_ptr<const EventInfo>& event, const std::string& sender = "", const ExtraPointFields& extra = {},
		const DynamicFields& dyn = {}, const std::string& variant = "")
	{
		Serialise(event, sender, extra, dyn, variant);
		return Out.front().Payload;
	}
};

struct DeserialiserHarness
{
	std::shared_ptr<IoThreads> Threads = AcquireIoThreads();
	std::shared_ptr<IDeserialiser> Des;
	std::mutex Mutex;
	std::vector<EventsOut> Out;
	std::vector<std::string> Errors;

	explicit DeserialiserHarness(const std::string& definition, const TranslationConfig& config = TranslationConfig(), const CodecParams& params = {})
	{
		CodecEnv env;
		env.Config = config;
		env.Origin = "test";
		auto def = ParseJSON(definition);
		env.Params = ResolveCodecParams(def, Json::Value(), params, env.Origin);
		Des = TranslationFactory::CreateDeserialiser(def, env);
		Des->SetOutput([this](EventsOut&& e){ std::scoped_lock lck(Mutex); Out.push_back(std::move(e)); },
			[this](const std::string& e){ std::scoped_lock lck(Mutex); Errors.push_back(e); });
	}

	//All the events of a message. Throws on an error.
	std::vector<std::shared_ptr<EventInfo>> Deserialise(const std::string& data, const KeyContext& key = KeyContext(), const std::string& variant = "")
	{
		Out.clear();
		Errors.clear();
		DoneWaiter waiter;
		Des->Feed(RawBytes(data), data.size(), key, variant, waiter.Callback());
		waiter.Wait();
		if(!Errors.empty())
			throw std::runtime_error(Errors.front());
		std::vector<std::shared_ptr<EventInfo>> events;
		for(auto& out : Out)
			for(auto& item : out.Items)
				events.push_back(item.Event);
		return events;
	}
	std::vector<std::shared_ptr<EventInfo>> Deserialise(const std::vector<uint8_t>& data, const KeyContext& key = KeyContext())
	{
		return Deserialise(Str(data), key);
	}
	//The first event, or null if there's an error
	std::shared_ptr<EventInfo> First(const std::string& data, const KeyContext& key = KeyContext())
	{
		try
		{
			auto events = Deserialise(data, key);
			return events.empty() ? nullptr : events.front();
		}
		catch(const std::exception&)
		{
			return nullptr;
		}
	}
};

//An engine whose outputs are collected, so that a stateless codec can be used like a function
class TestEngine
{
public:
	TestEngine(const TranslationSettings& s, const PointTranslationMap& ptm, TranslationEngine::Direction direction):
		Engine(TranslationEngine::Create(s, ptm, direction))
	{
		Engine->SetOutputs(
			[this](TranslationEngine::Message&& m){ std::scoped_lock lck(Mutex); Messages.push_back(std::move(m)); },
			[this](EventsOut&& e){ std::scoped_lock lck(Mutex); Events.push_back(std::move(e)); },
			[this](const std::string& e){ std::scoped_lock lck(Mutex); Errors.push_back(e); });
	}

	//Waits for everything that was fed to be processed
	void Drain()
	{
		DoneWaiter waiter;
		Engine->Drain(waiter.Callback());
		waiter.Wait();
	}

	bool IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& sender) const { return Engine->IsMapped(event, sender); }
	const std::set<std::string>& Channels() const { return Engine->Channels(); }

	//The one message, or throws if there's an error. Check Deferred() for no message.
	TranslationEngine::Message Serialise(const std::shared_ptr<const EventInfo>& event, const std::string& sender, const std::string& variant = "", const DynamicFields& dyn = {})
	{
		Messages.clear();
		Errors.clear();
		DoneWaiter waiter;
		Engine->Feed(event, sender, dyn, variant, nullptr, waiter.Callback());
		waiter.Wait();
		if(!Errors.empty())
			throw std::runtime_error(Errors.front());
		Deferred = Messages.empty();
		return Messages.empty() ? TranslationEngine::Message() : Messages.front();
	}

	//The events (in order) of a message. matched says whether there was a deserialiser. Errors has the reason if it fails.
	std::vector<std::shared_ptr<EventInfo>> DeserialiseAll(const std::string& channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size, bool* matched = nullptr)
	{
		Events.clear();
		Errors.clear();
		DoneWaiter waiter;
		auto m = Engine->FeedPayload(channel, key, key_size, value, value_size, "", nullptr, waiter.Callback());
		waiter.Wait();
		if(matched)
			*matched = m;
		std::vector<std::shared_ptr<EventInfo>> events;
		for(auto& out : Events)
			for(auto& item : out.Items)
				events.push_back(item.Event);
		return events;
	}
	std::shared_ptr<EventInfo> Deserialise(const std::string& channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size, bool* matched = nullptr)
	{
		auto events = DeserialiseAll(channel, key, key_size, value, value_size, matched);
		return events.empty() ? nullptr : events.front();
	}

	std::shared_ptr<IoThreads> Threads = AcquireIoThreads();
	std::unique_ptr<TranslationEngine> Engine;
	std::mutex Mutex;
	std::vector<TranslationEngine::Message> Messages;
	std::vector<EventsOut> Events;
	std::vector<std::string> Errors;
	bool Deferred = false;
};

} //namespace odctest

#endif // TRANSLATIONTESTHELPERS_H
