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
 * TemplateCodec.cpp
 *
 *  The Template codec: text with placeholders, written by substitution and read with a regular expression.
 *  Extracted from KafkaPort: TemplateDeserialiser.h (2024-12-08) and FillTemplate (2024-08-15)
 *      Author: Neil Stephens
 */

#include "Codecs.h"
#include <map>

namespace odc
{

namespace
{

using Pieces = std::vector<LayoutNode::Piece>;

//The templates of a codec: the base, and each variant's
struct TemplateSet
{
	CodecCommon Common;
	Pieces Base;
	std::map<std::string,Pieces> Variants;
	std::vector<FieldSpec> PointSpecs;

	TemplateSet(const Json::Value& def, const CodecEnv& env): Common(CodecCommon::Parse(def, env))
	{
		if(def.isMember("Template"))
			Base = Compile(def["Template"].asString());
		else if(!def.isMember("Variants"))
			throw TranslationError("A Template codec needs a Template (" + env.Origin + ")");
		if(def.isMember("Variants"))
		{
			if(!def["Variants"].isObject())
				throw TranslationError("The Variants of a Template codec have to be an object");
			for(const auto& name : def["Variants"].getMemberNames())
				Variants[name] = def["Variants"][name].isMember("Template") ? Compile(def["Variants"][name]["Template"].asString()) : Base;
		}
	}

	const Pieces& Get(const std::string& variant) const
	{
		auto it = Variants.find(variant);
		return variant.empty() || it == Variants.end() ? Base : it->second;
	}

private:
	Pieces Compile(const std::string& text)
	{
		auto pieces = ScanPieces(text, Common);
		for(const auto& piece : pieces)
		{
			if(!piece.Field)
				continue;
			if(piece.Field->Ref.Kind == FieldKind::Items)
				throw TranslationError("<ITEMS> isn't for templates: they have no envelope");
			if(piece.Field->Ref.Kind == FieldKind::PointField && piece.Field->Conversion)
				PointSpecs.push_back(*piece.Field);
		}
		return pieces;
	}
};

class TemplateSerialiser: public SyncSerialiser
{
public:
	TemplateSerialiser(const Json::Value& def, const CodecEnv& env):
		Set(def, env),
		Log(env.Config.LogName)
	{}

	std::string Analyse(SourceLookupMethod lookup) const override
	{
		auto check = [&](const Pieces& pieces)->std::string
				 {
					 for(const auto& piece : pieces)
						 if(piece.Field && !piece.Field->Ref.IsStatic(lookup))
							 return piece.Field->Ref.Text();
					 return "";
				 };
		auto found = check(Set.Base);
		for(const auto& [name, pieces] : Set.Variants)
			if(found.empty())
				found = check(pieces);
		return found;
	}

	std::shared_ptr<const TypedPointFields> TypePointFields(const ExtraPointFields& extra) const override
	{
		return TypePointFieldsFor(Set.Common, Set.PointSpecs, extra);
	}

	std::set<std::string> VariantNames() const override
	{
		std::set<std::string> names;
		for(const auto& [name, _] : Set.Variants)
			names.insert(name);
		return names;
	}

protected:
	std::optional<std::vector<uint8_t>> Serialise(const SerialiseContext& ctx) const override
	{
		WriteEnv env;
		env.Item = &ctx;
		env.Common = &Set.Common;
		env.Warn = [this](const std::string& msg){ Log.Warn("{}", msg); };

		std::string text;
		for(const auto& piece : Set.Get(ctx.Variant))
		{
			if(!piece.Field)
			{
				text += piece.Literal;
				continue;
			}
			const auto& spec = *piece.Field;
			auto value = GetFieldValue(spec.Ref, env, !spec.Conversion);
			//a <POINT:name> that the point hasn't got is left as it is
			if(spec.Ref.Kind == FieldKind::PointField && IsAbsent(value) && !spec.Absent.Given)
			{
				text += spec.Ref.Text();
				continue;
			}
			auto result = ApplyWrite(spec, std::move(value), env);
			if(!result || IsAbsent(*result))
				throw TranslationError(spec.Ref.Text() + " has no value");
			text += ValueToText(*result, Set.Common.Conversion);
		}
		return std::vector<uint8_t>(text.begin(), text.end());
	}

private:
	const TemplateSet Set;
	LogHelpers Log;
};

class TemplateDeserialiser: public SyncDeserialiser
{
public:
	TemplateDeserialiser(const Json::Value& def, const CodecEnv& env):
		Set(def, env),
		Log(env.Config.LogName)
	{
		Base = Build(Set.Base, env.Config.RegexEscapeTemplates);
		for(const auto& [name, pieces] : Set.Variants)
			Variants[name] = Build(pieces, env.Config.RegexEscapeTemplates);
	}

	std::vector<std::vector<std::string>> PointIdentities() const override
	{
		if(!Set.Common.PointIdentities.empty())
			return Set.Common.PointIdentities;
		std::vector<std::vector<std::string>> lists;
		auto add = [&lists](const Compiled& c)
			     {
				     std::vector<std::string> names;
				     for(const auto& spec : c.Pattern->Fields)
					     if(spec.Ref.Kind == FieldKind::PointField && std::find(names.begin(), names.end(), spec.Ref.Name) == names.end())
						     names.push_back(spec.Ref.Name);
				     if(!names.empty() && std::find(lists.begin(), lists.end(), names) == lists.end())
					     lists.push_back(names);
			     };
		add(Base);
		for(const auto& [name, c] : Variants)
			add(c);
		return lists;
	}

	std::set<std::string> VariantNames() const override
	{
		std::set<std::string> names;
		for(const auto& [name, _] : Variants)
			names.insert(name);
		return names;
	}

protected:
	EventsOut Deserialise(const uint8_t* data, size_t size, const KeyContext& key, const std::string& variant) const override
	{
		std::string val_str(reinterpret_cast<const char*>(data), size);
		if(Log.ShouldLog(spdlog::level::trace))
			Log.Trace("Deserialising record value: '{}'", val_str);

		auto vit = Variants.find(variant);
		const auto& compiled = variant.empty() || vit == Variants.end() ? Base : vit->second;

		std::vector<std::string> matches;
		if(!compiled.Pattern->Match(val_str, matches))
			throw TranslationError("Failed to deserialise record (the text doesn't match the template): '" + val_str + "'");

		Captures captures;
		ReadEnv env;
		env.Common = &Set.Common;
		env.Out = &captures;
		env.Warn = [this](const std::string& msg){ Log.Warn("{}", msg); };
		std::string why;
		for(size_t i = 0; i < matches.size(); ++i)
			if(!CaptureFieldValue(compiled.Pattern->Fields[i], Value(std::move(matches[i])), env, why))
				throw TranslationError("Failed to deserialise " + why);

		auto resolution = ResolvePoint(captures, key, Log);
		std::string error;
		auto event = AssembleEvent(captures, nullptr, resolution, key, Set.Common, Log, error);
		if(!event)
			throw TranslationError("Failed to deserialise: " + error);

		EventsOut out;
		out.Items.push_back({event, DynamicOf(captures)});
		return out;
	}

private:
	struct Compiled
	{
		std::shared_ptr<const PlaceholderPattern> Pattern;
	};

	Compiled Build(const Pieces& pieces, bool escape)
	{
		Compiled compiled;
		compiled.Pattern = std::make_shared<PlaceholderPattern>(pieces, escape, true);
		Log.Debug("TemplateDeserialiser regex: '{}'", compiled.Pattern->Regex);
		return compiled;
	}

	const TemplateSet Set;
	LogHelpers Log;
	Compiled Base;
	std::map<std::string,Compiled> Variants;
};

}

std::shared_ptr<ISerialiser> CreateTemplateSerialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<TemplateSerialiser>(definition, env);
}

std::shared_ptr<IDeserialiser> CreateTemplateDeserialiser(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<TemplateDeserialiser>(definition, env);
}

std::shared_ptr<ISerialiser> CreateLiteralSerialiser(const Json::Value& definition, const CodecEnv&)
{
	if(!definition.isMember("Value"))
		throw TranslationError("A Literal codec needs a Value");
	auto text = definition["Value"].asString();
	return std::make_shared<LiteralSerialiser>(std::vector<uint8_t>(text.begin(), text.end()));
}

DynamicFields DynamicOf(const Captures& captures)
{
	DynamicFields dyn;
	for(const auto& [key, value] : captures)
		if(key.rfind("<DYN:", 0) == 0)
			dyn.emplace_back(key.substr(5, key.size()-6), value);
	return dyn;
}

} //namespace odc
