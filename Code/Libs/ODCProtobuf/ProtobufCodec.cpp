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
 * ProtobufCodec.cpp
 *
 *  The Protobuf codec: the layouts of the structured codecs, written as protobuf messages that are described by a descriptor set.
 *  The schema is read at run time by upb, so there is no generated code.
 *
 *  Author: Neil Stephens
 */

#include "SparkplugBDescriptor.h"
#include <opendatacon/Layout.h>
#include <fstream>
#include <iterator>
#include <memory>

//Last: it includes <stdatomic.h>, whose macros break later <atomic> includes
#include "php-upb.h"

namespace
{
using namespace odc;

struct ArenaDeleter { void operator()(upb_Arena* a) const { upb_Arena_Free(a); } };
using ArenaPtr = std::unique_ptr<upb_Arena, ArenaDeleter>;
struct PoolDeleter { void operator()(upb_DefPool* p) const { upb_DefPool_Free(p); } };
using PoolPtr = std::unique_ptr<upb_DefPool, PoolDeleter>;

ArenaPtr NewArena()
{
	ArenaPtr arena(upb_Arena_New());
	if(!arena)
		throw std::bad_alloc();
	return arena;
}

std::vector<char> DescriptorBytes(const std::string& name)
{
	if(name == "builtin:sparkplug_b")
		return std::vector<char>(reinterpret_cast<const char*>(sparkplug_b_desc), reinterpret_cast<const char*>(sparkplug_b_desc) + sparkplug_b_desc_size);
	if(name.rfind("builtin:", 0) == 0)
		throw TranslationError("There's no built-in descriptor set '" + name + "'");
	std::ifstream f(name, std::ios::binary);
	if(!f)
		throw TranslationError("Can't read the descriptor set '" + name + "'");
	return std::vector<char>(std::istreambuf_iterator<char>(f), {});
}

//The messages of a descriptor set. Immutable once made, so used from any thread.
class Schema
{
public:
	explicit Schema(const std::string& descriptor_set): Pool(upb_DefPool_New())
	{
		const auto bytes = DescriptorBytes(descriptor_set);
		auto arena = NewArena();
		auto set = google_protobuf_FileDescriptorSet_parse(bytes.data(), bytes.size(), arena.get());
		if(!set)
			throw TranslationError("'" + descriptor_set + "' isn't a descriptor set (make one with protoc --include_imports --descriptor_set_out)");
		size_t n = 0;
		auto files = google_protobuf_FileDescriptorSet_file(set, &n);
		for(size_t i = 0; i < n; ++i)
		{
			upb_Status status;
			upb_Status_Clear(&status);
			if(!upb_DefPool_AddFile(Pool.get(), files[i], &status))
				throw TranslationError("The descriptor set '" + descriptor_set + "' is bad: " + upb_Status_ErrorMessage(&status));
		}
	}
	const upb_MessageDef* Message(const std::string& name) const
	{
		auto def = upb_DefPool_FindMessageByName(Pool.get(), name.c_str());
		if(!def)
			throw TranslationError("There's no message called '" + name + "' in the descriptor set");
		return def;
	}
	const upb_DefPool* Get() const { return Pool.get(); }

private:
	PoolPtr Pool;
};

std::string SV(upb_StringView s) { return std::string(s.data, s.size); }

bool IsTimestamp(const upb_MessageDef* def)
{
	return upb_MessageDef_WellKnownType(def) == kUpb_WellKnown_Timestamp;
}

/*********************************************************************/
/*  Checking a layout against the schema                             */
/*********************************************************************/

const upb_FieldDef* FindField(const upb_MessageDef* def, const std::string& name)
{
	return upb_MessageDef_FindFieldByNameWithSize(def, name.data(), name.size());
}

void CheckNode(const Json::Value& node, const upb_MessageDef* msg, const Json::Value& fragments, const std::string& path, int depth);
void CheckOneof(const Json::Value& node, const upb_MessageDef* msg, const upb_OneofDef* oneof, const Json::Value& fragments, const std::string& path, int depth);

const upb_OneofDef* FindOneof(const upb_MessageDef* def, const std::string& name)
{
	auto* oneof = upb_MessageDef_FindOneofByNameWithSize(def, name.data(), name.size());
	return oneof && !upb_OneofDef_IsSynthetic(oneof) ? oneof : nullptr;
}

//a value that goes in a field
void CheckFieldValue(const Json::Value& node, const upb_FieldDef* field, const Json::Value& fragments, const std::string& path, int depth)
{
	if(depth > 64)
		throw TranslationError("The layout is nested too deeply, or has a $Ref that refers to itself (" + path + ")");
	if(node.isObject() && node.isMember("$Ref"))
	{
		const auto name = node["$Ref"].asString();
		if(!fragments.isMember(name))
			throw TranslationError("There's no fragment called '" + name + "' (" + path + ")");
		return CheckFieldValue(fragments[name], field, fragments, path, depth + 1);
	}
	if(node.isObject() && node.isMember("$Switch"))
	{
		if(node.isMember("$Cases"))
			for(const auto& name : node["$Cases"].getMemberNames())
				CheckFieldValue(node["$Cases"][name], field, fragments, path, depth + 1);
		if(node.isMember("$Default"))
			CheckFieldValue(node["$Default"], field, fragments, path, depth + 1);
		return;
	}
	if(node.isObject() && node.isMember("$Field"))
		return;
	const bool is_message = upb_FieldDef_CType(field) == kUpb_CType_Message;
	if(upb_FieldDef_IsRepeated(field) && node.isArray())
	{
		for(const auto& e : node)
		{
			if(is_message && e.isObject())
				CheckNode(e, upb_FieldDef_MessageSubDef(field), fragments, path + "[]", depth + 1);
			else if(is_message && !e.isString() && !e.isNull())
				throw TranslationError("An element of '" + path + "' has to be an object or a placeholder, as it's a message");
		}
		return;
	}
	if(node.isObject())
	{
		if(!is_message)
			throw TranslationError("'" + path + "' is not a message field, so it can't have members");
		CheckNode(node, upb_FieldDef_MessageSubDef(field), fragments, path, depth + 1);
		return;
	}
	if(node.isArray())
		throw TranslationError("'" + path + "' isn't a repeated field, so it can't be a list");
}

//an object, whose members are fields of the message
void CheckNode(const Json::Value& node, const upb_MessageDef* msg, const Json::Value& fragments, const std::string& path, int depth)
{
	if(node.isObject() && node.isMember("$Ref"))
	{
		const auto name = node["$Ref"].asString();
		if(!fragments.isMember(name))
			throw TranslationError("There's no fragment called '" + name + "' (" + path + ")");
		return CheckNode(fragments[name], msg, fragments, path, depth + 1);
	}
	if(node.isObject() && node.isMember("$Switch"))
	{
		if(node.isMember("$Cases"))
			for(const auto& name : node["$Cases"].getMemberNames())
				CheckNode(node["$Cases"][name], msg, fragments, path, depth + 1);
		if(node.isMember("$Default"))
			CheckNode(node["$Default"], msg, fragments, path, depth + 1);
		return;
	}
	if(!node.isObject())
		throw TranslationError("'" + path + "' has to be an object, to be a message " + upb_MessageDef_FullName(msg));
	for(const auto& name : node.getMemberNames())
	{
		if(!name.empty() && name[0] == '$')
			continue;
		const auto* field = FindField(msg, name);
		if(!field && FindOneof(msg, name))
		{
			//a oneof is a message of its members
			if(!node[name].isObject())
				throw TranslationError("The oneof '" + name + "' has to be an object that names the member (" + path + ")");
			CheckOneof(node[name], msg, FindOneof(msg, name), fragments, path + "." + name, 0);
			continue;
		}
		if(!field)
			throw TranslationError("The message " + std::string(upb_MessageDef_FullName(msg)) + " has no field '" + name + "' (" + path + ")");
		if(upb_FieldDef_IsMap(field))
			throw TranslationError("The field '" + name + "' is a map, which isn't supported (" + path + ")");
		CheckFieldValue(node[name], field, fragments, path + "." + name, depth + 1);
	}
}

//what's under a oneof's name: the member, in a fragment or switch, or direct
void CheckOneof(const Json::Value& node, const upb_MessageDef* msg, const upb_OneofDef* oneof, const Json::Value& fragments, const std::string& path, int depth)
{
	if(depth > 64)
		throw TranslationError("The layout is nested too deeply, or has a $Ref that refers to itself (" + path + ")");
	if(node.isObject() && node.isMember("$Ref"))
	{
		const auto name = node["$Ref"].asString();
		if(!fragments.isMember(name))
			throw TranslationError("There's no fragment called '" + name + "' (" + path + ")");
		return CheckOneof(fragments[name], msg, oneof, fragments, path, depth + 1);
	}
	if(node.isObject() && node.isMember("$Switch"))
	{
		if(node.isMember("$Cases"))
			for(const auto& name : node["$Cases"].getMemberNames())
				CheckOneof(node["$Cases"][name], msg, oneof, fragments, path, depth + 1);
		if(node.isMember("$Default"))
			CheckOneof(node["$Default"], msg, oneof, fragments, path, depth + 1);
		return;
	}
	for(const auto& name : node.getMemberNames())
	{
		if(!name.empty() && name[0] == '$')
			continue;
		const auto* field = FindField(msg, name);
		if(!field || upb_FieldDef_ContainingOneof(field) != oneof)
			throw TranslationError("'" + name + "' isn't a member of the oneof " + upb_OneofDef_Name(oneof) + " (" + path + ")");
		CheckFieldValue(node[name], field, fragments, path + "." + name, depth + 1);
	}
}

//The message that <ITEMS> is the repeated field of, in an envelope (null if there's none)
const upb_MessageDef* ItemsMessage(const Json::Value& node, const upb_MessageDef* msg, const Json::Value& fragments, int depth = 0)
{
	if(depth > 64 || !node.isObject())
		return nullptr;
	if(node.isMember("$Ref") && fragments.isMember(node["$Ref"].asString()))
		return ItemsMessage(fragments[node["$Ref"].asString()], msg, fragments, depth + 1);
	for(const auto& name : node.getMemberNames())
	{
		const auto* field = FindField(msg, name);
		if(!field || upb_FieldDef_CType(field) != kUpb_CType_Message)
			continue;
		if(node[name].isString() && node[name].asString() == "<ITEMS>" && upb_FieldDef_IsRepeated(field))
			return upb_FieldDef_MessageSubDef(field);
		if(!upb_FieldDef_IsRepeated(field))
			if(auto* found = ItemsMessage(node[name], upb_FieldDef_MessageSubDef(field), fragments, depth + 1))
				return found;
	}
	return nullptr;
}

void CheckDefinition(const Json::Value& def, const upb_MessageDef* root)
{
	const auto& fragments = def.isMember("Fragments") ? def["Fragments"] : Json::Value(Json::objectValue);
	const Json::Value* base_envelope = def.isMember("Envelope") ? &def["Envelope"] : nullptr;

	auto check_set = [&](const Json::Value& set, const std::string& where)
			     {
				     const Json::Value* envelope = set.isMember("Envelope") ? &set["Envelope"] : base_envelope;
				     if(set.isMember("Envelope"))
					     CheckNode(*envelope, root, fragments, where + "Envelope", 0);
				     if(!set.isMember("Item"))
					     return;
				     if(!envelope)
					     return CheckNode(set["Item"], root, fragments, where + "Item", 0);
				     const auto* item_msg = ItemsMessage(*envelope, root, fragments);
				     if(!item_msg)
					     throw TranslationError("There's an Item, but the Envelope has no <ITEMS> in a repeated field of messages (" + where + "Item)");
				     CheckNode(set["Item"], item_msg, fragments, where + "Item", 0);
			     };
	check_set(def, "");
	if(def.isMember("Variants"))
		for(const auto& name : def["Variants"].getMemberNames())
			if(def["Variants"][name].isObject())
				check_set(def["Variants"][name], "Variants." + name + ".");
}

/*********************************************************************/
/*  Data to message                                                  */
/*********************************************************************/

[[noreturn]] void Fail(const std::string& msg) { throw TranslationError(msg); }

Value ConvertTo(const Value& in, FieldType type, const upb_FieldDef* field, const ConvContext& cc)
{
	Value out;
	auto result = ConvertValue(in, type, out, OnRangeError::Error, cc);
	if(!result.Ok())
		Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "': " + result.Message);
	return out;
}

upb_StringView ArenaString(const std::string& s, upb_Arena* arena)
{
	char* p = static_cast<char*>(upb_Arena_Malloc(arena, s.size() ? s.size() : 1));
	if(!p)
		throw std::bad_alloc();
	std::copy(s.begin(), s.end(), p);
	return upb_StringView_FromDataAndSize(p, s.size());
}

upb_MessageValue ScalarValue(const Value& v, const upb_FieldDef* field, upb_Arena* arena, const ConvContext& cc)
{
	upb_MessageValue out{};
	switch(upb_FieldDef_CType(field))
	{
		case kUpb_CType_Bool:
			out.bool_val = std::get<bool>(ConvertTo(v, FieldType::Bool, field, cc));
			break;
		case kUpb_CType_Int32:
		case kUpb_CType_Int64:
		{
			const auto n = std::get<int64_t>(ConvertTo(v, FieldType::Int, field, cc));
			if(upb_FieldDef_CType(field) == kUpb_CType_Int32)
			{
				if(n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max())
					Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "': " + std::to_string(n) + " doesn't fit a 32 bit integer");
				out.int32_val = static_cast<int32_t>(n);
			}
			else
				out.int64_val = n;
			break;
		}
		case kUpb_CType_UInt32:
		case kUpb_CType_UInt64:
		{
			const auto n = std::get<uint64_t>(ConvertTo(v, FieldType::UInt, field, cc));
			if(upb_FieldDef_CType(field) == kUpb_CType_UInt32)
			{
				if(n > std::numeric_limits<uint32_t>::max())
					Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "': " + std::to_string(n) + " doesn't fit a 32 bit unsigned integer");
				out.uint32_val = static_cast<uint32_t>(n);
			}
			else
				out.uint64_val = n;
			break;
		}
		case kUpb_CType_Float:
			out.float_val = static_cast<float>(std::get<double>(ConvertTo(v, FieldType::Double, field, cc)));
			break;
		case kUpb_CType_Double:
			out.double_val = std::get<double>(ConvertTo(v, FieldType::Double, field, cc));
			break;
		case kUpb_CType_String:
			out.str_val = ArenaString(std::get<std::string>(ConvertTo(v, FieldType::Text, field, cc)), arena);
			break;
		case kUpb_CType_Bytes:
		{
			const auto bytes = std::get<Bytes>(ConvertTo(v, FieldType::Bytes, field, cc));
			out.str_val = ArenaString(std::string(bytes.begin(), bytes.end()), arena);
			break;
		}
		case kUpb_CType_Enum:
		{
			const auto* enum_def = upb_FieldDef_EnumSubDef(field);
			if(std::holds_alternative<std::string>(v))
			{
				const auto& name = std::get<std::string>(v);
				const auto* value = upb_EnumDef_FindValueByNameWithSize(enum_def, name.data(), name.size());
				if(!value)
					Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "': '" + name + "' isn't a " + upb_EnumDef_FullName(enum_def));
				out.int32_val = upb_EnumValueDef_Number(value);
			}
			else
			{
				const auto n = std::get<int64_t>(ConvertTo(v, FieldType::Int, field, cc));
				if(n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max())
					Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "': " + std::to_string(n) + " isn't a " + upb_EnumDef_FullName(enum_def));
				out.int32_val = static_cast<int32_t>(n);
			}
			break;
		}
		case kUpb_CType_Message:
			Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "' is a message, so it needs members");
	}
	return out;
}

void FillMessage(upb_Message* msg, const upb_MessageDef* def, const Data& data, upb_Arena* arena, const ConvContext& cc);

upb_Message* MakeMessage(const upb_FieldDef* field, const Data& data, upb_Arena* arena, const ConvContext& cc)
{
	const auto* sub_def = upb_FieldDef_MessageSubDef(field);
	auto* sub = upb_Message_New(upb_MessageDef_MiniTable(sub_def), arena);
	if(!sub)
		throw std::bad_alloc();
	if(IsTimestamp(sub_def))
	{
		if(data.Type != Data::Kind::Scalar)
			Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "' is a Timestamp, so it needs a time");
		const auto ms = std::get<TimeValue>(ConvertTo(data.Scalar, FieldType::Time, field, cc)).Ms;
		upb_MessageValue seconds{}, nanos{};
		seconds.int64_val = static_cast<int64_t>(ms / 1000);
		nanos.int32_val = static_cast<int32_t>((ms % 1000) * 1000000);
		upb_Message_SetFieldByDef(sub, upb_MessageDef_FindFieldByName(sub_def, "seconds"), seconds, arena);
		upb_Message_SetFieldByDef(sub, upb_MessageDef_FindFieldByName(sub_def, "nanos"), nanos, arena);
		return sub;
	}
	if(data.Type != Data::Kind::Map)
		Fail("The field '" + std::string(upb_FieldDef_Name(field)) + "' is a message, so it needs members");
	FillMessage(sub, sub_def, data, arena, cc);
	return sub;
}

void FillMessage(upb_Message* msg, const upb_MessageDef* def, const Data& data, upb_Arena* arena, const ConvContext& cc)
{
	for(const auto& [key, value] : data.Entries)
	{
		if(value.Type == Data::Kind::Null)
			continue;
		const auto name = ValueToText(key, cc);
		const auto* field = FindField(def, name);
		if(!field && FindOneof(def, name))
		{
			//the members of a oneof, under its name
			if(value.Type != Data::Kind::Map)
				Fail("The oneof '" + name + "' needs the member that's set");
			FillMessage(msg, def, value, arena, cc);
			continue;
		}
		if(!field)
			Fail(std::string("The message ") + upb_MessageDef_FullName(def) + " has no field '" + name + "'");
		const bool is_message = upb_FieldDef_CType(field) == kUpb_CType_Message;
		if(upb_FieldDef_IsRepeated(field))
		{
			if(value.Type != Data::Kind::Array)
				Fail("The field '" + name + "' is repeated, so it needs a list");
			auto array = upb_Message_Mutable(msg, field, arena).array;
			for(const auto& element : value.Elements)
			{
				if(element.Type == Data::Kind::Null)
					continue;
				upb_MessageValue mv{};
				if(is_message)
					mv.msg_val = MakeMessage(field, element, arena, cc);
				else
				{
					if(element.Type != Data::Kind::Scalar)
						Fail("An element of the field '" + name + "' has to be a value");
					mv = ScalarValue(element.Scalar, field, arena, cc);
				}
				if(!upb_Array_Append(array, mv, arena))
					throw std::bad_alloc();
			}
			continue;
		}
		upb_MessageValue mv{};
		if(is_message)
			mv.msg_val = MakeMessage(field, value, arena, cc);
		else
		{
			if(value.Type != Data::Kind::Scalar)
				Fail("The field '" + name + "' has to be a value");
			mv = ScalarValue(value.Scalar, field, arena, cc);
		}
		if(!upb_Message_SetFieldByDef(msg, field, mv, arena))
			throw std::bad_alloc();
	}
}

/*********************************************************************/
/*  Message to data                                                  */
/*********************************************************************/

Data ScalarData(upb_MessageValue v, const upb_FieldDef* field)
{
	switch(upb_FieldDef_CType(field))
	{
		case kUpb_CType_Bool: return Data::FromValue(static_cast<bool>(v.bool_val));
		case kUpb_CType_Int32: return Data::FromValue(static_cast<int64_t>(v.int32_val));
		case kUpb_CType_Int64: return Data::FromValue(static_cast<int64_t>(v.int64_val));
		case kUpb_CType_UInt32: return Data::FromValue(static_cast<uint64_t>(v.uint32_val));
		case kUpb_CType_UInt64: return Data::FromValue(static_cast<uint64_t>(v.uint64_val));
		case kUpb_CType_Float: return Data::FromValue(static_cast<double>(v.float_val));
		case kUpb_CType_Double: return Data::FromValue(static_cast<double>(v.double_val));
		case kUpb_CType_String: return Data::FromValue(SV(v.str_val));
		case kUpb_CType_Bytes:
		{
			auto p = reinterpret_cast<const uint8_t*>(v.str_val.data);
			return Data::FromValue(Bytes(p, p + v.str_val.size));
		}
		case kUpb_CType_Enum:
		{
			const auto* name = upb_EnumDef_FindValueByNumber(upb_FieldDef_EnumSubDef(field), v.int32_val);
			if(name)
				return Data::FromValue(std::string(upb_EnumValueDef_Name(name)));
			return Data::FromValue(static_cast<int64_t>(v.int32_val));
		}
		case kUpb_CType_Message: break;
	}
	return Data::Null();
}

Data ToData(const upb_Message* msg, const upb_MessageDef* def, int depth);

Data MessageData(const upb_Message* sub, const upb_MessageDef* sub_def, int depth)
{
	if(IsTimestamp(sub_def))
	{
		const auto* seconds = upb_MessageDef_FindFieldByName(sub_def, "seconds");
		const auto* nanos = upb_MessageDef_FindFieldByName(sub_def, "nanos");
		const auto s = upb_Message_GetFieldByDef(sub, seconds).int64_val;
		const auto n = upb_Message_GetFieldByDef(sub, nanos).int32_val;
		return Data::FromValue(TimeValue{static_cast<uint64_t>(s * 1000 + n / 1000000)});
	}
	return ToData(sub, sub_def, depth + 1);
}

Data ToData(const upb_Message* msg, const upb_MessageDef* def, int depth)
{
	if(depth > 64)
		Fail("The message is nested too deeply");
	auto map = Data::NewMap();
	const int count = upb_MessageDef_FieldCount(def);
	for(int i = 0; i < count; ++i)
	{
		const auto* field = upb_MessageDef_Field(def, i);
		if(upb_FieldDef_IsMap(field))
			continue;
		const std::string name = upb_FieldDef_Name(field);
		const bool is_message = upb_FieldDef_CType(field) == kUpb_CType_Message;
		if(upb_FieldDef_IsRepeated(field))
		{
			const auto* array = upb_Message_GetFieldByDef(msg, field).array_val;
			const size_t size = array ? upb_Array_Size(array) : 0;
			if(!size)
				continue;
			auto list = Data::NewArray();
			for(size_t k = 0; k < size; ++k)
			{
				const auto element = upb_Array_Get(array, k);
				list.Elements.push_back(is_message ? MessageData(element.msg_val, upb_FieldDef_MessageSubDef(field), depth) : ScalarData(element, field));
			}
			map.Entries.emplace_back(Value(name), std::move(list));
			continue;
		}
		//a field that has presence is there if it was set. One that hasn't is always there, as its default if it wasn't.
		if(upb_FieldDef_HasPresence(field) && !upb_Message_HasFieldByDef(msg, field))
			continue;
		if(is_message)
		{
			if(!upb_Message_HasFieldByDef(msg, field))
				continue;
			map.Entries.emplace_back(Value(name), MessageData(upb_Message_GetFieldByDef(msg, field).msg_val, upb_FieldDef_MessageSubDef(field), depth));
		}
		else
			map.Entries.emplace_back(Value(name), ScalarData(upb_Message_GetFieldByDef(msg, field), field));
	}
	//a oneof's member is also there under the name of the oneof
	for(int i = 0; i < upb_MessageDef_OneofCount(def); ++i)
	{
		const auto* oneof = upb_MessageDef_Oneof(def, i);
		if(upb_OneofDef_IsSynthetic(oneof))
			continue;
		const auto* member = upb_Message_WhichOneofByDef(msg, oneof);
		if(!member)
			continue;
		auto holder = Data::NewMap();
		const std::string member_name = upb_FieldDef_Name(member);
		if(const auto* found = map.Find(Value(member_name)))
			holder.Entries.emplace_back(Value(member_name), *found);
		map.Entries.emplace_back(Value(std::string(upb_OneofDef_Name(oneof))), std::move(holder));
	}
	return map;
}

/*********************************************************************/
/*  Framing                                                          */
/*********************************************************************/

void PutVarint(Bytes& out, uint64_t v)
{
	while(v >= 0x80)
	{
		out.push_back(static_cast<uint8_t>(v | 0x80));
		v >>= 7;
	}
	out.push_back(static_cast<uint8_t>(v));
}
uint64_t GetVarint(const uint8_t*& p, const uint8_t* end)
{
	uint64_t v = 0;
	for(int shift = 0; shift < 64; shift += 7)
	{
		if(p == end)
			Fail("The message ends inside its header");
		const uint8_t b = *p++;
		v |= static_cast<uint64_t>(b & 0x7F) << shift;
		if(!(b & 0x80))
			return v;
	}
	Fail("The header has a bad length");
}
uint64_t ZigZag(int64_t n) { return (static_cast<uint64_t>(n) << 1) ^ static_cast<uint64_t>(n >> 63); }
int64_t UnZigZag(uint64_t n) { return static_cast<int64_t>(n >> 1) ^ -static_cast<int64_t>(n & 1); }

class Framing
{
public:
	enum class Kind { None, Confluent, LengthPrefix };

	explicit Framing(const Json::Value& def)
	{
		if(def.isNull())
			return;
		if(!def.isObject() || !def.isMember("Type"))
			Fail("Framing has to be an object with a Type");
		const auto type = def["Type"].asString();
		if(type == "LengthPrefix")
			Type = Kind::LengthPrefix;
		else if(type == "ConfluentSchemaRegistry")
		{
			Type = Kind::Confluent;
			if(!def.isMember("SchemaId") || !def["SchemaId"].isUInt())
				Fail("ConfluentSchemaRegistry framing needs a SchemaId (the id isn't looked up in a registry)");
			SchemaId = def["SchemaId"].asUInt();
			if(def.isMember("MessageIndexes"))
			{
				if(!def["MessageIndexes"].isArray())
					Fail("MessageIndexes has to be a list of numbers");
				for(const auto& i : def["MessageIndexes"])
					Indexes.push_back(i.asInt64());
			}
			else
				Indexes = {0}
			;
		}
		else
			Fail("The framing '" + type + "' isn't known: it can be ConfluentSchemaRegistry or LengthPrefix");
	}

	Bytes Wrap(Bytes&& body) const
	{
		switch(Type)
		{
			case Kind::None: return std::move(body);
			case Kind::LengthPrefix:
			{
				Bytes out;
				PutVarint(out, body.size());
				out.insert(out.end(), body.begin(), body.end());
				return out;
			}
			case Kind::Confluent:
			{
				Bytes out {0};
				for(int shift = 24; shift >= 0; shift -= 8)
					out.push_back(static_cast<uint8_t>(SchemaId >> shift));
				//[0] is one byte
				if(Indexes.size() == 1 && Indexes[0] == 0)
					out.push_back(0);
				else
				{
					PutVarint(out, ZigZag(static_cast<int64_t>(Indexes.size())));
					for(auto i : Indexes)
						PutVarint(out, ZigZag(i));
				}
				out.insert(out.end(), body.begin(), body.end());
				return out;
			}
		}
		return body;
	}

	//Returns where the message starts
	std::pair<const uint8_t*, size_t> Unwrap(const uint8_t* data, size_t size) const
	{
		const auto* p = data;
		const auto* end = data + size;
		switch(Type)
		{
			case Kind::None: break;
			case Kind::LengthPrefix:
			{
				const auto length = GetVarint(p, end);
				if(length != static_cast<uint64_t>(end - p))
					Fail("The length prefix says " + std::to_string(length) + " bytes, but the message has " + std::to_string(end - p));
				break;
			}
			case Kind::Confluent:
			{
				if(size < 6 || *p != 0)
					Fail("The message doesn't start with the Confluent magic byte and schema id");
				uint32_t id = 0;
				for(int i = 1; i <= 4; ++i)
					id = (id << 8) | p[i];
				if(id != SchemaId)
					Fail("The schema id is " + std::to_string(id) + ", not " + std::to_string(SchemaId));
				p += 5;
				std::vector<int64_t> indexes;
				const auto count = UnZigZag(GetVarint(p, end));
				if(count == 0)
					indexes = {0}
				;
				else
				{
					if(count < 0 || count > 64)
						Fail("The message indexes in the header are bad");
					for(int64_t i = 0; i < count; ++i)
						indexes.push_back(UnZigZag(GetVarint(p, end)));
				}
				if(indexes != Indexes)
					Fail("The message indexes in the header aren't the ones that the codec is for");
				break;
			}
		}
		return {p, static_cast<size_t>(end - p)};
	}

private:
	Kind Type = Kind::None;
	uint32_t SchemaId = 0;
	std::vector<int64_t> Indexes;
};

/*********************************************************************/
/*  The format                                                       */
/*********************************************************************/

class ProtobufFormat: public IWireFormat
{
public:
	ProtobufFormat(const Json::Value& def, const CodecEnv&):
		Pool(def.isMember("DescriptorSet") && def["DescriptorSet"].isString() ? def["DescriptorSet"].asString() : throw TranslationError("A Protobuf codec needs a DescriptorSet")),
		Root(Pool.Message(RootName(def))),
		Frame(def.isMember("Framing") ? def["Framing"] : Json::Value())
	{
		if(!def.isMember("Item") && !def.isMember("Envelope") && !def.isMember("Variants"))
			throw TranslationError("A Protobuf codec needs an Item (or an Envelope), written with the names of the fields of " + std::string(upb_MessageDef_FullName(Root)));
		CheckDefinition(def, Root);
	}

	Bytes Encode(const Data& data, const ConvContext& cc) const override
	{
		auto arena = NewArena();
		auto* msg = upb_Message_New(upb_MessageDef_MiniTable(Root), arena.get());
		if(!msg)
			throw std::bad_alloc();
		if(data.Type != Data::Kind::Map)
			throw TranslationError("A Protobuf message has to be made of members");
		FillMessage(msg, Root, data, arena.get(), cc);
		char* buf = nullptr;
		size_t size = 0;
		if(upb_Encode(msg, upb_MessageDef_MiniTable(Root), 0, arena.get(), &buf, &size) != kUpb_EncodeStatus_Ok)
			throw TranslationError("The message couldn't be encoded");
		return Frame.Wrap(Bytes(reinterpret_cast<uint8_t*>(buf), reinterpret_cast<uint8_t*>(buf) + size));
	}

	Data Decode(const uint8_t* data, size_t size) const override
	{
		const auto [body, body_size] = Frame.Unwrap(data, size);
		auto arena = NewArena();
		auto* msg = upb_Message_New(upb_MessageDef_MiniTable(Root), arena.get());
		if(!msg)
			throw std::bad_alloc();
		//strings are copied into the arena, so the input can go away
		const auto status = upb_Decode(reinterpret_cast<const char*>(body), body_size, msg, upb_MessageDef_MiniTable(Root),
			upb_DefPool_ExtensionRegistry(Pool.Get()), 0, arena.get());
		if(status != kUpb_DecodeStatus_Ok)
			throw TranslationError(std::string("The message isn't a valid ") + upb_MessageDef_FullName(Root) + ": " + upb_DecodeStatus_String(status));
		return ToData(msg, Root, 0);
	}

private:
	const Schema Pool;
	const upb_MessageDef* Root;
	const Framing Frame;

	static std::string RootName(const Json::Value& def)
	{
		if(def.isMember("Message"))
			return def["Message"].asString();
		if(def["DescriptorSet"].asString() == "builtin:sparkplug_b")
			return "org.eclipse.tahu.protobuf.Payload";
		throw TranslationError("A Protobuf codec needs the full name of its Message");
	}
};

}

extern "C" void RegisterProtobufCodec()
{
	odc::RegisterStructuredCodec("Protobuf", [](const Json::Value& def, const odc::CodecEnv& env)
		{
			return std::make_shared<ProtobufFormat>(def, env);
		});
}
