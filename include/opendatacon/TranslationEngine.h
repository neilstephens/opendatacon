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
 *  A message has a channel (eg. Kafka topic, MQTT topic), a key, and a value (payload).
 *    - Forward (ODC -> protocol): the point (source,index,type) determines the channel, key and payload codec.
 *    - Reverse (protocol -> ODC): the (channel,key) selects the deserialiser. The key may also say which point
 *      the message is for (see KeyContext::Hint), otherwise the payload does.
 *
 *  Results go to the outputs that are set with SetOutputs(), which may be called at any time, from any thread
 *  (a Lua codec can emit when a timer fires).
 *
 *  Keys are static by default: a point's key is generated once from its identity, cached, and hashed for the
 *  reverse lookup. KeyClashDetection::Dynamic relaxes this.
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

	//The codec definitions, by name. Layers of config add to them: a definition replaces one of the same name.
	std::map<std::string,Json::Value> Codecs;
	//A codec reference: a name, {"Codec" : name, "Params" : {...}}, or an inline definition. Null for the default.
	Json::Value DefaultPayloadCodec;
	Json::Value DefaultKeyCodec;
	//Parameters (<PARAM:>) that the port's code gives. A name that the config gives too is an error.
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

//Parse the port level options out of a JSON config. Recognised members:
//	Codecs, DefaultPayloadCodec, DefaultKeyCodec, KeyClashDetection, PointTranslationSource, PointIdentities,
//	OctetStringFormat, DateTimeOptions, RegexEscapeTemplates, OnRangeError, PublishSequenceGuarantee
//Throws TranslationError if one is invalid.
void ParseTranslationSettings(const Json::Value& JSONRoot, TranslationSettings& settings);

//Called for each member of a PointTranslationMap entry that the generic parser doesn't recognise.
//	Return true if the member was handled (otherwise it becomes an ExtraPointField).
using PointMemberHandler = std::function<bool (const std::string& member, const Json::Value& entry, PointTranslationEntry& pte)>;

//Parse the "PointTranslationMap" JSON member into ptm (merging with whatever is already there).
//	Entries are objects with "Index" or "Range", optionally "Source", PayloadCodec and KeyCodec
void ParsePointTranslationMap(const Json::Value& JSON_PTM, PointTranslationMap& ptm, bool overriding, bool OverridesCreateNewPTMEntries, const std::string& LogName, const PointMemberHandler& handler = nullptr);

class TranslationEngine
{
public:
	enum class Direction: uint8_t { Forward = 1, Reverse = 2, Both = 3 };

	//Resolves all keys and builds all (de)serialisers.
	//	Throws TranslationError on configuration errors
	static std::unique_ptr<TranslationEngine> Create(const TranslationSettings& settings, const PointTranslationMap& ptm, Direction direction);
	//Builds one from a JSON object: the members that ParseTranslationSettings() reads, "DefaultChannel" and "PointTranslationMap"
	//	(whose entries may have a "Channel"). It's what the C and Lua APIs use.
	//	Throws TranslationError on configuration errors
	static std::unique_ptr<TranslationEngine> CreateFromConfig(const Json::Value& root, Direction direction);
	//Whether a JSON object defines translation: it has a PointTranslationMap or DefaultPayloadCodec (points can only have codecs by one of them)
	//	(The other members of CreateFromConfig() are options, and a port can have them without translating.)
	static bool HasConfig(const Json::Value& root);
	~TranslationEngine();

	struct Message
	{
		std::string Channel;
		std::vector<uint8_t> Key;
		std::vector<uint8_t> Value;
		std::string Variant;
		//what the input to Feed() had
		std::shared_ptr<void> Cookie;
	};
	using MessageHandler = std::function<void (Message&&)>;
	using EventHandler = std::function<void (EventsOut&&)>;
	//An input failed: its message couldn't be read, or its event couldn't be written
	using ErrorHandler = std::function<void (const std::string&)>;

	//The handlers can be called at any time, from any thread. They can be set at any time, but until they are an output is dropped (an error is only logged).
	//	They can hold the last reference to the engine: it's then destroyed on an io thread, never inside a handler.
	void SetOutputs(MessageHandler messages, EventHandler events, ErrorHandler errors);

	//Whether Feed() has anything to give the events to: an engine for writing events, or one that has a codec that reads messages and takes events too
	bool AcceptsEvents() const;

	//Forward
	bool IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName) const;
	//0..n messages may result, now or later. done is called when the event has been processed, whether or not there's a message.
	void Feed(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName, const DynamicFields& dynamic = {}, const std::string& variant = {},
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	//The events go in one message (the codec needs an envelope), which goes where the first event's point goes
	void FeedBatch(const std::vector<std::shared_ptr<const EventInfo>>& events, const std::string& SenderName, const DynamicFields& envelope, const std::string& variant,
		std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);
	//Asks translators that hold events back to emit them
	void Flush();
	//Flushes, then calls done once everything that was fed before the call has been processed and its outputs called (from any thread).
	//	Use it when a port stops: stop the input first, then drain, then destroy the engine (destroying it drops what hasn't been processed).
	//	It's done when nothing is pending, so inputs that keep arriving can keep postponing it.
	void Drain(DoneCallback done);

	//Reverse
	//	Returns false if there's no deserialiser for the channel and key (and done is called). Otherwise the events (or an error) go to the outputs.
	//	A key hint can only describe one point, so it's ignored for a payload with more than one event.
	//	The cookie comes back in the EventsOut (so a port can tell which message the events are from).
	bool FeedPayload(const std::string& Channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size,
		const std::string& variant = {}, std::shared_ptr<void> cookie = nullptr, DoneCallback done = nullptr);

	//All the channels the engine knows about (the default, and any per-point ones)
	const std::set<std::string>& Channels() const;

	//The variants that the codecs of a point have (not including the base layout), for a port to check what it needs.
	//	A point that isn't mapped has the default codecs.
	std::set<std::string> PayloadVariants(const TranslationID& tid) const;
	std::set<std::string> KeyVariants(const TranslationID& tid) const;

private:
	struct Impl;
	std::shared_ptr<Impl> pImpl;
	explicit TranslationEngine(std::shared_ptr<Impl> impl);
};

} //namespace odc

#endif // ODC_TRANSLATIONENGINE_H
