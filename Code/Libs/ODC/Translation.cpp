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
 * Translation.cpp
 *
 *  Author: Neil Stephens
 */

#include "Codecs.h"
#include <opendatacon/Translation.h>
#include "Layout.h"
#include <opendatacon/Platform.h>
#include <map>
#include <mutex>
#include <sstream>

namespace odc
{

/*********************************************************************/
/*  Point resolution                                                 */
/*********************************************************************/

std::string PointResolver::MakeKey(const std::vector<std::string>& values)
{
	std::string key;
	for(const auto& v : values)
	{
		key += std::to_string(v.size());
		key += ':';
		key += v;
	}
	return key;
}

std::optional<PointIdentity> PointResolver::Resolve(const std::function<const std::string*(const std::string&)>& get) const
{
	for(size_t i = 0; i < Lists.size(); ++i)
	{
		std::vector<std::string> values;
		for(const auto& name : Lists[i])
		{
			auto v = get(name);
			if(!v)
				break;
			values.push_back(*v);
		}
		if(values.size() != Lists[i].size() || values.empty())
			continue;
		auto it = Indexes[i].find(MakeKey(values));
		if(it == Indexes[i].end())
			return std::nullopt;
		return it->second;
	}
	return std::nullopt;
}

std::shared_ptr<const TypedPointFields> ISerialiser::TypePointFields(const ExtraPointFields& extra) const
{
	auto typed = std::make_shared<TypedPointFields>();
	for(const auto& [name, text] : extra)
		typed->emplace(name, text);
	return typed;
}

/*********************************************************************/
/*  Sync helpers                                                     */
/*********************************************************************/

void PostedWork::SetPublishSequenceGuarantee(bool guarantee)
{
	//(before the first input)
	Ordered = guarantee;
}

void PostedWork::Post(std::function<void (bool)> work)
{
	++Pending;
	auto run = [self = shared_from_this(), work = std::move(work)]()
		     {
			     work(self->Closed);
			     self->Complete();
		     };
	if(Ordered)
	{
		std::call_once(StrandMade, [this]{ Strand = std::shared_ptr<strand_t>(asio_service::Get()->make_strand().release(), [](strand_t* s){ delete s; }); });
		Strand->post(std::move(run));
	}
	else
		asio_service::Get()->post(std::move(run));
}

void PostedWork::Complete()
{
	if(--Pending == 0)
		FireWaiters();
}

void PostedWork::FireWaiters()
{
	std::vector<DoneCallback> waiters;
	{
		std::scoped_lock lck(Mutex);
		waiters.swap(Waiters);
	}
	for(auto& w : waiters)
		if(w)
			w(true);
}

void PostedWork::Drain(DoneCallback done)
{
	{
		std::scoped_lock lck(Mutex);
		Waiters.push_back(std::move(done));
	}
	if(Pending == 0)
		FireWaiters();
}

SyncSerialiser::SyncSerialiser(): Work(std::make_shared<PostedWork>()) {}
void SyncSerialiser::Drain(DoneCallback done) { Work->Drain(std::move(done)); }
void SyncSerialiser::Shutdown() { Work->Close(); }
void SyncSerialiser::SetPublishSequenceGuarantee(bool guarantee) { Work->SetPublishSequenceGuarantee(guarantee); }

void SyncSerialiser::SetOutput(MessageSink sink, ErrorSink error)
{
	Sink = std::move(sink);
	Error = std::move(error);
}

void SyncSerialiser::Feed(const SerialiseContext& context, DoneCallback done)
{
	Work->Post([self = shared_from_this(), context, done = std::move(done)](bool closed)
		{
			if(closed)
			{
				if(done)
					done(false);
				return;
			}
			self->FeedNow(context, done);
		});
}

void SyncSerialiser::FeedBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant, DoneCallback done)
{
	Work->Post([self = shared_from_this(), items, envelope, variant, done = std::move(done)](bool closed)
		{
			if(closed)
			{
				if(done)
					done(false);
				return;
			}
			self->FeedBatchNow(items, envelope, variant, done);
		});
}

void SyncSerialiser::FeedNow(const SerialiseContext& context, const DoneCallback& done)
{
	bool ok = true;
	try
	{
		if(auto out = Serialise(context))
			Sink(MessageOut{context.MessageRoute, context.Cookie, std::nullopt, std::move(*out), context.Variant});
	}
	catch(const std::exception& e)
	{
		ok = false;
		auto desc = context.Event ? " [" + ToString(context.Event->GetEventType()) + "(" + std::to_string(context.Event->GetIndex()) + ") from '"
		            + context.SenderName + "' (source '" + context.Event->GetSourcePort() + "')]" : std::string();
		Error(e.what() + desc);
	}
	if(done)
		done(ok);
}

void SyncSerialiser::FeedBatchNow(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant, const DoneCallback& done)
{
	bool ok = true;
	try
	{
		for(auto& out : SerialiseBatch(items, envelope, variant))
			Sink(MessageOut{items.empty() ? nullptr : items.front().MessageRoute, items.empty() ? nullptr : items.front().Cookie, std::nullopt, std::move(out), variant});
	}
	catch(const std::exception& e)
	{
		ok = false;
		Error(e.what());
	}
	if(done)
		done(ok);
}

std::vector<uint8_t> SyncSerialiser::SerialiseNow(const SerialiseContext& context) const
{
	auto out = Serialise(context);
	if(!out)
		throw TranslationError("The key serialiser didn't make a key");
	return std::move(*out);
}

std::vector<std::vector<uint8_t>> SyncSerialiser::SerialiseBatch(const std::vector<SerialiseContext>& items, const DynamicFields&, const std::string& variant) const
{
	std::vector<std::vector<uint8_t>> messages;
	for(const auto& item : items)
	{
		auto ctx = item;
		ctx.Variant = variant;
		if(auto out = Serialise(ctx))
			messages.push_back(std::move(*out));
	}
	return messages;
}

SyncDeserialiser::SyncDeserialiser(): Work(std::make_shared<PostedWork>()) {}
void SyncDeserialiser::Drain(DoneCallback done) { Work->Drain(std::move(done)); }
void SyncDeserialiser::Shutdown() { Work->Close(); }
void SyncDeserialiser::SetPublishSequenceGuarantee(bool guarantee) { Work->SetPublishSequenceGuarantee(guarantee); }

void SyncDeserialiser::SetOutput(EventSink sink, ErrorSink error)
{
	Sink = std::move(sink);
	Error = std::move(error);
}

void SyncDeserialiser::Feed(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant, DoneCallback done)
{
	//the input is only good for the call, so it's copied
	Work->Post([self = shared_from_this(), payload = std::vector<uint8_t>(data, data+size),
		      key_bytes = std::vector<uint8_t>(key.Key, key.Key + (key.Key ? key.KeySize : 0)), has_key = key.Key != nullptr,
		      hint = key.Hint, resolver = key.Resolver, cookie = key.Cookie, variant, done = std::move(done)](bool closed)
		{
			if(closed)
			{
				if(done)
					done(false);
				return;
			}
			KeyContext ctx;
			ctx.Key = has_key ? key_bytes.data() : nullptr;
			ctx.KeySize = key_bytes.size();
			ctx.Hint = hint;
			ctx.Resolver = resolver;
			ctx.Cookie = cookie;
			self->FeedNow(payload.data(), payload.size(), ctx, variant, done);
		});
}

void SyncDeserialiser::FeedNow(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant, const DoneCallback& done)
{
	bool ok = true;
	try
	{
		auto events = Deserialise(data, size, key, variant);
		events.Cookie = key.Cookie;
		//(a message with only an envelope has no events, but its <DYN:> values)
		if(events.Items.empty() && events.Envelope.empty())
		{
			ok = false;
			Error("There are no events in the message");
		}
		else
			Sink(std::move(events));
	}
	catch(const std::exception& e)
	{
		ok = false;
		Error(e.what());
	}
	if(done)
		done(ok);
}

/*********************************************************************/
/*  Built in codecs                                                  */
/*********************************************************************/

namespace
{
Json::Value ParseJson(const std::string& text)
{
	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(text);
	if(!Json::parseFromStream(builder, ss, &root, &errs))
		throw std::logic_error("Bad built in codec: " + errs);
	return root;
}

const char* default_fields = R"([
	{"$Alias" : "EVENTTYPE_NUMBER", "$Field" : "<EVENTTYPE>", "$As" : "Integer"},
	{"$Alias" : "DATETIME_TEXT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"},
	{"$Alias" : "QUALITY_NUMBER", "$Field" : "<QUALITY>", "$As" : "Integer"}
])";
}

const Json::Value& DefaultEventLayoutDefinition()
{
	static const Json::Value layout = ParseJson(std::string(R"({
	"Item" :
	{
		"EventType" : "<EVENTTYPE>", "NumericEventType" : "<EVENTTYPE_NUMBER>", "Index" : "<INDEX>", "Description" : "<POINT:Name>",
		"Timestamp" : "<TIMESTAMP>", "DateTime" : "<DATETIME_TEXT>", "Quality" : "<QUALITY>", "NumericQuality" : "<QUALITY_NUMBER>",
		"Payload" : "<PAYLOAD>", "SourcePort" : "<SOURCEPORT>", "SenderName" : "<SENDERNAME>"
	},
	"Fields" : )") + default_fields + "}");
	return layout;
}

const Json::Value* BuiltInCodec(const std::string& name)
{
	static const std::map<std::string,Json::Value> codecs = []
										  {
											  std::map<std::string,Json::Value> m;
											  auto json = ParseJson(std::string(R"({"Type" : "Template", "Fields" : )") + default_fields + "}");
											  json["Template"] = "\n{\n"
											                     "\t\"EventType\": \"<EVENTTYPE>\",\n"
											                     "\t\"NumericEventType\": <EVENTTYPE_NUMBER>,\n"
											                     "\t\"Index\": <INDEX>,\n"
											                     "\t\"Description\": \"<POINT:Name>\",\n"
											                     "\t\"Timestamp\": <TIMESTAMP>,\n"
											                     "\t\"DateTime\": \"<DATETIME_TEXT>\",\n"
											                     "\t\"Quality\": \"<QUALITY>\",\n"
											                     "\t\"NumericQuality\": <QUALITY_NUMBER>,\n"
											                     "\t\"Payload\": <PAYLOAD>,\n"
											                     "\t\"SourcePort\": \"<SOURCEPORT>\",\n"
											                     "\t\"SenderName\": \"<SENDERNAME>\"\n"
											                     "}\n";
											  m["builtin:default-template"] = json;
											  auto cbor = DefaultEventLayoutDefinition();
											  cbor["Type"] = "CBOR";
											  m["builtin:default-cbor"] = cbor;
											  auto structured = DefaultEventLayoutDefinition();
											  structured["Type"] = "JSON";
											  m["builtin:default-json"] = structured;
											  //Sparkplug B payloads. The points need a Name, and the type of their value: DataType (Int32, Float, Double, Boolean or String),
											  //	DataTypeId (the Sparkplug number of that type) and an optional Alias. The variants are birth and data (for a device's points), and for the
											  //	node: nbirth, death (what its will is) and ncmd (a rebirth request, with rebirth true). A message of the node variants is made from any point's event (the event is ignored),
											  //	and is read with the variant (a message that has only an envelope has no events, but gives its <DYN:> values: seq and bdSeq).
											  m["builtin:sparkplug_b"] = ParseJson(R"({
	"Type" : "Protobuf",
	"DescriptorSet" : "builtin:sparkplug_b",
	"Message" : "org.eclipse.tahu.protobuf.Payload",
	"Envelope" : { "timestamp" : "<NOW>", "seq" : "<DYN:seq>", "metrics" : "<ITEMS>" },
	"Fragments" :
	{
		"value" : { "$Switch" : "<POINT:DataType>", "$Cases" :
			{
				"Int32"   : { "int_value"     : { "$Field" : "<PAYLOAD>", "$As" : "Int32Bits" } },
				"Float"   : { "float_value"   : "<PAYLOAD>" },
				"Double"  : { "double_value"  : "<PAYLOAD>" },
				"Boolean" : { "boolean_value" : "<PAYLOAD>" },
				"String"  : { "string_value"  : "<PAYLOAD>" }
			} },
		"quality" : { "keys" : ["Quality"], "values" : [ { "type" : 3, "int_value" : "<QUALITY>" } ] }
	},
	"Item" : { "alias" : "<POINT:Alias>", "timestamp" : "<TIMESTAMP>", "properties" : { "$Ref" : "quality" }, "value" : { "$Ref" : "value" } },
	"Variants" :
	{
		"birth" : { "Item" : { "name" : "<POINT:Name>", "alias" : "<POINT:Alias>", "datatype" : "<POINT:DataTypeId>",
			"timestamp" : "<TIMESTAMP>", "properties" : { "$Ref" : "quality" }, "value" : { "$Ref" : "value" } } },
		"data" : { "Item" : { "alias" : "<POINT:Alias>", "timestamp" : "<TIMESTAMP>", "properties" : { "$Ref" : "quality" }, "value" : { "$Ref" : "value" } } },
		"death" : { "Envelope" : { "timestamp" : "<NOW>", "metrics" : [ { "name" : "bdSeq", "datatype" : 4, "long_value" : "<DYN:bdSeq>" } ] } },
		"nbirth" : { "Envelope" : { "timestamp" : "<NOW>", "seq" : "<DYN:seq>", "metrics" : [ { "name" : "bdSeq", "datatype" : 4, "long_value" : "<DYN:bdSeq>" },
			{ "name" : "Node Control/Rebirth", "datatype" : 11, "boolean_value" : false } ] } },
		"ncmd" : { "Envelope" : { "timestamp" : "<NOW>", "metrics" : [ { "name" : "Node Control/Rebirth", "datatype" : 11, "boolean_value" : "<DYN:rebirth>" } ] } }
	},
	"PointIdentities" : [ ["Alias"], ["Name"] ]
})");
											  //The topics: spBv1.0/<group>/<DBIRTH|DDATA>/<node>/<device>, and for the node variants spBv1.0/<group>/<NBIRTH|NDEATH|NCMD>/<node>. Give the Group and Node as parameters.
											  m["builtin:sparkplug_b-topic"] = ParseJson(R"({
	"Type" : "Template",
	"RequiredParams" : ["Group", "Node"],
	"Variants" :
	{
		"birth" : { "Template" : "spBv1.0/<PARAM:Group>/DBIRTH/<PARAM:Node>/<POINT:Device>" },
		"data"  : { "Template" : "spBv1.0/<PARAM:Group>/DDATA/<PARAM:Node>/<POINT:Device>" },
		"nbirth" : { "Template" : "spBv1.0/<PARAM:Group>/NBIRTH/<PARAM:Node>" },
		"death"  : { "Template" : "spBv1.0/<PARAM:Group>/NDEATH/<PARAM:Node>" },
		"ncmd"   : { "Template" : "spBv1.0/<PARAM:Group>/NCMD/<PARAM:Node>" }
	}
})");
											  return m;
										  }();
	auto it = codecs.find(name);
	return it == codecs.end() ? nullptr : &it->second;
}

/*********************************************************************/
/*  Factory                                                          */
/*********************************************************************/

namespace
{
struct Registry
{
	std::mutex Mutex;
	std::map<std::string,TranslationFactory::SerialiserCreator> Serialisers;
	std::map<std::string,TranslationFactory::DeserialiserCreator> Deserialisers;
	std::map<std::string,module_ptr> Modules;
};
Registry& GetRegistry()
{
	//Deliberately leaked. The creators are code that lives in (possibly dynamically loaded) modules,
	//	which may be unloaded before static destruction.
	static Registry& registry = *[]
	{
		auto reg = new Registry;
		reg->Serialisers["Template"] = CreateTemplateSerialiser;
		reg->Deserialisers["Template"] = CreateTemplateDeserialiser;
		reg->Serialisers["JSON"] = CreateJSONSerialiser;
		reg->Deserialisers["JSON"] = CreateJSONDeserialiser;
		reg->Serialisers["CBOR"] = CreateCBORSerialiser;
		reg->Deserialisers["CBOR"] = CreateCBORDeserialiser;
		reg->Serialisers["Protobuf"] = CreateProtobufSerialiser;
		reg->Deserialisers["Protobuf"] = CreateProtobufDeserialiser;
		reg->Serialisers["Literal"] = CreateLiteralSerialiser;
		reg->Deserialisers["Literal"] = [](const Json::Value&, const CodecEnv&)->std::shared_ptr<IDeserialiser>
							  {
								  throw TranslationError("A Literal codec can't read messages");
							  };
		return reg;
	}();
	return registry;
}

//Codec types that are implemented by a library that's loaded when one is first needed: type, library, function that registers it
struct LazyType
{
	const char* Type;
	const char* Library;
	const char* Function;
};
const LazyType lazy_types[] =
{
	{"Lua", "LuaWrappers", "RegisterLuaTranslation"},
};

//Loads the library that has a type, and lets it register. Returns whether the type is then registered.
bool TryLoad(const std::string& type)
{
	auto& reg = GetRegistry();
	const LazyType* lazy = nullptr;
	for(const auto& l : lazy_types)
		if(type == l.Type)
			lazy = &l;
	if(!lazy)
		return false;
	{
		std::scoped_lock lck(reg.Mutex);
		if(reg.Serialisers.count(type))
			return true;
		if(reg.Modules.count(lazy->Library))
			return false; //already tried
	}
	//don't hold the lock while loading, because registering needs it
	auto handle = LoadModule(GetLibFileName(lazy->Library));
	{
		std::scoped_lock lck(reg.Mutex);
		reg.Modules[lazy->Library] = handle;
	}
	if(!handle)
		return false;
	auto register_func = reinterpret_cast<void (*)()>(LoadSymbol(handle, lazy->Function));
	if(!register_func)
		return false;
	register_func();
	std::scoped_lock lck(reg.Mutex);
	return reg.Serialisers.count(type) > 0;
}

template <typename Creator>
Creator Find(std::map<std::string,Creator>& creators, const std::string& type)
{
	auto& reg = GetRegistry();
	{
		std::scoped_lock lck(reg.Mutex);
		auto it = creators.find(type);
		if(it != creators.end())
			return it->second;
	}
	if(TryLoad(type))
	{
		std::scoped_lock lck(reg.Mutex);
		auto it = creators.find(type);
		if(it != creators.end())
			return it->second;
	}
	return nullptr;
}

std::string Unavailable(const std::string& type)
{
	for(const auto& l : lazy_types)
		if(type == l.Type)
			return std::string(type) + " translation isn't available: the " + GetLibFileName(l.Library) + " library couldn't be loaded";
	return "There's no codec type '" + type + "'";
}

std::string TypeOf(const Json::Value& def)
{
	if(!def.isObject() || !def.isMember("Type") || !def["Type"].isString())
		throw TranslationError("A codec definition needs a Type");
	return def["Type"].asString();
}
}

void TranslationFactory::Register(const std::string& type, SerialiserCreator serialiser, DeserialiserCreator deserialiser)
{
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	reg.Serialisers[type] = std::move(serialiser);
	reg.Deserialisers[type] = std::move(deserialiser);
}

bool TranslationFactory::IsRegistered(const std::string& type)
{
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	return reg.Serialisers.count(type) > 0;
}

bool TranslationFactory::IsAvailable(const std::string& type)
{
	return IsRegistered(type) || TryLoad(type);
}

namespace
{
bool Guarantee(const Json::Value& definition, const CodecEnv& env)
{
	return definition.isMember("PublishSequenceGuarantee") ? definition["PublishSequenceGuarantee"].asBool() : env.Config.PublishSequenceGuarantee;
}
}

std::shared_ptr<ISerialiser> TranslationFactory::CreateSerialiser(const Json::Value& definition, const CodecEnv& env)
{
	auto type = TypeOf(definition);
	auto creator = Find(GetRegistry().Serialisers, type);
	if(!creator)
		throw TranslationError(Unavailable(type));
	auto pSer = creator(definition, env);
	if(!pSer)
		throw TranslationError("Failed to create the " + type + " serialiser");
	if(auto pSync = std::dynamic_pointer_cast<SyncSerialiser>(pSer))
		pSync->SetPublishSequenceGuarantee(Guarantee(definition, env));
	return pSer;
}

std::shared_ptr<IDeserialiser> TranslationFactory::CreateDeserialiser(const Json::Value& definition, const CodecEnv& env)
{
	auto type = TypeOf(definition);
	auto creator = Find(GetRegistry().Deserialisers, type);
	if(!creator)
		throw TranslationError(Unavailable(type));
	auto pDes = creator(definition, env);
	if(!pDes)
		throw TranslationError("Failed to create the " + type + " deserialiser");
	if(auto pSync = std::dynamic_pointer_cast<SyncDeserialiser>(pDes))
		pSync->SetPublishSequenceGuarantee(Guarantee(definition, env));
	return pDes;
}

} //namespace odc
