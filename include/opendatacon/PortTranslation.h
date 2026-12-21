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
 * PortTranslation.h
 *
 *  Wraps a TranslationEngine for a port. The outputs given say the direction: messages (events to protocol) and/or events (protocol to events).
 *
 *  With a strand, outputs are posted to it (holding the handler tracker, and dropped once that's gone): in order with the port's
 *  other calls, never inside the causing call. Without one they're called on whatever thread produced them, possibly in parallel.
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_PORTTRANSLATION_H
#define ODC_PORTTRANSLATION_H

#include <opendatacon/TranslationEngine.h>
#include <opendatacon/asio.h>
#include <atomic>
#include <memory>

namespace odc
{

class PortTranslation
{
public:
	using Direction = TranslationEngine::Direction;

	struct Outputs
	{
		TranslationEngine::MessageHandler Messages;
		TranslationEngine::EventHandler Events;
		TranslationEngine::ErrorHandler Errors;
	};

	static bool HasConfig(const Json::Value& config);

	//From a port's JSON config. Null if it doesn't define translation. Throws TranslationError if it does but the outputs are missing or invalid.
	static std::unique_ptr<PortTranslation> Create(const Json::Value& config, Outputs outputs, std::shared_ptr<strand_t> strand = nullptr, std::weak_ptr<void> tracker = {});
	//From parsed settings. Throws TranslationError if there are no outputs or the config is invalid.
	static std::unique_ptr<PortTranslation> Create(const TranslationSettings& settings, const PointTranslationMap& ptm, Outputs outputs, std::shared_ptr<strand_t> strand = nullptr, std::weak_ptr<void> tracker = {});
	~PortTranslation();

	Direction GetDirection() const { return direction; }

	//Inputs throw TranslationError if the engine doesn't support them, or it's closed
	bool IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName) const;
	void Feed(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName, const DynamicFields& dynamic = {}, const std::string& variant = {},
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	void FeedBatch(const std::vector<std::shared_ptr<const EventInfo>>& events, const std::string& SenderName, const DynamicFields& envelope, const std::string& variant,
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	bool FeedPayload(const std::string& Channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size,
		const std::string& variant = {}, std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	void Flush();

	//Flushes, then calls done (from any thread) once everything fed so far is processed and its outputs called
	void Drain(DoneCallback done);
	//No output after this (including what was posted); inputs throw. Call before the outputs become uncallable.
	void Close();

	const std::set<std::string>& Channels() const { return engine->Channels(); }
	std::set<std::string> PayloadVariants(const TranslationID& tid) const { return engine->PayloadVariants(tid); }
	bool AcceptsEvents() const { return engine->AcceptsEvents(); }

private:
	struct State;
	PortTranslation(std::unique_ptr<TranslationEngine> engine, Outputs outputs, std::shared_ptr<strand_t> strand, std::weak_ptr<void> tracker, Direction direction);
	void CheckEvents() const;
	void CheckPayloads() const;

	std::unique_ptr<TranslationEngine> engine;
	std::shared_ptr<State> state;
	Direction direction;
};

} //namespace odc

#endif // ODC_PORTTRANSLATION_H
