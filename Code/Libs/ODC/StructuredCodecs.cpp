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
 * StructuredCodecs.cpp
 *
 *  The JSON and CBOR codecs. A layout makes a tree of data, which is encoded as JSON or CBOR, and a message is
 *  decoded to a tree and matched against the layout (see Layout.h).
 *
 *  Author: Neil Stephens
 */

#include "Codecs.h"
#include <cstdio>
#include <cstdlib>
#include <jsoncons/json.hpp>
#include <jsoncons_ext/cbor/cbor.hpp>

namespace odc
{

/*********************************************************************/
/*  JSON and CBOR, by jsoncons                                       */
/*********************************************************************/

namespace
{

//the shortest text that reads back as the same float
double ShortestFloat(float f)
{
	char buf[40];
	for(int precision = 1; precision <= 9; ++precision)
	{
		std::snprintf(buf, sizeof(buf), "%.*g", precision, static_cast<double>(f));
		if(std::strtof(buf, nullptr) == f)
			break;
	}
	return std::strtod(buf, nullptr);
}

void EmitScalar(jsoncons::json_visitor& out, const Value& v, const ConvContext& cc, bool bytes_as_text)
{
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				out.null_value();
			else if constexpr (std::is_same_v<T,bool>)
				out.bool_value(x);
			else if constexpr (std::is_same_v<T,int64_t>)
				out.int64_value(x);
			else if constexpr (std::is_same_v<T,uint64_t>)
				out.uint64_value(x);
			else if constexpr (std::is_same_v<T,double>)
				out.double_value(x);
			else if constexpr (std::is_same_v<T,float>)
				out.double_value(ShortestFloat(x));
			else if constexpr (std::is_same_v<T,std::string>)
				out.string_value(x);
			else if constexpr (std::is_same_v<T,Bytes>)
			{
				if(bytes_as_text)
					out.string_value(ValueToText(Value(x), cc));
				else
					out.byte_string_value(x);
			}
			else if constexpr (std::is_same_v<T,TimeValue>)
				out.uint64_value(x.Ms);
			else //enumerated values are text
				out.string_value(ValueToText(Value(x), cc));
		}, v);
}

void Emit(jsoncons::json_visitor& out, const Data& d, const ConvContext& cc, bool bytes_as_text)
{
	switch(d.Type)
	{
		case Data::Kind::Null:
			out.null_value();
			break;
		case Data::Kind::Scalar:
			EmitScalar(out, d.Scalar, cc, bytes_as_text);
			break;
		case Data::Kind::Array:
			out.begin_array();
			for(const auto& e : d.Elements)
				Emit(out, e, cc, bytes_as_text);
			out.end_array();
			break;
		case Data::Kind::Map:
			out.begin_object();
			for(const auto& [k, v] : d.Entries)
			{
				out.key(std::holds_alternative<std::string>(k) ? std::get<std::string>(k) : ValueToText(k, cc));
				Emit(out, v, cc, bytes_as_text);
			}
			out.end_object();
			break;
	}
}

Data FromJsoncons(const jsoncons::ojson& j)
{
	if(j.is_null())
		return Data::Null();
	if(j.is_bool())
		return Data::FromValue(j.as<bool>());
	if(j.is_int64())
		return Data::FromValue(j.as<int64_t>());
	if(j.is_uint64())
		return Data::FromValue(j.as<uint64_t>());
	if(j.is_double() || j.is_half())
		return Data::FromValue(j.as<double>());
	if(j.is_byte_string())
	{
		auto view = j.as_byte_string_view();
		return Data::FromValue(Bytes(view.begin(), view.end()));
	}
	if(j.is_string())
		return Data::FromValue(j.as<std::string>());
	if(j.is_array())
	{
		auto d = Data::NewArray();
		for(const auto& e : j.array_range())
			d.Elements.push_back(FromJsoncons(e));
		return d;
	}
	auto d = Data::NewMap();
	for(const auto& m : j.object_range())
		d.Entries.emplace_back(Value(std::string(m.key())), FromJsoncons(m.value()));
	return d;
}

}

Bytes EncodeJSON(const Data& data, const ConvContext& cc)
{
	std::string out;
	jsoncons::compact_json_string_encoder encoder(out);
	Emit(encoder, data, cc, true);
	encoder.flush();
	return Bytes(out.begin(), out.end());
}

Data DecodeJSON(const uint8_t* data, size_t size)
{
	try
	{
		return FromJsoncons(jsoncons::ojson::parse(std::string_view(reinterpret_cast<const char*>(data), size)));
	}
	catch(const std::exception& e)
	{
		throw TranslationError(std::string("The message isn't valid JSON: ") + e.what());
	}
}

Bytes EncodeCBOR(const Data& data, const ConvContext& cc)
{
	//through a tree, so that lengths are definite
	jsoncons::json_decoder<jsoncons::ojson> tree;
	Emit(tree, data, cc, false);
	tree.flush();
	Bytes out;
	jsoncons::cbor::encode_cbor(tree.get_result(), out);
	return out;
}

Data DecodeCBOR(const uint8_t* data, size_t size)
{
	try
	{
		return FromJsoncons(jsoncons::cbor::decode_cbor<jsoncons::ojson>(jsoncons::span<const uint8_t>(data, size)));
	}
	catch(const std::exception& e)
	{
		throw TranslationError(std::string("The message isn't valid CBOR: ") + e.what());
	}
}

/*********************************************************************/
/*  The codecs                                                       */
/*********************************************************************/

namespace
{

class JsonFormat: public IWireFormat
{
public:
	Bytes Encode(const Data& data, const ConvContext& cc) const override { return EncodeJSON(data, cc); }
	Data Decode(const uint8_t* data, size_t size) const override { return DecodeJSON(data, size); }
	bool HasDefaultLayout() const override { return true; }
};
class CborFormat: public IWireFormat
{
public:
	Bytes Encode(const Data& data, const ConvContext& cc) const override { return EncodeCBOR(data, cc); }
	Data Decode(const uint8_t* data, size_t size) const override { return DecodeCBOR(data, size); }
	bool HasDefaultLayout() const override { return true; }
};

//The codec's definition, with the default layout if it hasn't got one
Json::Value WithDefaultLayout(const Json::Value& def)
{
	if(def.isMember("Item") || def.isMember("Envelope") || def.isMember("Variants"))
		return def;
	auto with = def;
	const auto& dflt = DefaultEventLayoutDefinition();
	with["Item"] = dflt["Item"];
	if(!with.isMember("Fields"))
		with["Fields"] = Json::Value(Json::arrayValue);
	for(const auto& entry : dflt["Fields"])
	{
		bool have = false;
		for(const auto& mine : def.isMember("Fields") ? def["Fields"] : Json::Value(Json::arrayValue))
			have = have || (mine.isMember("$Alias") && mine["$Alias"] == entry["$Alias"]);
		if(!have)
			with["Fields"].append(entry);
	}
	return with;
}

struct StructuredSet
{
	std::shared_ptr<const IWireFormat> Wire;
	Json::Value Definition;
	CodecCommon Common;
	CodecLayouts Layouts;

	StructuredSet(const Json::Value& def, const CodecEnv& env, const WireFormatCreator& wire, bool reading):
		Wire(wire(def, env)),
		Definition(Wire->HasDefaultLayout() ? WithDefaultLayout(def) : def),
		Common(CodecCommon::Parse(Definition, env)),
		Layouts(CodecLayouts::Compile(Definition, Common, reading))
	{}

	Bytes Encode(const Data& d) const { return Wire->Encode(d, Common.Conversion); }
	Data Decode(const uint8_t* data, size_t size) const { return Wire->Decode(data, size); }
	std::set<std::string> VariantNames() const
	{
		std::set<std::string> names;
		for(const auto& [name, _] : Layouts.Variants)
			names.insert(name);
		return names;
	}
};

class StructuredSerialiser: public SyncSerialiser
{
public:
	StructuredSerialiser(const Json::Value& def, const CodecEnv& env, const WireFormatCreator& wire):
		Set(def, env, wire, false),
		Log(env.Config.LogName)
	{}

	std::string Analyse(SourceLookupMethod lookup) const override
	{
		auto check = [&](const CodecLayouts::Set& s)->std::string
				 {
					 std::string found;
					 if(s.Item)
						 found = FirstNonStaticField(*s.Item, lookup);
					 if(found.empty() && s.Envelope)
						 found = FirstNonStaticField(*s.Envelope, lookup);
					 return found;
				 };
		auto found = check(Set.Layouts.Base);
		for(const auto& [name, layouts] : Set.Layouts.Variants)
			if(found.empty())
				found = check(layouts);
		return found;
	}

	std::shared_ptr<const TypedPointFields> TypePointFields(const ExtraPointFields& extra) const override
	{
		return TypePointFieldsFor(Set.Common, Set.Layouts.PointSpecs, extra);
	}

	std::set<std::string> VariantNames() const override { return Set.VariantNames(); }

protected:
	std::optional<std::vector<uint8_t>> Serialise(const SerialiseContext& ctx) const override
	{
		std::vector<Data> items;
		items.push_back(WriteItem(ctx));
		return Wrap(ctx.Variant, items, ctx.Dynamic);
	}

	std::vector<std::vector<uint8_t>> SerialiseBatch(const std::vector<SerialiseContext>& batch, const DynamicFields& envelope, const std::string& variant) const override
	{
		if(!Set.Layouts.Get(variant).Envelope)
			return SyncSerialiser::SerialiseBatch(batch, envelope, variant);
		std::vector<Data> items;
		for(const auto& ctx : batch)
		{
			auto item_ctx = ctx;
			item_ctx.Variant = variant;
			items.push_back(WriteItem(item_ctx));
		}
		return {Wrap(variant, items, envelope)};
	}

private:
	WriteEnv MakeEnv() const
	{
		WriteEnv env;
		env.Common = &Set.Common;
		env.Warn = [this](const std::string& msg){ Log.Warn("{}", msg); };
		return env;
	}

	Data WriteItem(const SerialiseContext& ctx) const
	{
		const auto& layouts = Set.Layouts.Get(ctx.Variant);
		if(!layouts.Item)
			throw TranslationError("The codec has no Item layout" + (ctx.Variant.empty() ? std::string() : " for the variant '" + ctx.Variant + "'"));
		auto env = MakeEnv();
		env.Item = &ctx;
		auto item = WriteLayout(*layouts.Item, env);
		if(!item)
			throw TranslationError("The layout didn't make a value for the event");
		return std::move(*item);
	}

	Bytes Wrap(const std::string& variant, std::vector<Data>& items, const DynamicFields& dynamic) const
	{
		const auto& layouts = Set.Layouts.Get(variant);
		if(!layouts.Envelope)
			return Set.Encode(items.front());
		auto env = MakeEnv();
		env.EnvelopeDynamic = &dynamic;
		env.Items = &items;
		auto message = WriteLayout(*layouts.Envelope, env);
		if(!message)
			throw TranslationError("The envelope layout didn't make a value");
		return Set.Encode(*message);
	}

	const StructuredSet Set;
	LogHelpers Log;
};

class StructuredDeserialiser: public SyncDeserialiser
{
public:
	StructuredDeserialiser(const Json::Value& def, const CodecEnv& env, const WireFormatCreator& wire):
		Set(def, env, wire, true),
		Log(env.Config.LogName)
	{}

	std::vector<std::vector<std::string>> PointIdentities() const override
	{
		if(!Set.Common.PointIdentities.empty())
			return Set.Common.PointIdentities;
		if(Set.Layouts.PointFieldNames.empty())
			return {}
		;
		return {Set.Layouts.PointFieldNames};
	}

	std::set<std::string> VariantNames() const override { return Set.VariantNames(); }

protected:
	EventsOut Deserialise(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant) const override
	{
		auto message = Set.Decode(data, size);
		const auto& layouts = Set.Layouts.Get(variant);
		if(!layouts.Item)
			throw TranslationError("The codec has no Item layout" + (variant.empty() ? std::string() : " for the variant '" + variant + "'"));

		Captures envelope_captures;
		std::vector<const Data*> items;
		if(layouts.Envelope)
		{
			const Data* items_data = nullptr;
			auto env = MakeEnv(envelope_captures);
			env.ItemsData = &items_data;
			std::string why;
			if(!ReadLayout(*layouts.Envelope, &message, env, why))
				throw TranslationError("The message doesn't match the envelope: " + why);
			if(items_data && items_data->Type == Data::Kind::Array)
			{
				for(const auto& e : items_data->Elements)
					items.push_back(&e);
			}
			//an envelope without <ITEMS> is a message of its own (eg. a Sparkplug death): no events, only what the envelope captured
			else if(LayoutHasItems(*layouts.Envelope))
				throw TranslationError("The message has no items where the envelope has <ITEMS>");
			if(items.empty() && LayoutHasItems(*layouts.Envelope))
				throw TranslationError("There are no events in the message");
		}
		else
			items.push_back(&message);

		//a key's hint can only describe one point
		auto item_key = key;
		if(items.size() > 1)
			item_key.Hint.reset();

		EventsOut out;
		out.Envelope = DynamicOf(envelope_captures);
		for(const auto* item : items)
		{
			Captures captures;
			PointResolution resolution;
			if(Set.Layouts.HasSwitch)
			{
				//the point has to be known to decide a switch, so find it from what isn't in one first
				Captures first;
				ReadItem(layouts, item, first, nullptr);
				resolution = ResolvePoint(first, item_key, Log);
				PointIdentity identity;
				if(resolution.Point)
					identity = *resolution.Point;
				else
				{
					auto type = first.find("<EVENTTYPE>");
					auto et = type == first.end() ? std::nullopt : EventTypeFromValue(type->second);
					if(!et)
						throw TranslationError("A $Switch can't be decided: the message doesn't say which point it is for");
					identity.Type = *et;
				}
				ReadItem(layouts, item, captures, &identity);
			}
			else
			{
				ReadItem(layouts, item, captures, nullptr);
				resolution = ResolvePoint(captures, item_key, Log);
			}
			std::string error;
			auto event = AssembleEvent(captures, &envelope_captures, resolution, item_key, Set.Common, Log, error);
			if(!event)
				throw TranslationError("Failed to read the message: " + error);
			out.Items.push_back({event, DynamicOf(captures)});
		}
		return out;
	}

private:
	ReadEnv MakeEnv(Captures& captures) const
	{
		ReadEnv env;
		env.Common = &Set.Common;
		env.Out = &captures;
		env.Warn = [this](const std::string& msg){ Log.Warn("{}", msg); };
		return env;
	}

	void ReadItem(const CodecLayouts::Set& layouts, const Data* item, Captures& captures, const PointIdentity* point) const
	{
		auto env = MakeEnv(captures);
		env.Point = point;
		std::string why;
		if(!ReadLayout(*layouts.Item, item, env, why))
			throw TranslationError("The message doesn't match the layout: " + why);
	}

	const StructuredSet Set;
	LogHelpers Log;
};

}

namespace
{
const WireFormatCreator json_wire = [](const Json::Value&, const CodecEnv&){ return std::make_shared<JsonFormat>(); };
const WireFormatCreator cbor_wire = [](const Json::Value&, const CodecEnv&){ return std::make_shared<CborFormat>(); };
}

std::shared_ptr<ISerialiser> CreateJSONSerialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredSerialiser>(definition, env, json_wire);
}
std::shared_ptr<IDeserialiser> CreateJSONDeserialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredDeserialiser>(definition, env, json_wire);
}
namespace
{
const WireFormatCreator protobuf_wire = [](const Json::Value& def, const CodecEnv& env){ return CreateProtobufFormat(def, env); };
}

std::shared_ptr<ISerialiser> CreateProtobufSerialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredSerialiser>(definition, env, protobuf_wire);
}
std::shared_ptr<IDeserialiser> CreateProtobufDeserialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredDeserialiser>(definition, env, protobuf_wire);
}
std::shared_ptr<ISerialiser> CreateCBORSerialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredSerialiser>(definition, env, cbor_wire);
}
std::shared_ptr<IDeserialiser> CreateCBORDeserialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<StructuredDeserialiser>(definition, env, cbor_wire);
}

void RegisterStructuredCodec(const std::string& type, WireFormatCreator creator)
{
	TranslationFactory::Register(type,
		[creator](const Json::Value& def, const CodecEnv& env)->std::shared_ptr<ISerialiser> { return std::make_shared<StructuredSerialiser>(def, env, creator); },
		[creator](const Json::Value& def, const CodecEnv& env)->std::shared_ptr<IDeserialiser> { return std::make_shared<StructuredDeserialiser>(def, env, creator); });
}

} //namespace odc
