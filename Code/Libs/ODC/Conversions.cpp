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
 * Conversions.cpp
 *
 *  The global registry of named conversions, and the built-in ones.
 *
 *  Author: Neil Stephens
 */

#include <opendatacon/FieldModel.h>
#include <spdlog/fmt/fmt.h>
#include <cmath>
#include <limits>
#include <mutex>

namespace odc
{

DateTimeOptions TranslationDateTimeOptions(const Json::Value& json, const DateTimeOptions& base)
{
	if(!json.isObject())
		throw TranslationError("DateTimeOptions must be an object");
	if(json.isMember("Style") && json["Style"].asString() != "chrono")
		throw TranslationError("DateTimeOptions Style can only be 'chrono' in translation (the legacy %e style isn't supported)");
	auto options = base;
	options.style = DateTimeFormatStyle::Chrono;
	Json::Value merged(Json::objectValue);
	merged["Zone"] = options.zone;
	merged["Format"] = options.format;
	for(const auto& name : {"Zone", "Format", "Ambiguous"})
		if(json.isMember(name))
			merged[name] = json[name];
	try
	{
		auto from_json = datetime_options_from_json(merged);
		options.zone = from_json.zone;
		options.format = from_json.format;
		options.ambiguous = json.isMember("Ambiguous") ? from_json.ambiguous : options.ambiguous;
	}
	catch(const std::exception& e)
	{
		throw TranslationError(std::string("Invalid DateTimeOptions: ") + e.what());
	}
	for(const auto* legacy : {"%S.%e", "%T.%e", "%OS.%e"})
		if(options.format.find(legacy) != std::string::npos)
			throw TranslationError("The DateTimeOptions Format '" + options.format + "' has '" + legacy + "', the legacy way to write milliseconds. "
				"In the chrono style %S already has them: use "+ std::string(legacy).substr(0, std::string(legacy).find('.')));
	try
	{
		since_epoch_to_datetime(msSinceEpoch(), options);
	}
	catch(const std::exception& e)
	{
		throw TranslationError(std::string("Invalid DateTimeOptions: ") + e.what());
	}
	return options;
}

namespace
{

class FunctionConversion: public ICompiledConversion
{
public:
	using Func = std::function<ConvResult (const Value&, Value&)>;
	FunctionConversion(Func w, Func r): W(std::move(w)), R(std::move(r)) {}
	ConvResult Write(const Value& in, Value& out) const override { return W(in, out); }
	ConvResult Read(const Value& in, Value& out) const override { return R(in, out); }
private:
	Func W, R;
};

class FunctionConversionType: public IConversionType
{
public:
	using CompileFunc = std::function<std::shared_ptr<const ICompiledConversion>(const ConversionSpec&, std::string&)>;
	FunctionConversionType(std::string name, CompileFunc compile): N(std::move(name)), C(std::move(compile)) {}
	std::string Name() const override { return N; }
	std::shared_ptr<const ICompiledConversion> Compile(const ConversionSpec& spec, std::string& error) const override { return C(spec, error); }
private:
	std::string N;
	CompileFunc C;
};

ConvResult Identity(const Value& in, Value& out)
{
	out = in;
	return {};
}

//Wraps the result of a ConvertValue(), whose warning (if any) is kept
std::shared_ptr<const ICompiledConversion> ToType(FieldType type, const ConversionSpec& spec, bool parse_text_on_read)
{
	auto cc = spec.Context;
	auto pol = spec.Policy;
	return std::make_shared<FunctionConversion>(
		[=](const Value& in, Value& out){ return ConvertValue(in, type, out, pol, cc); },
		[=](const Value& in, Value& out)
		{
			if(parse_text_on_read && std::holds_alternative<std::string>(in))
				return ConvertValue(in, type, out, pol, cc);
			return Identity(in, out);
		});
}

//The text that a value has as a key in a map
std::string MapKeyText(const Value& v)
{
	if(auto b = std::get_if<bool>(&v))
		return *b ? "true" : "false";
	if(auto d = std::get_if<double>(&v))
		return fmt::format("{}", *d);
	if(auto f = std::get_if<float>(&v))
		return fmt::format("{}", *f);
	return ValueDescription(v);
}

std::string JsonKeyText(const Json::Value& v)
{
	if(v.isBool())
		return v.asBool() ? "true" : "false";
	if(v.isString())
		return v.asString();
	if(v.isInt64())
		return std::to_string(v.asInt64());
	if(v.isUInt64())
		return std::to_string(v.asUInt64());
	return fmt::format("{}", v.asDouble());
}

bool JsonToValue(const Json::Value& j, Value& out)
{
	if(j.isBool()) out = j.asBool();
	else if(j.isInt64()) out = j.asInt64();
	else if(j.isUInt64()) out = j.asUInt64();
	else if(j.isDouble()) out = j.asDouble();
	else if(j.isString()) out = j.asString();
	else return false;
	return true;
}

std::shared_ptr<const ICompiledConversion> CompileMap(const ConversionSpec& spec, std::string& error)
{
	using Table = std::map<std::string,Value>;
	//a table is an object, or a list of [from, to] pairs (where the first of any repeated "from" counts)
	using Pairs = std::vector<std::pair<std::string,Value>>;
	auto read_pairs = [&](const char* member, Pairs& out, bool& is_list)->bool
				{
					const auto& table = spec.Options[member];
					is_list = table.isArray();
					if(!table.isObject() && !table.isArray())
					{
						error = std::string("'") + member + "' has to be an object, or a list of [from, to] pairs";
						return false;
					}
					auto add = [&](const std::string& from, const Json::Value& to)->bool
						     {
							     Value v;
							     if(!JsonToValue(to, v))
							     {
								     error = std::string("The ") + member + " value for '" + from + "' has to be a boolean, number or text";
								     return false;
							     }
							     out.emplace_back(from, v);
							     return true;
						     };
					if(table.isObject())
					{
						for(const auto& key : table.getMemberNames())
							if(!add(key, table[key]))
								return false;
						return true;
					}
					for(const auto& pair : table)
					{
						Value from;
						if(!pair.isArray() || pair.size() != 2 || !JsonToValue(pair[0], from))
						{
							error = std::string("Each entry of '") + member + "' has to be a [from, to] pair of booleans, numbers or text";
							return false;
						}
						if(!add(MapKeyText(from), pair[1]))
							return false;
					}
					return true;
				};
	if(!spec.Options.isMember("Map"))
	{
		error = "The Map conversion needs a 'Map'";
		return nullptr;
	}
	Pairs write_pairs;
	bool map_is_list = false;
	if(!read_pairs("Map", write_pairs, map_is_list))
		return nullptr;
	auto write_table = std::make_shared<Table>();
	auto read_table = std::make_shared<Table>();
	for(const auto& [from, to] : write_pairs)
		write_table->emplace(from, to);
	if(spec.Options.isMember("MapRead"))
	{
		Pairs read_pairs_;
		bool read_is_list = false;
		if(!read_pairs("MapRead", read_pairs_, read_is_list))
			return nullptr;
		for(const auto& [from, to] : read_pairs_)
			read_table->emplace(from, to);
	}
	else
	{
		//when reading, the Map is turned around
		for(const auto& [from, to] : write_pairs)
		{
			if(!read_table->emplace(MapKeyText(to), Value(from)).second && !map_is_list)
			{
				error = "More than one key of the Map has the value '" + MapKeyText(to) + "', and the order of the keys of an object isn't kept, "
				        "so which one is read back isn't decided. Give a MapRead, or write the Map as a list of [from, to] pairs (the first counts).";
				return nullptr;
			}
		}
	}
	auto pol = spec.Policy;
	auto lookup = [pol](const std::shared_ptr<Table>& table, const Value& in, Value& out)->ConvResult
			  {
				  if(IsAbsent(in))
				  {
					  out = in;
					  return {};
				  }
				  auto it = table->find(MapKeyText(in));
				  if(it != table->end())
				  {
					  out = it->second;
					  return {};
				  }
				  auto msg = "'" + MapKeyText(in) + "' isn't in the map";
				  if(pol == OnRangeError::Default)
				  {
					  out = std::monostate();
					  return {ConvResult::Status::Ok, msg + ". Using the default."};
				  }
				  return ConvResult::Range(msg);
			  };
	return std::make_shared<FunctionConversion>(
		[=](const Value& in, Value& out){ return lookup(write_table, in, out); },
		[=](const Value& in, Value& out){ return lookup(read_table, in, out); });
}

std::shared_ptr<const ICompiledConversion> CompileScale(const ConversionSpec& spec, std::string& error)
{
	if(!spec.Options.isMember("Factor") || !spec.Options["Factor"].isNumeric() || spec.Options["Factor"].asDouble() == 0.0)
	{
		error = "The Scale conversion needs a non-zero numeric 'Factor'";
		return nullptr;
	}
	const double factor = spec.Options["Factor"].asDouble();
	auto cc = spec.Context;
	auto pol = spec.Policy;
	auto scale = [=](double f)
			 {
				 return [=](const Value& in, Value& out)->ConvResult
					  {
						  Value d;
						  auto res = ConvertValue(in, FieldType::Double, d, pol, cc);
						  if(!res.Ok() || IsAbsent(in))
						  {
							  out = in;
							  return res;
						  }
						  out = std::get<double>(d) * f;
						  return {};
					  };
			 };
	return std::make_shared<FunctionConversion>(scale(factor), scale(1.0/factor));
}

std::shared_ptr<const ICompiledConversion> CompileInt32Bits(const ConversionSpec& spec, std::string&)
{
	auto cc = spec.Context;
	auto pol = spec.Policy;
	return std::make_shared<FunctionConversion>(
		[=](const Value& in, Value& out)->ConvResult
		{
			if(IsAbsent(in))
			{
				out = in;
				return {};
			}
			Value i;
			auto res = ConvertValue(in, FieldType::Int, i, pol, cc);
			if(!res.Ok())
				return res;
			auto n = std::get<int64_t>(i);
			if(n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max())
			{
				auto msg = "Value doesn't fit a signed 32 bit integer: " + std::to_string(n);
				if(pol == OnRangeError::Error)
					return ConvResult::Range(msg);
				if(pol == OnRangeError::Default)
				{
					out = uint64_t(0);
					return {ConvResult::Status::Ok, msg + ". Using the default."};
				}
				n = n < 0 ? std::numeric_limits<int32_t>::min() : std::numeric_limits<int32_t>::max();
				res.Message = msg + ". Clamped.";
			}
			out = uint64_t(static_cast<uint32_t>(static_cast<int32_t>(n)));
			return res;
		},
		[=](const Value& in, Value& out)->ConvResult
		{
			if(IsAbsent(in))
			{
				out = in;
				return {};
			}
			Value u;
			auto res = ConvertValue(in, FieldType::UInt, u, pol, cc);
			if(!res.Ok())
				return res;
			out = int64_t(static_cast<int32_t>(static_cast<uint32_t>(std::get<uint64_t>(u))));
			return res;
		});
}

std::shared_ptr<const ICompiledConversion> CompileDateTime(const ConversionSpec& spec, std::string& error)
{
	DateTimeOptions options;
	try
	{
		options = TranslationDateTimeOptions(spec.Options, spec.Context.DateTime);
	}
	catch(const std::exception& e)
	{
		error = e.what();
		return nullptr;
	}
	auto cc = spec.Context;
	auto pol = spec.Policy;
	return std::make_shared<FunctionConversion>(
		[=](const Value& in, Value& out)->ConvResult
		{
			if(IsAbsent(in))
			{
				out = in;
				return {};
			}
			Value t;
			auto res = ConvertValue(in, FieldType::Time, t, pol, cc);
			if(!res.Ok())
				return res;
			try
			{
				out = since_epoch_to_datetime(std::get<TimeValue>(t).Ms, options);
			}
			catch(const std::exception& e)
			{
				return ConvResult::Fail(std::string("Can't format a date and time: ") + e.what());
			}
			return {};
		},
		[=](const Value& in, Value& out)->ConvResult
		{
			auto text = std::get_if<std::string>(&in);
			if(!text)
				return Identity(in, out);
			try
			{
				out = TimeValue{datetime_to_since_epoch(*text, options)};
			}
			catch(const std::exception& e)
			{
				return ConvResult::Fail("Can't read the date and time '" + *text + "': " + e.what());
			}
			return {};
		});
}

std::shared_ptr<const ICompiledConversion> CompileNumber(const ConversionSpec& spec, std::string&)
{
	auto cc = spec.Context;
	auto pol = spec.Policy;
	return std::make_shared<FunctionConversion>(
		[=](const Value& in, Value& out)->ConvResult
		{
			//a number stays what it is; the rest becomes a number
			if(std::holds_alternative<int64_t>(in) || std::holds_alternative<uint64_t>(in) || std::holds_alternative<double>(in) || std::holds_alternative<float>(in) || IsAbsent(in))
			{
				out = in;
				return {};
			}
			if(std::holds_alternative<bool>(in) || std::holds_alternative<EnumValue>(in) || std::holds_alternative<TimeValue>(in))
				return ConvertValue(in, FieldType::UInt, out, pol, cc);
			Value i;
			if(ConvertValue(in, FieldType::Int, i, OnRangeError::Error, cc).Ok())
			{
				if(std::holds_alternative<std::string>(in) && std::to_string(std::get<int64_t>(i)) != std::get<std::string>(in))
					return ConvertValue(in, FieldType::Double, out, pol, cc);
				out = i;
				return {};
			}
			return ConvertValue(in, FieldType::Double, out, pol, cc);
		},
		[=](const Value& in, Value& out){ return Identity(in, out); });
}

struct Registry
{
	std::mutex Mutex;
	std::map<std::string,std::shared_ptr<const IConversionType>> Types;

	Registry()
	{
		auto add = [&](const std::string& name, FunctionConversionType::CompileFunc compile)
			     {
				     Types[name] = std::make_shared<FunctionConversionType>(name, std::move(compile));
			     };
		auto simple = [&](const std::string& name, FieldType type, bool parse_on_read)
				  {
					  add(name, [=](const ConversionSpec& spec, std::string&){ return ToType(type, spec, parse_on_read); });
				  };
		simple("Integer", FieldType::Int, true);
		simple("Boolean", FieldType::Bool, true);
		simple("Text", FieldType::Text, false);
		simple("Bytes", FieldType::Bytes, false);
		simple("Float32", FieldType::Float, true);
		simple("Float64", FieldType::Double, true);
		add("Number", CompileNumber);
		add("Int32Bits", CompileInt32Bits);
		add("DateTime", CompileDateTime);
		add("Scale", CompileScale);
		add("Map", CompileMap);
		//Only marks that a value is a time: a Protobuf codec writes it as a Timestamp message
		add("google.protobuf.Timestamp", [](const ConversionSpec&, std::string&)
			{
				return std::make_shared<FunctionConversion>(
					[](const Value& in, Value& out){ return ConvertValue(in, FieldType::Time, out, OnRangeError::Error, {}); },
					[](const Value& in, Value& out){ return Identity(in, out); });
			});
	}
};

Registry& GetRegistry()
{
	//Deliberately leaked: registered conversions can be code in (possibly dynamically loaded) modules.
	static Registry& registry = *new Registry;
	return registry;
}

}

void ConversionRegistry::Register(std::shared_ptr<const IConversionType> type)
{
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	if(!reg.Types.emplace(type->Name(), type).second)
		throw std::invalid_argument("A conversion called '" + type->Name() + "' is already registered");
}

std::shared_ptr<const IConversionType> ConversionRegistry::Find(const std::string& name)
{
	auto& reg = GetRegistry();
	std::scoped_lock lck(reg.Mutex);
	auto it = reg.Types.find(name);
	return it == reg.Types.end() ? nullptr : it->second;
}

std::shared_ptr<const IConversionType> ConversionRegistry::FromFunctions(const std::string& name,
	std::function<std::shared_ptr<const ICompiledConversion>(const ConversionSpec&, std::string&)> compile)
{
	return std::make_shared<FunctionConversionType>(name, std::move(compile));
}

} //namespace odc
