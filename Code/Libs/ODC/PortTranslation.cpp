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
 * PortTranslation.cpp
 *
 *  Author: Neil Stephens
 */

#include <opendatacon/PortTranslation.h>

namespace odc
{

struct PortTranslation::State
{
	std::atomic<bool> Closed{false};
	Outputs Out;
	std::shared_ptr<strand_t> Strand;
	std::weak_ptr<void> Tracker;

	//Runs f unless closed: on the strand if there is one
	template<typename F>
	static void Run(const std::shared_ptr<State>& self, F&& f)
	{
		if(!self->Strand)
		{
			if(!self->Closed)
				f();
			return;
		}
		//(not once the port's tracker is gone: the port is being destroyed)
		auto tracker = self->Tracker.lock();
		if(!tracker)
			return;
		self->Strand->post([self,f = std::forward<F>(f),tracker]() mutable
			{
				if(!self->Closed)
					f();
			});
	}
};

bool PortTranslation::HasConfig(const Json::Value& config)
{
	return TranslationEngine::HasConfig(config);
}

namespace
{
PortTranslation::Direction DirectionOf(const PortTranslation::Outputs& outputs)
{
	if(outputs.Messages && outputs.Events)
		return PortTranslation::Direction::Both;
	if(outputs.Messages)
		return PortTranslation::Direction::Forward;
	if(outputs.Events)
		return PortTranslation::Direction::Reverse;
	throw TranslationError("The port has translation config, but doesn't take the serialised messages or the deserialised events");
}
}

std::unique_ptr<PortTranslation> PortTranslation::Create(const Json::Value& config, Outputs outputs, std::shared_ptr<strand_t> strand, std::weak_ptr<void> tracker)
{
	if(!HasConfig(config))
		return nullptr;
	const auto direction = DirectionOf(outputs);
	return std::unique_ptr<PortTranslation>(new PortTranslation(TranslationEngine::CreateFromConfig(config, direction), std::move(outputs), std::move(strand), std::move(tracker), direction));
}

std::unique_ptr<PortTranslation> PortTranslation::Create(const TranslationSettings& settings, const PointTranslationMap& ptm, Outputs outputs, std::shared_ptr<strand_t> strand, std::weak_ptr<void> tracker)
{
	const auto direction = DirectionOf(outputs);
	return std::unique_ptr<PortTranslation>(new PortTranslation(TranslationEngine::Create(settings, ptm, direction), std::move(outputs), std::move(strand), std::move(tracker), direction));
}

PortTranslation::PortTranslation(std::unique_ptr<TranslationEngine> aEngine, Outputs outputs, std::shared_ptr<strand_t> strand, std::weak_ptr<void> tracker, Direction aDirection):
	engine(std::move(aEngine)),
	state(std::make_shared<State>()),
	direction(aDirection)
{
	state->Out = std::move(outputs);
	state->Strand = std::move(strand);
	state->Tracker = std::move(tracker);

	//the handlers hold the state, not the engine: so they never hold the last reference to it
	auto s = state;
	engine->SetOutputs(
		s->Out.Messages ? TranslationEngine::MessageHandler([s](TranslationEngine::Message&& msg)
			{
				State::Run(s, [s,msg = std::move(msg)]() mutable { s->Out.Messages(std::move(msg)); });
			}) : nullptr,
		s->Out.Events ? TranslationEngine::EventHandler([s](EventsOut&& events)
			{
				State::Run(s, [s,events = std::move(events)]() mutable { s->Out.Events(std::move(events)); });
			}) : nullptr,
		[s](const std::string& err)
		{
			if(s->Out.Errors)
				State::Run(s, [s,err]() { s->Out.Errors(err); });
		});
}

PortTranslation::~PortTranslation()
{
	Close();
}

void PortTranslation::Close()
{
	state->Closed = true;
}

void PortTranslation::CheckEvents() const
{
	if(state->Closed)
		throw TranslationError("The translation is closed");
	//(a codec that reads messages can take events too)
	if(!engine->AcceptsEvents())
		throw TranslationError("The port doesn't take serialised messages, so nothing here serialises events");
}

void PortTranslation::CheckPayloads() const
{
	if(state->Closed)
		throw TranslationError("The translation is closed");
	if(!(static_cast<uint8_t>(direction) & static_cast<uint8_t>(Direction::Reverse)))
		throw TranslationError("The port doesn't take deserialised events, so it can't deserialise");
}

bool PortTranslation::IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName) const
{
	CheckEvents();
	return engine->IsMapped(event, SenderName);
}

void PortTranslation::Feed(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName, const DynamicFields& dynamic, const std::string& variant,
	std::shared_ptr<void> cookie, DoneCallback done)
{
	CheckEvents();
	engine->Feed(event, SenderName, dynamic, variant, std::move(cookie), std::move(done));
}

void PortTranslation::FeedBatch(const std::vector<std::shared_ptr<const EventInfo>>& events, const std::string& SenderName, const DynamicFields& envelope, const std::string& variant,
	std::shared_ptr<void> cookie, DoneCallback done)
{
	CheckEvents();
	engine->FeedBatch(events, SenderName, envelope, variant, std::move(cookie), std::move(done));
}

bool PortTranslation::FeedPayload(const std::string& Channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size,
	const std::string& variant, std::shared_ptr<void> cookie, DoneCallback done)
{
	CheckPayloads();
	return engine->FeedPayload(Channel, key, key_size, value, value_size, variant, std::move(cookie), std::move(done));
}

void PortTranslation::Flush()
{
	engine->Flush();
}

void PortTranslation::Drain(DoneCallback done)
{
	engine->Drain(std::move(done));
}

} //namespace odc
