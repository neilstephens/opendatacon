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
 * Translation.h
 *
 *  Generic (de)serialisation of EventInfo to/from protocol messages and keys.
 *
 *  Serialisers and deserialisers push results to an output set at construction, so a stateful one (Lua) can hold
 *  inputs and emit later. Stateless codecs derive from the Sync* helpers, whose Feed() posts the work (to the
 *  codec's own strand or the io pool) and calls the output from there.
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_TRANSLATION_H
#define ODC_TRANSLATION_H

#include <opendatacon/asio.h>
#include <opendatacon/FieldModel.h>
#include <opendatacon/LogHelpers.h>
#include <opendatacon/util.h>
#include <cstdint>
#include <functional>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace odc
{

//How to treat keys shared by more than one (de)serialiser (STRICT is a macro in the Windows SDK, hence the names)
//	Strict:  config error
//	Warn:    warn, and the first one wins
//	Dynamic: keys may be non-static (evaluated per event, never cached), no clash detection,
//	         and unmatched keys fall back to the default deserialiser
enum class KeyClashDetection
{
	Strict,
	Warn,
	Dynamic
};

//Which side of a translation a (de)serialiser is for
enum class TranslationRole
{
	Payload,
	Key
};

//Port level translation options: defaults for every codec, which can override them
struct TranslationConfig
{
	//RFC 3339 in UTC if the options are empty
	DateTimeOptions DateTime;
	DataToStringMethod OctetStringFormat = DataToStringMethod::Base64;
	bool RegexEscapeTemplates = true;
	//Whether a stateless codec keeps output in input order (runs on its own strand, else in parallel on the io pool). Stateful codecs always keep order.
	bool PublishSequenceGuarantee = true;
	OnRangeError RangeErrorPolicy = OnRangeError::Error;
	//lists of <POINT:> fields that can identify a point (a codec can override). Empty: all of a codec's point fields.
	std::vector<std::vector<std::string>> PointIdentities;
	//the log the (de)serialisers log to
	std::string LogName = "opendatacon";

	ConvContext Conversion() const { return {OctetStringFormat, DateTime}; }
};

//What the key says about which point a message is for
struct PointIdentity
{
	EventType Type = EventType::BeforeRange;
	size_t Index = 0;
	std::optional<std::string> SourcePort;
	//the point's extra fields, a source for payload parts the message lacks
	std::shared_ptr<const ExtraPointFields> Fields;
};

//Resolves a point from the <POINT:name> field values captured from a message: a point's id is the tuple of values of a list of fields.
//Lists are in priority order; the first list whose fields the message all has finds the point.
struct PointResolver
{
	std::vector<std::vector<std::string>> Lists;
	//one index for each list
	std::vector<std::unordered_map<std::string,PointIdentity>> Indexes;

	//length prefixed, so ("AB","C") and ("A","BC") are different
	static std::string MakeKey(const std::vector<std::string>& values);
	//get returns null for a field the message lacks
	std::optional<PointIdentity> Resolve(const std::function<const std::string*(const std::string&)>& get) const;
};

//Passed to deserialisers along with the payload
struct KeyContext
{
	const uint8_t* Key = nullptr;
	size_t KeySize = 0;
	//Set when the key (made by a non-literal key serialiser) maps to exactly one point. Wins over the payload.
	std::optional<PointIdentity> Hint;
	//Set when the deserialiser has <POINT:name> fields that can identify the point (and there's no Hint).
	//The payload's identity (eg. <INDEX>, <EVENTTYPE>) wins over this.
	std::shared_ptr<const PointResolver> Resolver;
	//the FeedPayload() cookie; comes back in the EventsOut
	std::shared_ptr<void> Cookie;
};

//Where a message goes (filled in by the engine; translators only pass it on)
struct Route
{
	std::string Channel;
	std::vector<uint8_t> Key;
};

//What a serialiser is given, by const&: copy what you keep
struct SerialiseContext
{
	std::shared_ptr<const EventInfo> Event;
	std::string SenderName;
	std::shared_ptr<const TypedPointFields> PointFields;
	DynamicFields Dynamic;
	std::string Variant;
	//echoed in the message(s) that come from this context
	std::shared_ptr<const Route> MessageRoute;
	std::shared_ptr<void> Cookie;
};

struct MessageOut
{
	std::shared_ptr<const Route> MessageRoute;
	std::shared_ptr<void> Cookie;
	//if the translator made the key itself
	std::optional<std::vector<uint8_t>> Key;
	std::vector<uint8_t> Payload;
	std::string Variant;
};

struct EventsOut
{
	//the <DYN:x> values in the envelope
	DynamicFields Envelope;
	struct Item
	{
		std::shared_ptr<EventInfo> Event;
		DynamicFields Dynamic;
		//Called with the status once the event is published, so a codec can wait for a command's result
		std::function<void (CommandStatus)> OnStatus;
	};
	//in publish order; empty for an envelope-only message
	std::vector<Item> Items;
	//the input's KeyContext::Cookie; null if the events came later (eg. from a script)
	std::shared_ptr<void> Cookie;
};

using MessageSink = std::function<void (MessageOut&&)>;
using EventSink = std::function<void (EventsOut&&)>;
//per-input failures
using ErrorSink = std::function<void (const std::string&)>;
//Called when an input is processed, whether or not it made output. ok is false if it failed (the error output was called).
using DoneCallback = std::function<void (bool ok)>;

class IDeserialiser;

class ISerialiser
{
public:
	virtual ~ISerialiser() = default;
	//before the first use
	virtual void SetOutput(MessageSink sink, ErrorSink error) = 0;
	//0..n messages may result, now or later
	virtual void Feed(const SerialiseContext& context, DoneCallback done = nullptr) = 0;
	//items go in one message with the envelope
	virtual void FeedBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant, DoneCallback done = nullptr) = 0;
	//emit anything held back
	virtual void Flush() {}
	//Flushes, then calls done once everything fed before the call is processed and its outputs called
	virtual void Drain(DoneCallback done) { if(done) done(true);}
	//no output after this
	virtual void Shutdown() {}
	//Describes the first element that makes the output depend on more than the point identity (eg. <TIMESTAMP>); empty if static
	virtual std::string Analyse(SourceLookupMethod /*lookup*/) const { return ""; }
	//Makes the output immediately, for a key. Throws if the translator can't.
	virtual std::vector<uint8_t> SerialiseNow(const SerialiseContext& /*context*/) const
	{
		throw TranslationError("This translator can't make a key");
	}
	//Converts the point's extra fields for this codec at build time
	virtual std::shared_ptr<const TypedPointFields> TypePointFields(const ExtraPointFields& extra) const;
	//Variant names (excluding the base layout)
	virtual std::set<std::string> VariantNames() const { return {}; }
	//For a codec that is both (shared state), this as a deserialiser; else null
	virtual std::shared_ptr<IDeserialiser> AsDeserialiser() { return nullptr; }
};

class IDeserialiser
{
public:
	virtual ~IDeserialiser() = default;
	virtual void SetOutput(EventSink sink, ErrorSink error) = 0;
	//data is only valid for the call: copy what you keep
	virtual void Feed(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant = {}, DoneCallback done = nullptr) = 0;
	virtual void Flush() {}
	//As for ISerialiser
	virtual void Drain(DoneCallback done) { if(done) done(true);}
	virtual void Shutdown() {}
	//Lists of <POINT:name> fields that can identify a point, in priority order
	virtual std::vector<std::vector<std::string>> PointIdentities() const { return {}; }
	virtual std::set<std::string> VariantNames() const { return {}; }
	//For a codec that is both, this as a serialiser; else null
	virtual std::shared_ptr<ISerialiser> AsSerialiser() { return nullptr; }
};

class PostedWork; //runs the inputs of a stateless translator

//Base for stateless serialisers: implement the pure functions. Feed() posts the work.
class SyncSerialiser: public ISerialiser, public std::enable_shared_from_this<SyncSerialiser>
{
public:
	SyncSerialiser();
	void SetOutput(MessageSink sink, ErrorSink error) override;
	void Feed(const SerialiseContext& context, DoneCallback done = nullptr) final;
	void FeedBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant, DoneCallback done = nullptr) final;
	void Drain(DoneCallback done) override;
	void Shutdown() override;
	void SetPublishSequenceGuarantee(bool guarantee);
	std::vector<uint8_t> SerialiseNow(const SerialiseContext& context) const override;

protected:
	//Return nothing for no message; throw to fail the input
	virtual std::optional<std::vector<uint8_t>> Serialise(const SerialiseContext& context) const = 0;
	//Without an envelope, a message per item
	virtual std::vector<std::vector<uint8_t>> SerialiseBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant) const;

private:
	void FeedNow(const SerialiseContext& context, const DoneCallback& done);
	void FeedBatchNow(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant, const DoneCallback& done);
	MessageSink Sink;
	ErrorSink Error;
	std::shared_ptr<PostedWork> Work;
};

//Base for stateless deserialisers. Feed() posts the work with a copy of the input.
class SyncDeserialiser: public IDeserialiser, public std::enable_shared_from_this<SyncDeserialiser>
{
public:
	SyncDeserialiser();
	void SetOutput(EventSink sink, ErrorSink error) override;
	void Feed(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant = {}, DoneCallback done = nullptr) final;
	void Drain(DoneCallback done) override;
	void Shutdown() override;
	void SetPublishSequenceGuarantee(bool guarantee);

protected:
	//Throw to fail the message; an empty result means nothing in it
	virtual EventsOut Deserialise(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant) const = 0;

private:
	void FeedNow(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant, const DoneCallback& done);
	EventSink Sink;
	ErrorSink Error;
	std::shared_ptr<PostedWork> Work;
};

//A serialiser for a fixed key
class LiteralSerialiser: public SyncSerialiser
{
public:
	explicit LiteralSerialiser(std::vector<uint8_t> bytes): Bytes(std::move(bytes)) {}
protected:
	std::optional<std::vector<uint8_t>> Serialise(const SerialiseContext&) const override { return Bytes; }
private:
	const std::vector<uint8_t> Bytes;
};

//What a codec is made with
struct CodecEnv
{
	TranslationConfig Config;
	TranslationRole Role = TranslationRole::Payload;
	//merged: definition's, then reference's, then port's
	CodecParams Params;
	//where the definition came from, for messages
	std::string Origin;
};

//Registry/factory for codec types by name. Template, JSON, CBOR, Protobuf and Literal are built in;
//plugins register others (eg. Lua) before ports are built. A type can only be registered once.
class TranslationFactory
{
public:
	//definition: the codec's JSON object, with its "Type"
	using SerialiserCreator = std::function<std::shared_ptr<ISerialiser>(const Json::Value& definition, const CodecEnv&)>;
	using DeserialiserCreator = std::function<std::shared_ptr<IDeserialiser>(const Json::Value& definition, const CodecEnv&)>;

	//throws TranslationError if there's already a type of that name
	static void Register(const std::string& type, SerialiserCreator serialiser, DeserialiserCreator deserialiser);
	static bool IsRegistered(const std::string& type);

	//throw TranslationError on a bad definition or unregistered type
	static std::shared_ptr<ISerialiser> CreateSerialiser(const Json::Value& definition, const CodecEnv& env);
	static std::shared_ptr<IDeserialiser> CreateDeserialiser(const Json::Value& definition, const CodecEnv& env);
};

//Built-in codec definitions: "builtin:default-template", "builtin:default-json", "builtin:default-cbor"
const Json::Value* BuiltInCodec(const std::string& name);

} //namespace odc

#endif // ODC_TRANSLATION_H
