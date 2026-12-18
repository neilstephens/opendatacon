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
 * Layout.cpp
 *
 *  Compiling, writing and reading layouts, and making events from what was read.
 *
 *  Author: Neil Stephens
 */

#include "Layout.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <regex>
#include <set>

namespace odc
{

/*********************************************************************/
/*  Data                                                             */
/*********************************************************************/

namespace
{
bool ValuesEqual(const Value& a, const Value& b)
{
	if(a.index() == b.index())
	{
		if(auto fa = std::get_if<float>(&a))
			return *fa == std::get<float>(b);
		return a == b;
	}
	Value x, y;
	if(ConvertValue(a, FieldType::Double, x, OnRangeError::Error, {}).Ok() && ConvertValue(b, FieldType::Double, y, OnRangeError::Error, {}).Ok()
	   && !std::holds_alternative<std::string>(a) && !std::holds_alternative<std::string>(b))
		return std::get<double>(x) == std::get<double>(y);
	return false;
}
}

const Data* Data::Find(const Value& key) const
{
	if(Type != Kind::Map)
		return nullptr;
	for(const auto& [k, v] : Entries)
		if(ValuesEqual(k, key))
			return &v;
	return nullptr;
}

/*********************************************************************/
/*  Codec common options, and fields                                 */
/*********************************************************************/

namespace
{

Value JsonToValue(const Json::Value& j, const std::string& what)
{
	if(j.isBool()) return j.asBool();
	if(j.isInt64()) return j.asInt64();
	if(j.isUInt64()) return j.asUInt64();
	if(j.isDouble()) return j.asDouble();
	if(j.isString()) return j.asString();
	if(j.isNull()) return std::monostate();
	throw TranslationError(what + " has to be a boolean, number or text");
}

OnRangeError ParseRangePolicy(const Json::Value& j, const std::string& what)
{
	auto s = j.asString();
	if(s == "Error") return OnRangeError::Error;
	if(s == "Clamp") return OnRangeError::Clamp;
	if(s == "Default") return OnRangeError::Default;
	throw TranslationError(what + " has to be Error, Clamp or Default, not '" + s + "'");
}

IfAbsent ParseIfAbsent(const Json::Value& j)
{
	IfAbsent ia;
	ia.Given = true;
	if(j.isString())
	{
		auto s = j.asString();
		if(s == "Omit") ia.What = IfAbsent::Action::Omit;
		else if(s == "Null") ia.What = IfAbsent::Action::Null;
		else if(s == "Error") ia.What = IfAbsent::Action::Error;
		else throw TranslationError("$IfAbsent has to be Omit, Null, Error or {\"Default\" : ...}, not '" + s + "'");
		return ia;
	}
	if(j.isObject() && j.isMember("Default"))
	{
		ia.What = IfAbsent::Action::Default;
		const auto& d = j["Default"];
		if(d.isString())
			if(auto ref = ParsePlaceholder(d.asString()))
			{
				ia.From = ref;
				return ia;
			}
		ia.Constant = JsonToValue(d, "The $IfAbsent Default");
		return ia;
	}
	throw TranslationError("$IfAbsent has to be Omit, Null, Error or {\"Default\" : ...}");
}

//Builds a field from an options object. inherited is the codec's Fields entry for the same placeholder.
FieldSpec BuildSpec(const Json::Value& obj, const FieldRef& ref, const std::string& key, const FieldSpec* inherited, const CodecCommon& common)
{
	FieldSpec spec;
	if(inherited)
		spec = *inherited;
	else
	{
		CheckFieldRef(ref);
		spec.Ref = ref;
		spec.Policy = common.Policy;
	}
	spec.Key = key;
	if(obj.isMember("$OnRangeError"))
		spec.Policy = ParseRangePolicy(obj["$OnRangeError"], "$OnRangeError");
	if(obj.isMember("$IfAbsent"))
		spec.Absent = ParseIfAbsent(obj["$IfAbsent"]);
	if(obj.isMember("$As"))
	{
		spec.ConversionName = obj["$As"].asString();
		spec.ConversionOptions = Json::Value(Json::objectValue);
		for(const auto& m : obj.getMemberNames())
			if(m.empty() || m[0] != '$')
				spec.ConversionOptions[m] = obj[m];
	}
	//(an inherited conversion is made again for a policy of its own)
	if(obj.isMember("$As") || (obj.isMember("$OnRangeError") && spec.Conversion))
	{
		auto type = ConversionRegistry::Find(spec.ConversionName);
		if(!type)
			throw TranslationError("Unknown conversion '" + spec.ConversionName + "' for " + ref.Text());
		ConversionSpec cs;
		cs.Options = spec.ConversionOptions;
		cs.Policy = spec.Policy;
		cs.Context = common.Conversion;
		std::string error;
		spec.Conversion = type->Compile(cs, error);
		if(!spec.Conversion)
			throw TranslationError("The " + spec.ConversionName + " conversion for " + ref.Text() + ": " + error);
	}
	return spec;
}

bool IsFieldToken(const std::string& token, const CodecCommon& common, FieldSpec& spec)
{
	auto it = common.Fields.find(token);
	if(it != common.Fields.end())
	{
		spec = it->second;
		return true;
	}
	if(auto ref = ParsePlaceholder(token))
	{
		spec = common.Spec(*ref);
		return true;
	}
	return false;
}

}

FieldSpec CodecCommon::Spec(const FieldRef& ref) const
{
	auto it = Fields.find(ref.Text());
	if(it != Fields.end())
		return it->second;
	CheckFieldRef(ref);
	FieldSpec spec;
	spec.Ref = ref;
	spec.Key = ref.Text();
	spec.Policy = Policy;
	return spec;
}

FieldSpec CodecCommon::CompileField(const Json::Value& json) const
{
	FieldSpec spec;
	if(json.isString())
	{
		if(!IsFieldToken(json.asString(), *this, spec))
			throw TranslationError("'" + json.asString() + "' isn't a placeholder");
		return spec;
	}
	if(!json.isObject() || !json.isMember("$Field") || !json["$Field"].isString())
		throw TranslationError("A field has to be a placeholder, or an object with a $Field");
	if(json.isMember("$Alias"))
		throw TranslationError("$Alias is only for the entries of Fields");
	const auto token = json["$Field"].asString();
	FieldSpec base;
	if(!IsFieldToken(token, *this, base))
		throw TranslationError("'" + token + "' isn't a placeholder");
	return BuildSpec(json, base.Ref, token, &base, *this);
}

CodecParams ResolveCodecParams(const Json::Value& definition, const Json::Value& reference_params, const CodecParams& port_params, const std::string& origin)
{
	CodecParams params;
	auto add = [&](const Json::Value& given)
		     {
			     if(!given.isObject())
				     throw TranslationError("Params has to be an object (" + origin + ")");
			     for(const auto& name : given.getMemberNames())
			     {
				     if(port_params.count(name))
					     throw TranslationError("The parameter '" + name + "' is given by the config and by the port (" + origin + ")");
				     params[name] = JsonToValue(given[name], "The parameter '" + name + "'");
			     }
		     };
	if(definition.isMember("Params"))
		add(definition["Params"]);
	if(!reference_params.isNull())
		add(reference_params);
	for(const auto& [name, value] : port_params)
		params[name] = value;
	if(definition.isMember("RequiredParams"))
		for(const auto& name : definition["RequiredParams"])
			if(params.find(name.asString()) == params.end())
				throw TranslationError("The parameter '" + name.asString() + "' is required, and wasn't given (" + origin + ")");
	return params;
}

CodecCommon CodecCommon::Parse(const Json::Value& def, const CodecEnv& env)
{
	CodecCommon c;
	c.Conversion = env.Config.Conversion();
	c.Policy = env.Config.RangeErrorPolicy;
	c.PointIdentities = env.Config.PointIdentities;

	c.Params = env.Params;

	if(def.isMember("DateTimeOptions"))
		c.Conversion.DateTime = TranslationDateTimeOptions(def["DateTimeOptions"], c.Conversion.DateTime);
	if(def.isMember("OctetStringFormat"))
	{
		auto fmt = def["OctetStringFormat"].asString();
		if(fmt == "Hex") c.Conversion.OctetStrings = DataToStringMethod::Hex;
		else if(fmt == "Raw") c.Conversion.OctetStrings = DataToStringMethod::Raw;
		else if(fmt == "Base64") c.Conversion.OctetStrings = DataToStringMethod::Base64;
		else throw TranslationError("OctetStringFormat has to be Raw, Hex or Base64, not '" + fmt + "'");
	}
	if(def.isMember("OnRangeError"))
		c.Policy = ParseRangePolicy(def["OnRangeError"], "OnRangeError");

	if(def.isMember("Fields"))
	{
		if(!def["Fields"].isArray())
			throw TranslationError("Fields has to be an array");
		for(const auto& entry : def["Fields"])
		{
			if(!entry.isObject() || !entry.isMember("$Field") || !entry["$Field"].isString())
				throw TranslationError("Each entry of Fields needs a $Field");
			auto ref = ParsePlaceholder(entry["$Field"].asString());
			if(!ref)
				throw TranslationError("'" + entry["$Field"].asString() + "' isn't a placeholder (in Fields)");
			std::string key = ref->Text();
			if(entry.isMember("$Alias"))
			{
				auto alias = entry["$Alias"].asString();
				if(alias.empty() || alias.find_first_of(":<>") != std::string::npos)
					throw TranslationError("The $Alias '" + alias + "' can't be empty or have ':', '<' or '>' in it");
				if(IsBuiltInPlaceholderName(alias))
					throw TranslationError("The $Alias '" + alias + "' is the name of a built in placeholder");
				key = "<" + alias + ">";
			}
			if(c.Fields.count(key))
				throw TranslationError("Fields has more than one entry for " + key);
			c.Fields[key] = BuildSpec(entry, *ref, key, nullptr, c);
		}
	}

	if(def.isMember("PointIdentities"))
	{
		c.PointIdentities.clear();
		for(const auto& list : def["PointIdentities"])
		{
			std::vector<std::string> names;
			for(const auto& n : list)
				names.push_back(n.asString());
			c.PointIdentities.push_back(std::move(names));
		}
	}
	return c;
}

/*********************************************************************/
/*  Compiling layouts                                                */
/*********************************************************************/

std::vector<LayoutNode::Piece> ScanPieces(const std::string& text, const CodecCommon& common)
{
	//split into literal text and placeholders
	std::vector<LayoutNode::Piece> pieces;
	std::string lit;
	size_t pos = 0;
	while(pos < text.size())
	{
		auto open = text.find('<', pos);
		if(open == std::string::npos)
			break;
		auto close = text.find('>', open);
		FieldSpec spec;
		if(close != std::string::npos && IsFieldToken(text.substr(open, close-open+1), common, spec))
		{
			lit += text.substr(pos, open-pos);
			if(!lit.empty())
				pieces.push_back({lit, std::nullopt});
			lit.clear();
			pieces.push_back({"", spec});
			pos = close+1;
		}
		else
		{
			lit += text.substr(pos, open-pos+1);
			pos = open+1;
		}
	}
	lit += text.substr(pos);
	if(!lit.empty())
		pieces.push_back({lit, std::nullopt});
	return pieces;
}

namespace
{

class Compiler
{
public:
	Compiler(const CodecCommon& common, const Json::Value& fragments, bool reading):
		Common(common), Fragments(fragments), Reading(reading) {}

	bool HasSwitch = false;
	bool EnvelopeScope = false;
	//the point fields that have a conversion, so they can be checked for each point when the codec is built
	std::vector<FieldSpec> PointSpecs;
	//all the point fields, in order
	std::vector<std::string> PointFieldNames;

	NodePtr Compile(const Json::Value& j)
	{
		auto node = std::make_shared<LayoutNode>();
		switch(j.type())
		{
			case Json::nullValue:
			case Json::booleanValue:
			case Json::intValue:
			case Json::uintValue:
			case Json::realValue:
				node->Type = LayoutNode::Kind::Literal;
				node->Literal = JsonToValue(j, "A literal");
				return node;
			case Json::stringValue:
				return CompileString(j.asString());
			case Json::arrayValue:
				node->Type = LayoutNode::Kind::Array;
				for(const auto& e : j)
					node->Elements.push_back(Compile(e));
				CheckItemsInArray(*node);
				return node;
			case Json::objectValue:
				return CompileObject(j);
		}
		return node;
	}

private:
	const CodecCommon& Common;
	const Json::Value& Fragments;
	const bool Reading;
	std::vector<std::string> RefStack;
	std::map<std::string,NodePtr> FragmentCache;

	void Note(const FieldSpec& spec)
	{
		if(spec.Ref.Kind != FieldKind::PointField)
			return;
		if(spec.Conversion)
			PointSpecs.push_back(spec);
		if(std::find(PointFieldNames.begin(), PointFieldNames.end(), spec.Ref.Name) == PointFieldNames.end())
			PointFieldNames.push_back(spec.Ref.Name);
	}

	void CheckScope(const FieldRef& ref)
	{
		if(EnvelopeScope && ref.IsItemField())
			throw TranslationError("The envelope can't use " + ref.Text() + ": it belongs to an item. An envelope can only have <PARAM:>, <DYN:>, <NOW>, <UUID>, <ITEMS> and <ITEMCOUNT>");
		if(!EnvelopeScope && (ref.Kind == FieldKind::Items || ref.Kind == FieldKind::ItemCount))
			throw TranslationError(ref.Text() + " can only be in an Envelope");
	}

	void CheckItemsInArray(const LayoutNode& arr)
	{
		if(!Reading || arr.Elements.size() < 2)
			return;
		for(const auto& e : arr.Elements)
			if(e->Type == LayoutNode::Kind::Items)
				throw TranslationError("<ITEMS> in an array with other elements can't be read");
	}

	NodePtr CompileString(const std::string& text)
	{
		auto node = std::make_shared<LayoutNode>();
		auto pieces = ScanPieces(text, Common);

		if(pieces.empty() || (pieces.size() == 1 && !pieces[0].Field))
		{
			node->Type = LayoutNode::Kind::Literal;
			node->Literal = text;
			return node;
		}
		if(pieces.size() == 1)
		{
			const auto& spec = *pieces[0].Field;
			CheckScope(spec.Ref);
			Note(spec);
			if(spec.Ref.Kind == FieldKind::Items)
			{
				node->Type = LayoutNode::Kind::Items;
				return node;
			}
			node->Type = LayoutNode::Kind::Field;
			node->Field = spec;
			return node;
		}
		node->Type = LayoutNode::Kind::Text;
		for(size_t i = 0; i < pieces.size(); ++i)
		{
			if(pieces[i].Field)
			{
				CheckScope(pieces[i].Field->Ref);
				Note(*pieces[i].Field);
				if(pieces[i].Field->Ref.Kind == FieldKind::Items)
					throw TranslationError("<ITEMS> has to be the whole value, not part of text");
				if(Reading && i > 0 && pieces[i-1].Field)
					throw TranslationError("'" + text + "' has two placeholders with nothing between them, so they can't be told apart when reading");
			}
		}
		node->Pieces = std::move(pieces);
		if(Reading)
			node->Pattern = std::make_shared<PlaceholderPattern>(node->Pieces, true, false);
		return node;
	}

	NodePtr CompileDirective(const Json::Value& j)
	{
		auto node = std::make_shared<LayoutNode>();
		if(j.isMember("$Field"))
		{
			node->Type = LayoutNode::Kind::Field;
			node->Field = Common.CompileField(j);
			CheckScope(node->Field.Ref);
			Note(node->Field);
			return node;
		}
		if(j.isMember("$Ref"))
		{
			auto name = j["$Ref"].asString();
			auto cached = FragmentCache.find(name);
			if(cached != FragmentCache.end())
				return cached->second;
			if(!Fragments.isObject() || !Fragments.isMember(name))
				throw TranslationError("There's no fragment called '" + name + "' ($Ref)");
			if(std::find(RefStack.begin(), RefStack.end(), name) != RefStack.end())
				throw TranslationError("The fragment '" + name + "' refers to itself");
			RefStack.push_back(name);
			auto frag = Compile(Fragments[name]);
			RefStack.pop_back();
			FragmentCache[name] = frag;
			return frag;
		}
		if(j.isMember("$Switch"))
		{
			HasSwitch = true;
			node->Type = LayoutNode::Kind::Switch;
			node->SwitchOn = Common.CompileField(j["$Switch"]);
			CheckScope(node->SwitchOn.Ref);
			if(!j.isMember("$Cases") || !j["$Cases"].isObject())
				throw TranslationError("$Switch needs $Cases");
			for(const auto& key : j["$Cases"].getMemberNames())
			{
				CheckCaseKey(node->SwitchOn, key);
				node->Cases[key] = Compile(j["$Cases"][key]);
			}
			if(j.isMember("$Default"))
				node->Default = Compile(j["$Default"]);
			for(const auto& m : j.getMemberNames())
				if(m != "$Switch" && m != "$Cases" && m != "$Default")
					throw TranslationError("Unknown directive '" + m + "' in a $Switch");
			return node;
		}
		for(const auto& m : j.getMemberNames())
			if(m.size() >= 2 && m[0] == '$' && m[1] != '$')
				throw TranslationError("Unknown directive '" + m + "'");
		throw TranslationError("An object with $ members has to be a $Field, $Switch or $Ref");
	}

	void CheckCaseKey(const FieldSpec& on, const std::string& key)
	{
		//the values that an event type can have are known now
		if(on.Ref.Kind != FieldKind::EventType)
			return;
		if(!EventTypeFromValue(Value(key)))
			throw TranslationError("'" + key + "' isn't an event type, in the cases of a $Switch on <EVENTTYPE>");
	}

	NodePtr CompileObject(const Json::Value& j)
	{
		for(const auto& m : j.getMemberNames())
			if(m.size() >= 2 && m[0] == '$' && m[1] != '$')
				return CompileDirective(j);

		auto node = std::make_shared<LayoutNode>();
		node->Type = LayoutNode::Kind::Object;
		for(const auto& name : j.getMemberNames())
		{
			auto key_node = std::make_shared<LayoutNode>();
			FieldSpec spec;
			if(name.size() >= 2 && name[0] == '$' && name[1] == '$')
			{
				key_node->Literal = name.substr(1);
			}
			else if(IsFieldToken(name, Common, spec))
			{
				CheckScope(spec.Ref);
				key_node->Type = LayoutNode::Kind::Field;
				key_node->Field = spec;
			}
			else
				key_node->Literal = name;
			node->Members.emplace_back(key_node, Compile(j[name]));
		}
		return node;
	}
};


bool LayoutHasItems(const LayoutNode& node)
{
	if(node.Type == LayoutNode::Kind::Items)
		return true;
	for(const auto& e : node.Elements)
		if(LayoutHasItems(*e))
			return true;
	for(const auto& [k, v] : node.Members)
		if(LayoutHasItems(*v))
			return true;
	for(const auto& [name, c] : node.Cases)
		if(LayoutHasItems(*c))
			return true;
	return node.Default && LayoutHasItems(*node.Default);
}

void CollectPointFields(const NodePtr& node, std::vector<std::string>& names)
{
	if(!node)
		return;
	auto add = [&names](const FieldSpec& f)
		     {
			     if(f.Ref.Kind == FieldKind::PointField && std::find(names.begin(), names.end(), f.Ref.Name) == names.end())
				     names.push_back(f.Ref.Name);
		     };
	switch(node->Type)
	{
		case LayoutNode::Kind::Field:
			add(node->Field);
			break;
		case LayoutNode::Kind::Text:
			for(const auto& p : node->Pieces)
				if(p.Field)
					add(*p.Field);
			break;
		default:
			break;
	}
	for(const auto& [k, v] : node->Members)
	{
		CollectPointFields(k, names);
		CollectPointFields(v, names);
	}
	for(const auto& e : node->Elements)
		CollectPointFields(e, names);
	for(const auto& [c, n] : node->Cases)
		CollectPointFields(n, names);
	CollectPointFields(node->Default, names);
}

}

const CodecLayouts::Set& CodecLayouts::Get(const std::string& variant) const
{
	if(variant.empty())
		return Base;
	auto it = Variants.find(variant);
	return it == Variants.end() ? Base : it->second;
}

std::vector<std::vector<std::string>> CodecLayouts::DefaultPointIdentities() const
{
	std::vector<std::vector<std::string>> lists;
	auto add = [&lists](const std::vector<std::string>& l)
		     {
			     if(!l.empty() && std::find(lists.begin(), lists.end(), l) == lists.end())
				     lists.push_back(l);
		     };
	add(Base.PointFieldNames);
	for(const auto& [name, set] : Variants)
		add(set.PointFieldNames);
	return lists;
}

CodecLayouts CodecLayouts::Compile(const Json::Value& def, const CodecCommon& common, bool reading)
{
	CodecLayouts layouts;
	static const Json::Value no_fragments(Json::objectValue);
	Compiler compiler(common, def.isMember("Fragments") ? def["Fragments"] : no_fragments, reading);

	auto compile_set = [&](const Json::Value& d, const Set* fallback)
				 {
					 Set set;
					 if(d.isMember("Item"))
						 set.Item = compiler.Compile(d["Item"]);
					 else if(fallback)
						 set.Item = fallback->Item;
					 if(d.isMember("Envelope"))
					 {
						 compiler.EnvelopeScope = true;
						 set.Envelope = compiler.Compile(d["Envelope"]);
						 compiler.EnvelopeScope = false;
					 }
					 else if(fallback)
						 set.Envelope = fallback->Envelope;
					 CollectPointFields(set.Item, set.PointFieldNames);
					 CollectPointFields(set.Envelope, set.PointFieldNames);
					 set.EnvelopeHasItems = set.Envelope && LayoutHasItems(*set.Envelope);
					 return set;
				 };
	layouts.Base = compile_set(def, nullptr);
	if(def.isMember("Variants") && def["Variants"].isObject())
		for(const auto& name : def["Variants"].getMemberNames())
			layouts.Variants[name] = compile_set(def["Variants"][name], &layouts.Base);
	layouts.HasSwitch = compiler.HasSwitch;
	layouts.PointSpecs = std::move(compiler.PointSpecs);
	layouts.PointFieldNames = std::move(compiler.PointFieldNames);
	return layouts;
}

/*********************************************************************/
/*  Writing                                                          */
/*********************************************************************/

namespace
{
std::string NewUuid()
{
	thread_local std::mt19937_64 gen = []
						     {
							     std::random_device rd;
							     std::seed_seq seed{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
							     return std::mt19937_64(seed);
						     }();
	uint64_t hi = gen(), lo = gen();
	hi = (hi & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
	lo = (lo & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;
	char buf[40];
	std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%012llx", static_cast<unsigned>(hi >> 32), static_cast<unsigned>((hi >> 16) & 0xFFFF),
		static_cast<unsigned>(hi & 0xFFFF), static_cast<unsigned>(lo >> 48), static_cast<unsigned long long>(lo & 0xFFFFFFFFFFFFULL));
	return buf;
}
}

Value GetFieldValue(const FieldRef& ref, const WriteEnv& env, bool as_text)
{
	const auto* ctx = env.Item;
	const auto& event = ctx ? ctx->Event : nullptr;
	auto need_event = [&]()
				{
					if(!event)
						throw TranslationError(ref.Text() + " isn't available here");
				};
	switch(ref.Kind)
	{
		case FieldKind::EventType:
			need_event();
			return EnumValue{EnumValue::Kind::EventType, static_cast<uint64_t>(event->GetEventType())};
		case FieldKind::Index:
			need_event();
			return uint64_t(event->GetIndex());
		case FieldKind::Payload:
			need_event();
			if(!event->HasPayload())
				return {}
			;
			if(as_text || IsCompositePayload(event->GetEventType()))
				return event->GetPayloadString(env.Common->Conversion.OctetStrings);
			return PayloadValue(*event);
		case FieldKind::PayloadPart:
			need_event();
			return PayloadPartValue(*event, ref.Name);
		case FieldKind::Timestamp:
			need_event();
			return TimeValue{event->GetTimestamp()};
		case FieldKind::Quality:
			need_event();
			return EnumValue{EnumValue::Kind::QualityFlags, static_cast<uint64_t>(event->GetQuality())};
		case FieldKind::QualityFlag:
		{
			need_event();
			for(const auto& [name, flag] : QualityFlagNames())
				if(name == ref.Name)
					return (event->GetQuality() & flag) == flag;
			throw TranslationError("'" + ref.Name + "' isn't a quality flag");
		}
		case FieldKind::SourcePort:
			need_event();
			return event->GetSourcePort();
		case FieldKind::SenderName:
			need_event();
			return ctx->SenderName;
		case FieldKind::PointField:
		{
			if(!ctx || !ctx->PointFields)
				return {}
			;
			auto it = ctx->PointFields->find(ref.Name);
			return it == ctx->PointFields->end() ? Value() : it->second;
		}
		case FieldKind::Param:
		{
			auto it = env.Common->Params.find(ref.Name);
			return it == env.Common->Params.end() ? Value() : it->second;
		}
		case FieldKind::Dyn:
		{
			//an item has its own, and the envelope has the batch's
			const DynamicFields* dyn = ctx ? &ctx->Dynamic : env.EnvelopeDynamic;
			if(dyn)
				for(const auto& [name, value] : *dyn)
					if(name == ref.Name)
						return value;
			return {};
		}
		case FieldKind::Now:
			return TimeValue{env.Now ? env.Now : msSinceEpoch()};
		case FieldKind::Uuid:
			return NewUuid();
		case FieldKind::ItemCount:
			return uint64_t(env.Items ? env.Items->size() : 1);
		case FieldKind::Items:
			break;
	}
	throw TranslationError(ref.Text() + " isn't a value");
}

std::optional<Value> ApplyWrite(const FieldSpec& spec, Value value, const WriteEnv& env)
{
	auto convert = [&](Value in)->Value
			   {
				   if(!spec.Conversion || IsAbsent(in))
					   return in;
				   Value out;
				   auto res = spec.Conversion->Write(in, out);
				   if(!res.Ok())
					   throw TranslationError(spec.Ref.Text() + ": " + res.Message);
				   if(!res.Message.empty() && env.Warn)
					   env.Warn(spec.Ref.Text() + ": " + res.Message);
				   return out;
			   };
	value = convert(std::move(value));
	if(!IsAbsent(value))
		return value;
	switch(spec.Absent.What)
	{
		case IfAbsent::Action::Omit:
			return std::nullopt;
		case IfAbsent::Action::Null:
			return Value();
		case IfAbsent::Action::Error:
			throw TranslationError(spec.Ref.Text() + " has no value");
		case IfAbsent::Action::Default:
		{
			Value d = spec.Absent.From ? GetFieldValue(*spec.Absent.From, env, false) : spec.Absent.Constant;
			if(IsAbsent(d))
				return std::nullopt;
			return convert(std::move(d));
		}
	}
	return std::nullopt;
}

std::string FirstNonStaticField(const LayoutNode& node, SourceLookupMethod lookup)
{
	auto field = [&](const FieldSpec& spec)->std::string
			 {
				 return spec.Ref.IsStatic(lookup) ? "" : spec.Ref.Text();
			 };
	std::string found;
	switch(node.Type)
	{
		case LayoutNode::Kind::Field:
			return field(node.Field);
		case LayoutNode::Kind::Text:
			for(const auto& piece : node.Pieces)
				if(piece.Field && found.empty())
					found = field(*piece.Field);
			return found;
		case LayoutNode::Kind::Object:
			for(const auto& [k, v] : node.Members)
			{
				if(found.empty())
					found = FirstNonStaticField(*k, lookup);
				if(found.empty())
					found = FirstNonStaticField(*v, lookup);
			}
			return found;
		case LayoutNode::Kind::Array:
			for(const auto& e : node.Elements)
				if(found.empty())
					found = FirstNonStaticField(*e, lookup);
			return found;
		case LayoutNode::Kind::Switch:
			found = field(node.SwitchOn);
			for(const auto& [name, c] : node.Cases)
				if(found.empty())
					found = FirstNonStaticField(*c, lookup);
			if(found.empty() && node.Default)
				found = FirstNonStaticField(*node.Default, lookup);
			return found;
		default:
			return "";
	}
}

std::shared_ptr<const TypedPointFields> TypePointFieldsFor(const CodecCommon& common, const std::vector<FieldSpec>& point_specs, const ExtraPointFields& extra)
{
	auto typed = std::make_shared<TypedPointFields>();
	for(const auto& [name, text] : extra)
		typed->emplace(name, text);
	//check that each conversion works for the point's value, so a bad value stops the config loading
	auto check = [&](const FieldSpec& spec)
			 {
				 auto it = typed->find(spec.Ref.Name);
				 if(it == typed->end() || !spec.Conversion)
					 return;
				 Value out;
				 auto res = spec.Conversion->Write(it->second, out);
				 if(!res.Ok())
					 throw TranslationError("The point's " + spec.Ref.Text() + " '" + ValueToText(it->second, common.Conversion) + "': " + res.Message);
			 };
	for(const auto& spec : point_specs)
		check(spec);
	for(const auto& [key, spec] : common.Fields)
		if(spec.Ref.Kind == FieldKind::PointField)
			check(spec);
	return typed;
}

std::string SwitchText(const FieldSpec& spec, const Value& value, const CodecCommon& common)
{
	Value v = value;
	if(spec.Conversion && !IsAbsent(v))
	{
		Value out;
		auto res = spec.Conversion->Write(v, out);
		if(!res.Ok())
			throw TranslationError(spec.Ref.Text() + ": " + res.Message);
		v = out;
	}
	if(auto e = std::get_if<EnumValue>(&v))
		return ValueToText(*e, common.Conversion);
	return ValueToText(v, common.Conversion);
}

std::optional<Data> WriteLayout(const LayoutNode& node, WriteEnv& env)
{
	switch(node.Type)
	{
		case LayoutNode::Kind::Literal:
			return Data::FromValue(node.Literal);
		case LayoutNode::Kind::Field:
		{
			auto value = GetFieldValue(node.Field.Ref, env, false);
			if(node.Field.Ref.Kind == FieldKind::Payload && !node.Field.Conversion && env.Item && env.Item->Event
			   && env.Item->Event->HasPayload() && IsCompositePayload(env.Item->Event->GetEventType()))
			{
				//a composite payload is a map of its parts
				auto map = Data::NewMap();
				for(auto& [name, part] : PayloadPartValues(*env.Item->Event))
					map.Entries.emplace_back(Value(name), Data::FromValue(std::move(part)));
				return map;
			}
			auto result = ApplyWrite(node.Field, std::move(value), env);
			if(!result)
				return std::nullopt;
			return Data::FromValue(std::move(*result));
		}
		case LayoutNode::Kind::Text:
		{
			std::string text;
			for(const auto& piece : node.Pieces)
			{
				if(!piece.Field)
				{
					text += piece.Literal;
					continue;
				}
				const auto& spec = *piece.Field;
				auto value = GetFieldValue(spec.Ref, env, !spec.Conversion);
				auto result = ApplyWrite(spec, std::move(value), env);
				if(!result || IsAbsent(*result))
					throw TranslationError(spec.Ref.Text() + " has no value");
				text += ValueToText(*result, env.Common->Conversion);
			}
			return Data::FromValue(std::move(text));
		}
		case LayoutNode::Kind::Object:
		{
			auto map = Data::NewMap();
			for(const auto& [key_node, value_node] : node.Members)
			{
				Value key;
				if(key_node->Type == LayoutNode::Kind::Field)
				{
					auto kd = WriteLayout(*key_node, env);
					if(!kd || kd->Type != Data::Kind::Scalar)
						continue; //a key without a value leaves the member out
					key = kd->Scalar;
				}
				else
					key = key_node->Literal;
				auto value = WriteLayout(*value_node, env);
				if(!value)
					continue;
				map.Entries.emplace_back(std::move(key), std::move(*value));
			}
			return map;
		}
		case LayoutNode::Kind::Array:
		{
			auto array = Data::NewArray();
			for(const auto& e : node.Elements)
			{
				if(e->Type == LayoutNode::Kind::Items)
				{
					if(env.Items)
						for(auto& item : *env.Items)
							array.Elements.push_back(item);
					continue;
				}
				auto element = WriteLayout(*e, env);
				array.Elements.push_back(element ? std::move(*element) : Data::Null());
			}
			return array;
		}
		case LayoutNode::Kind::Items:
		{
			auto array = Data::NewArray();
			if(env.Items)
				array.Elements = *env.Items;
			return array;
		}
		case LayoutNode::Kind::Switch:
		{
			auto value = GetFieldValue(node.SwitchOn.Ref, env, false);
			auto text = SwitchText(node.SwitchOn, value, *env.Common);
			auto it = node.Cases.find(text);
			if(it != node.Cases.end())
				return WriteLayout(*it->second, env);
			if(node.Default)
				return WriteLayout(*node.Default, env);
			return std::nullopt;
		}
	}
	return std::nullopt;
}

/*********************************************************************/
/*  Reading                                                          */
/*********************************************************************/

//Applies the conversion of a field to a value from a message, and captures it
bool CaptureFieldValue(const FieldSpec& spec, const Value& raw, ReadEnv& env, std::string& why)
{
	const auto& ref = spec.Ref;
	if(ref.Kind == FieldKind::SenderName || ref.Kind == FieldKind::Uuid || ref.Kind == FieldKind::ItemCount || ref.Kind == FieldKind::Items)
		return true;

	Value value = raw;
	if(!IsAbsent(value) && spec.Conversion)
	{
		Value out;
		auto res = spec.Conversion->Read(value, out);
		if(!res.Ok())
		{
			why = ref.Text() + ": " + res.Message;
			return false;
		}
		if(!res.Message.empty() && env.Warn)
			env.Warn(ref.Text() + ": " + res.Message);
		value = std::move(out);
	}
	if(IsAbsent(value))
	{
		switch(spec.Absent.What)
		{
			case IfAbsent::Action::Error:
				why = ref.Text() + " isn't in the message";
				return false;
			case IfAbsent::Action::Default:
			{
				if(spec.Absent.From)
				{
					const auto& from = *spec.Absent.From;
					if(from.Kind == FieldKind::Param)
					{
						auto it = env.Common->Params.find(from.Name);
						if(it != env.Common->Params.end())
							value = it->second;
					}
					else if(from.Kind == FieldKind::PointField)
					{
						if(env.Point)
						{
							if(env.Point->Fields)
							{
								auto it = env.Point->Fields->find(from.Name);
								if(it != env.Point->Fields->end())
									value = it->second;
							}
						}
						else
							(*env.Out)[std::string(DeferredDefaultPrefix) + ref.Text()] = from.Text();
					}
				}
				else
					value = spec.Absent.Constant;
				break;
			}
			default:
				break;
		}
		if(IsAbsent(value))
			return true;
	}
	if(ref.Kind == FieldKind::Param)
	{
		auto it = env.Common->Params.find(ref.Name);
		if(it == env.Common->Params.end() || ValueToText(it->second, env.Common->Conversion) != ValueToText(value, env.Common->Conversion))
		{
			why = ref.Text() + " is '" + ValueToText(value, env.Common->Conversion) + "' in the message, which isn't what the codec has";
			return false;
		}
		return true;
	}
	(*env.Out)[ref.Text()] = std::move(value);
	return true;
}

namespace
{

Value ScalarOf(const Data* d)
{
	if(d && d->Type == Data::Kind::Scalar)
		return d->Scalar;
	return {};
}

}

/*********************************************************************/
/*  Text with fields in it                                           */
/*********************************************************************/

namespace
{
std::string EscapeRegexLiteral(const std::string& lit)
{
	static const char metacharacters[] = R"(\.^$+()[]{}|?*)";
	std::string ret;
	for(const auto& ch : lit)
	{
		if(std::strchr(metacharacters, ch))
			ret.push_back('\\');
		ret.push_back(ch);
	}
	return ret;
}
}

PlaceholderPattern::PlaceholderPattern(const std::vector<LayoutNode::Piece>& pieces, bool escape, bool looseWhitespace)
{
	static const std::regex whitespace_regex(R"(\s+)");
	std::set<std::string> seen;
	for(const auto& piece : pieces)
	{
		if(!piece.Field)
		{
			const auto literal = escape ? EscapeRegexLiteral(piece.Literal) : piece.Literal;
			Regex += looseWhitespace ? std::regex_replace(literal, whitespace_regex, R"(\s*)") : literal;
		}
		else if(piece.Field->Ref.Kind == FieldKind::SenderName || !seen.insert(piece.Field->Key).second)
			Regex += R"((?:[\s\S]*?))";
		else
		{
			Regex += R"(([\s\S]*?))";
			Fields.push_back(*piece.Field);
		}
	}
	Regex = "^" + Regex + "$";
	try
	{
		Re = std::regex(Regex);
	}
	catch(const std::exception& e)
	{
		throw TranslationError("Failed to compile regex '" + Regex + "' for text with fields in it: " + e.what());
	}
}

bool PlaceholderPattern::Match(const std::string& text, std::vector<std::string>& captured) const
{
	std::smatch matches;
	if(!std::regex_search(text, matches, Re))
		return false;
	if(matches.size() != Fields.size() + 1)
		throw TranslationError("Wrong number of group matches in '" + text + "': the regex '" + Regex + "' has groups of its own");
	captured.assign(matches.begin() + 1, matches.end());
	return true;
}

DynamicFields DynamicOf(const Captures& captures)
{
	DynamicFields dyn;
	for(const auto& [key, value] : captures)
		if(key.rfind("<DYN:", 0) == 0)
			dyn.emplace_back(key.substr(5, key.size()-6), value);
	return dyn;
}

bool ReadLayout(const LayoutNode& node, const Data* data, ReadEnv& env, std::string& why)
{
	switch(node.Type)
	{
		case LayoutNode::Kind::Literal:
		{
			auto v = ScalarOf(data);
			if(IsAbsent(node.Literal) && (!data || data->Type == Data::Kind::Null))
				return true;
			if(!data || !ValuesEqual(v, node.Literal))
			{
				why = "The message doesn't have '" + ValueDescription(node.Literal) + "' where the layout does";
				return false;
			}
			return true;
		}
		case LayoutNode::Kind::Field:
			if(data && data->Type == Data::Kind::Map && node.Field.Ref.Kind == FieldKind::Payload)
			{
				//a composite payload is a map of its parts
				for(const auto& [part, value] : data->Entries)
					if(auto name = std::get_if<std::string>(&part); name && value.Type == Data::Kind::Scalar)
						(*env.Out)["<PAYLOAD:" + *name + ">"] = value.Scalar;
				return true;
			}
			if(data && data->Type != Data::Kind::Scalar && data->Type != Data::Kind::Null)
			{
				why = node.Field.Ref.Text() + " is a structure in the message";
				return false;
			}
			return CaptureFieldValue(node.Field, ScalarOf(data), env, why);
		case LayoutNode::Kind::Text:
		{
			auto v = ScalarOf(data);
			if(IsAbsent(v))
			{
				why = "A text value is missing from the message";
				return false;
			}
			auto text = ValueToText(v, env.Common->Conversion);
			std::vector<std::string> captured;
			if(!node.Pattern->Match(text, captured))
			{
				why = "'" + text + "' doesn't match the layout's text";
				return false;
			}
			for(size_t n = 0; n < captured.size(); ++n)
				if(!CaptureFieldValue(node.Pattern->Fields[n], Value(std::move(captured[n])), env, why))
					return false;
			return true;
		}
		case LayoutNode::Kind::Object:
		{
			if(data && data->Type != Data::Kind::Map && data->Type != Data::Kind::Null)
			{
				why = "The message has a value where the layout has a map";
				return false;
			}
			for(const auto& [key_node, value_node] : node.Members)
			{
				if(key_node->Type == LayoutNode::Kind::Field)
				{
					//a field as a key: the first entry of the message
					if(!data || data->Entries.empty())
						continue;
					const auto& [k, v] = data->Entries.front();
					if(!CaptureFieldValue(key_node->Field, k, env, why) || !ReadLayout(*value_node, &v, env, why))
						return false;
					continue;
				}
				const Data* member = data ? data->Find(key_node->Literal) : nullptr;
				if(!member && value_node->Type == LayoutNode::Kind::Literal)
				{
					why = "The message doesn't have the member '" + ValueDescription(key_node->Literal) + "'";
					return false;
				}
				if(!ReadLayout(*value_node, member, env, why))
					return false;
			}
			return true;
		}
		case LayoutNode::Kind::Array:
		{
			if(data && data->Type != Data::Kind::Array && data->Type != Data::Kind::Null)
			{
				why = "The message has a value where the layout has an array";
				return false;
			}
			for(size_t i = 0; i < node.Elements.size(); ++i)
			{
				if(node.Elements[i]->Type == LayoutNode::Kind::Items)
				{
					if(env.ItemsData)
						*env.ItemsData = data;
					continue;
				}
				const Data* element = data && i < data->Elements.size() ? &data->Elements[i] : nullptr;
				if(!ReadLayout(*node.Elements[i], element, env, why))
					return false;
			}
			return true;
		}
		case LayoutNode::Kind::Items:
			if(env.ItemsData)
				*env.ItemsData = data;
			return true;
		case LayoutNode::Kind::Switch:
		{
			if(!env.Point)
				return true;
			Value on;
			switch(node.SwitchOn.Ref.Kind)
			{
				case FieldKind::EventType:
					on = EnumValue{EnumValue::Kind::EventType, static_cast<uint64_t>(env.Point->Type)};
					break;
				case FieldKind::PointField:
					if(env.Point->Fields)
					{
						auto it = env.Point->Fields->find(node.SwitchOn.Ref.Name);
						if(it != env.Point->Fields->end())
							on = it->second;
					}
					break;
				case FieldKind::Param:
				{
					auto it = env.Common->Params.find(node.SwitchOn.Ref.Name);
					if(it != env.Common->Params.end())
						on = it->second;
					break;
				}
				default:
					why = "A $Switch that reads can only be on <EVENTTYPE>, <POINT:> or <PARAM:>";
					return false;
			}
			auto text = SwitchText(node.SwitchOn, on, *env.Common);
			auto it = node.Cases.find(text);
			if(it != node.Cases.end())
				return ReadLayout(*it->second, data, env, why);
			if(node.Default)
				return ReadLayout(*node.Default, data, env, why);
			return true;
		}
	}
	return true;
}

/*********************************************************************/
/*  Assembling events                                                */
/*********************************************************************/

PointResolution ResolvePoint(const Captures& item, const KeyContext& key, const LogHelpers& log)
{
	PointResolution res;
	if(key.Hint)
	{
		res.Point = key.Hint;
		return res;
	}
	if(!key.Resolver)
		return res;
	std::unordered_map<std::string,std::string> texts;
	for(const auto& [k, v] : item)
		if(k.rfind("<POINT:", 0) == 0)
			texts[k.substr(7, k.size()-8)] = ValueToText(v, ConvContext{DataToStringMethod::Base64, {}
				});
	res.Point = key.Resolver->Resolve([&](const std::string& name)->const std::string*
		{
			auto it = texts.find(name);
			return it == texts.end() ? nullptr : &it->second;
		});
	if(!res.Point)
		log.Debug("No point with the <POINT:> field values found in the message");
	return res;
}

std::shared_ptr<EventInfo> AssembleEvent(const Captures& item, const Captures* envelope, const PointResolution& resolution, const KeyContext& key,
	const CodecCommon& common, const LogHelpers& log, std::string& error)
{
	const auto& cc = common.Conversion;
	const auto& point = resolution.Point;
	const bool have_fallback = point.has_value();
	//defaults that are point fields can be filled in now that the point is known
	Captures filled;
	const Captures* captures = &item;
	for(const auto& [name, value] : item)
		if(name.rfind(DeferredDefaultPrefix, 0) == 0)
		{
			if(captures == &item)
			{
				filled = item;
				captures = &filled;
			}
			auto target = name.substr(std::strlen(DeferredDefaultPrefix));
			auto from = ParsePlaceholder(std::get<std::string>(value));
			if(from && point && point->Fields && !filled.count(target))
			{
				auto it = point->Fields->find(from->Name);
				if(it != point->Fields->end())
					filled[target] = it->second;
			}
		}
	auto find = [&](const char* name)->const Value*
			{
				auto it = captures->find(name);
				return it == captures->end() || IsAbsent(it->second) ? nullptr : &it->second;
			};

	EventType event_type = EventType::BeforeRange;
	bool have_event_type = false;
	if(auto v = find("<EVENTTYPE>"))
	{
		auto et = EventTypeFromValue(*v);
		if(!et)
		{
			error = "Unknown EventType: '" + ValueDescription(*v) + "'";
			return nullptr;
		}
		event_type = *et;
		have_event_type = true;
	}
	else if(!have_fallback)
	{
		error = "The message has no EventType, and nothing else says which point it is for";
		return nullptr;
	}
	if(key.Hint)
	{
		if(have_event_type && event_type != key.Hint->Type)
			log.Warn("Payload EventType {} doesn't match the key's EventType {}. Using the key's.", ToString(event_type), ToString(key.Hint->Type));
		event_type = key.Hint->Type;
	}
	else if(!have_event_type)
		event_type = point->Type;

	size_t index = 0;
	bool have_index = false;
	if(auto v = find("<INDEX>"))
	{
		Value u;
		auto res = ConvertValue(*v, FieldType::UInt, u, OnRangeError::Error, cc);
		if(!res.Ok())
		{
			error = "Failed to read the Index: " + res.Message;
			return nullptr;
		}
		if(std::get<uint64_t>(u) > std::numeric_limits<size_t>::max())
		{
			error = "The Index is too big";
			return nullptr;
		}
		index = static_cast<size_t>(std::get<uint64_t>(u));
		have_index = true;
	}
	else if(!have_fallback)
	{
		error = "The message has no Index, and nothing else says which point it is for";
		return nullptr;
	}
	if(key.Hint)
	{
		if(have_index && index != key.Hint->Index)
			log.Warn("Payload Index {} doesn't match the key's Index {}. Using the key's.", index, key.Hint->Index);
		index = key.Hint->Index;
	}
	else if(!have_index)
		index = point->Index;

	auto timestamp = msSinceEpoch();
	if(auto v = find("<TIMESTAMP>"))
	{
		Value t;
		auto res = ConvertValue(*v, FieldType::Time, t, OnRangeError::Error, cc);
		if(!res.Ok())
		{
			error = "Failed to read the Timestamp: " + res.Message;
			return nullptr;
		}
		timestamp = std::get<TimeValue>(t).Ms;
	}
	else if(envelope)
	{
		auto it = envelope->find("<NOW>");
		Value t;
		if(it != envelope->end() && ConvertValue(it->second, FieldType::Time, t, OnRangeError::Error, cc).Ok())
			timestamp = std::get<TimeValue>(t).Ms;
	}

	auto quality = QualityFlags::ONLINE;
	if(auto v = find("<QUALITY>"))
	{
		Value q;
		auto res = ConvertValue(*v, FieldType::QualityFlags, q, OnRangeError::Error, cc);
		if(!res.Ok())
		{
			error = "Failed to read the Quality: " + res.Message;
			return nullptr;
		}
		quality = static_cast<QualityFlags>(std::get<EnumValue>(q).Num);
	}
	for(const auto& [name, flag] : QualityFlagNames())
		if(auto v = find(("<QUALITY:" + name + ">").c_str()))
		{
			Value b;
			auto res = ConvertValue(*v, FieldType::Bool, b, OnRangeError::Error, cc);
			if(!res.Ok())
			{
				error = "Failed to read the quality flag " + name + ": " + res.Message;
				return nullptr;
			}
			quality = std::get<bool>(b) ? (quality | flag) : static_cast<QualityFlags>(static_cast<uint16_t>(quality) & ~static_cast<uint16_t>(flag));
		}

	auto event = std::make_shared<EventInfo>(event_type, index, "", quality, timestamp);
	try
	{
		if(auto v = find("<PAYLOAD>"))
			SetPayloadFromValue(*event, *v, cc);
		else
		{
			const auto& names = PayloadPartNames(event_type);
			std::map<std::string,Value> parts;
			bool any = false;
			for(const auto& name : names)
				if(auto v = find(("<PAYLOAD:" + name + ">").c_str()))
				{
					parts[name] = *v;
					any = true;
				}
			if(any)
			{
				//what the message doesn't have comes from the point's field of that name, then a parameter
				for(const auto& name : names)
				{
					if(parts.count(name))
						continue;
					if(point && point->Fields)
					{
						auto it = point->Fields->find(name);
						if(it != point->Fields->end())
						{
							parts[name] = it->second;
							continue;
						}
					}
					auto it = common.Params.find(name);
					if(it != common.Params.end())
						parts[name] = it->second;
				}
				SetPayloadFromParts(*event, parts, cc);
			}
		}
	}
	catch(const std::exception& e)
	{
		error = std::string("Failed to read the Payload: ") + e.what();
		return nullptr;
	}

	if(auto v = find("<SOURCEPORT>"))
		event->SetSource(ValueToText(*v, cc));
	if(key.Hint && key.Hint->SourcePort)
	{
		if(auto v = find("<SOURCEPORT>"))
			if(ValueToText(*v, cc) != *key.Hint->SourcePort)
				log.Warn("Payload SourcePort '{}' doesn't match the key's SourcePort '{}'. Using the key's.", ValueToText(*v, cc), *key.Hint->SourcePort);
		event->SetSource(*key.Hint->SourcePort);
	}
	else if(point && point->SourcePort && !find("<SOURCEPORT>"))
		event->SetSource(*point->SourcePort);

	return event;
}

} //namespace odc
