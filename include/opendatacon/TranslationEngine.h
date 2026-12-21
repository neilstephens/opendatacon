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
 * TranslationEngine.h
 *
 *  Point mapping + (de)serialisation for ports that translate EventInfo to/from keyed protocol messages.
 *
 *  A message has a channel (eg. topic), a key, and a value (payload).
 *    - Forward (ODC -> protocol): the point (source,index,type) determines the channel, key and payload codec.
 *    - Reverse (protocol -> ODC): the (channel,key) selects the deserialiser. The key may also identify the point
 *      (KeyContext::Hint), otherwise the payload does.
 *
 *  Results go to the outputs set with SetOutputs(), callable at any time from any thread (codecs can emit from timers).
 *
 *  Keys are static by default: generated once per point, cached, and hashed for the reverse lookup.
 *  KeyClashDetection::Dynamic relaxes this.
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_TRANSLATIONENGINE_H
#define ODC_TRANSLATIONENGINE_H

#include <opendatacon/Translation.h>
#include <json/json.h>
#include <map>
#include <set>
#include <tuple>

namespace odc
{

//Port level translation options (and defaults for points that don't override them)
struct TranslationSettings
{
	TranslationConfig Config;
	SourceLookupMethod PointTranslationSource = SourceLookupMethod::None;
	KeyClashDetection ClashDetection = KeyClashDetection::Warn;

	std::string DefaultChannel = "";

	//Codec definitions by name; a later definition replaces one of the same name
	std::map<std::string,Json::Value> Codecs;
	//Codec reference: a name, {"Codec" : name, "Params" : {...}}, or an inline definition. Null for the default.
	Json::Value DefaultPayloadCodec;
	Json::Value DefaultKeyCodec;
	//<PARAM:> values from the port's code. A name that the config also gives is an error.
	CodecParams PortParams;
};

using SourceID = std::string;
using PointIndex = size_t;
using TranslationID = std::tuple<SourceID,PointIndex,odc::EventType>;

//Per point overrides of the port level defaults
struct PointTranslationEntry
{
	bool override = false;
	std::optional<std::string> Channel;
	//codec references (null if the point uses the default)
	Json::Value PayloadCodec;
	Json::Value KeyCodec;
	ExtraPointFields ExtraFields;
};
using PointTranslationMap = std::map<TranslationID, PointTranslationEntry>;

//Parse the port level options (Codecs, DefaultPayloadCodec, DefaultKeyCodec, KeyClashDetection, PointTranslationSource,
//PointIdentities, OctetStringFormat, DateTimeOptions, RegexEscapeTemplates, OnRangeError, PublishSequenceGuarantee).
//Throws TranslationError if one is invalid.
void ParseTranslationSettings(const Json::Value& JSONRoot, TranslationSettings& settings);

//Called for each unrecognised member of a PointTranslationMap entry. Return true if handled, else it becomes an ExtraPointField.
using PointMemberHandler = std::function<bool (const std::string& member, const Json::Value& entry, PointTranslationEntry& pte)>;

//Parse the "PointTranslationMap" JSON member into ptm, merging with existing entries
void ParsePointTranslationMap(const Json::Value& JSON_PTM, PointTranslationMap& ptm, bool overriding, bool OverridesCreateNewPTMEntries, const std::string& LogName, const PointMemberHandler& handler = nullptr);

class TranslationEngine
{
public:
	enum class Direction: uint8_t { Forward = 1, Reverse = 2, Both = 3 };

	//Throws TranslationError on configuration errors
	static std::unique_ptr<TranslationEngine> Create(const TranslationSettings& settings, const PointTranslationMap& ptm, Direction direction);
	//From JSON: the ParseTranslationSettings() members, "DefaultChannel" and "PointTranslationMap" (entries may have a "Channel").
	//Throws TranslationError on configuration errors
	static std::unique_ptr<TranslationEngine> CreateFromConfig(const Json::Value& root, Direction direction);
	//Whether the JSON defines translation: it has a PointTranslationMap or DefaultPayloadCodec
	static bool HasConfig(const Json::Value& root);
	~TranslationEngine();

	struct Message
	{
		std::string Channel;
		std::vector<uint8_t> Key;
		std::vector<uint8_t> Value;
		std::string Variant;
		//the input's cookie
		std::shared_ptr<void> Cookie;
	};
	using MessageHandler = std::function<void (Message&&)>;
	using EventHandler = std::function<void (EventsOut&&)>;
	//An input failed: a message couldn't be read or an event couldn't be written
	using ErrorHandler = std::function<void (const std::string&)>;

	//Handlers are called from any thread. Until set, outputs are dropped (errors are logged).
	//They can hold the last reference to the engine: it's then destroyed on an io thread, never inside a handler.
	void SetOutputs(MessageHandler messages, EventHandler events, ErrorHandler errors);

	//Whether Feed() can be used: the engine writes events, or a codec reads messages and takes events
	bool AcceptsEvents() const;

	//Forward
	bool IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName) const;
	//0..n messages may result, now or later. done is called once the event is processed, whether or not there's a message.
	void Feed(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName, const DynamicFields& dynamic = {}, const std::string& variant = {},
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	//The events go in one message, to where the first event's point goes
	void FeedBatch(const std::vector<std::shared_ptr<const EventInfo>>& events, const std::string& SenderName, const DynamicFields& envelope, const std::string& variant,
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	//Asks translators to emit held events
	void Flush();
	//Flushes, then calls done (from any thread) once everything fed before the call is processed and its outputs called.
	//Stop the input before draining; destroying the engine drops unprocessed work. Continuing input can postpone done.
	void Drain(DoneCallback done);

	//Reverse
	//Returns false (and calls done) if there's no deserialiser for the channel and key; otherwise the events or an error go to the outputs.
	//A key hint is ignored for a payload with more than one event. The cookie comes back in the EventsOut.
	bool FeedPayload(const std::string& Channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size,
		const std::string& variant = {}, std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);

	//All the channels the engine knows about (the default, and any per-point ones)
	const std::set<std::string>& Channels() const;

	//Variants (excluding the base layout) of a point's codecs. An unmapped point has the default codecs.
	std::set<std::string> PayloadVariants(const TranslationID& tid) const;
	std::set<std::string> KeyVariants(const TranslationID& tid) const;

private:
	struct Impl;
	std::shared_ptr<Impl> pImpl;
	explicit TranslationEngine(std::shared_ptr<Impl> impl);
};

} //namespace odc

#endif // ODC_TRANSLATIONENGINE_H
