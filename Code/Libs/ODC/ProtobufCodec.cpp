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
 *  Author: Neil Stephens
 */

/*
 *  The Protobuf codec: the layouts of the structured codecs, written as protobuf messages that are described by a descriptor set.
 *  The schema is read at run time (ProtoSchema.h), so there is no generated code. A layout's data (Data) is written straight to the wire, and read
 *  straight from it, with the primitives of pb.h: there's no message object in between.
 *
 *  Writing: fields are in field number order, whatever the order of the layout, and a field without presence that has its default isn't written
 *  (as protoc's own code does). Reading: any order; a repeated number can be packed or not; fields that aren't known are skipped; the last member of a
 *  oneof wins; a field without presence is there as its default if the message hasn't got it. Not supported: maps, groups, extensions.
 */
#include "Codecs.h"
#include "ProtoSchema.h"
#include <opendatacon/Layout.h>
#include <algorithm>
#include <limits>

#include "pb.h"

namespace odc
{

namespace
{
using namespace protobuf;

const int MaxDepth = 64;

[[noreturn]] void Fail(const std::string& msg) { throw TranslationError(msg); }

/*********************************************************************/
/*  Checking a layout against the schema                             */
/*********************************************************************/

void CheckNode(const Json::Value& node, const Message& msg, const Json::Value& fragments, const std::string& path, int depth);
void CheckOneof(const Json::Value& node, const Message& msg, const Oneof& oneof, const Json::Value& fragments, const std::string& path, int depth);

//a value that goes in a field
void CheckFieldValue(const Json::Value& node, const Field& field, const Json::Value& fragments, const std::string& path, int depth)
{
	if(depth > MaxDepth)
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
	const bool is_message = field.Type == Kind::Message;
	if(field.Repeated && node.isArray())
	{
		for(const auto& e : node)
		{
			if(is_message && e.isObject())
				CheckNode(e, *field.Msg, fragments, path + "[]", depth + 1);
			else if(is_message && !e.isString() && !e.isNull())
				throw TranslationError("An element of '" + path + "' has to be an object or a placeholder, as it's a message");
		}
		return;
	}
	if(node.isObject())
	{
		if(!is_message)
			throw TranslationError("'" + path + "' is not a message field, so it can't have members");
		CheckNode(node, *field.Msg, fragments, path, depth + 1);
		return;
	}
	if(node.isArray())
		throw TranslationError("'" + path + "' isn't a repeated field, so it can't be a list");
}

//an object, whose members are fields of the message
void CheckNode(const Json::Value& node, const Message& msg, const Json::Value& fragments, const std::string& path, int depth)
{
	if(depth > MaxDepth)
		throw TranslationError("The layout is nested too deeply, or has a $Ref that refers to itself (" + path + ")");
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
		throw TranslationError("'" + path + "' has to be an object, to be a message " + msg.FullName);
	for(const auto& name : node.getMemberNames())
	{
		if(!name.empty() && name[0] == '$')
			continue;
		const auto* field = msg.FindByName(name);
		if(!field)
		{
			if(const auto* oneof = msg.FindOneof(name))
			{
				//a oneof is a message of its members
				if(!node[name].isObject())
					throw TranslationError("The oneof '" + name + "' has to be an object that names the member (" + path + ")");
				CheckOneof(node[name], msg, *oneof, fragments, path + "." + name, depth + 1);
				continue;
			}
			throw TranslationError("The message " + msg.FullName + " has no field '" + name + "' (" + path + ")");
		}
		if(field->IsMap)
			throw TranslationError("The field '" + name + "' is a map, which isn't supported (" + path + ")");
		if(field->Type == Kind::Group)
			throw TranslationError("The field '" + name + "' is a group, which isn't supported (" + path + ")");
		CheckFieldValue(node[name], *field, fragments, path + "." + name, depth + 1);
	}
}

//what's under a oneof's name: the member, in a fragment or switch, or direct
void CheckOneof(const Json::Value& node, const Message& msg, const Oneof& oneof, const Json::Value& fragments, const std::string& path, int depth)
{
	if(depth > MaxDepth)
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
		const auto* field = msg.FindByName(name);
		if(!field || field->Oneof < 0 || &msg.Oneofs[static_cast<size_t>(field->Oneof)] != &oneof)
			throw TranslationError("'" + name + "' isn't a member of the oneof " + oneof.Name + " (" + path + ")");
		CheckFieldValue(node[name], *field, fragments, path + "." + name, depth + 1);
	}
}

//The message that <ITEMS> is the repeated field of, in an envelope (null if there's none)
const Message* ItemsMessage(const Json::Value& node, const Message& msg, const Json::Value& fragments, int depth = 0)
{
	if(depth > MaxDepth || !node.isObject())
		return nullptr;
	if(node.isMember("$Ref") && fragments.isMember(node["$Ref"].asString()))
		return ItemsMessage(fragments[node["$Ref"].asString()], msg, fragments, depth + 1);
	for(const auto& name : node.getMemberNames())
	{
		const auto* field = msg.FindByName(name);
		if(!field || field->Type != Kind::Message)
			continue;
		if(node[name].isString() && node[name].asString() == "<ITEMS>" && field->Repeated)
			return field->Msg;
		if(!field->Repeated)
			if(auto* found = ItemsMessage(node[name], *field->Msg, fragments, depth + 1))
				return found;
	}
	return nullptr;
}

void CheckDefinition(const Json::Value& def, const Message& root)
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
				     CheckNode(set["Item"], *item_msg, fragments, where + "Item", 0);
			     };
	check_set(def, "");
	if(def.isMember("Variants"))
		for(const auto& name : def["Variants"].getMemberNames())
			if(def["Variants"][name].isObject())
				check_set(def["Variants"][name], "Variants." + name + ".");
}

/*********************************************************************/
/*  UTF-8                                                            */
/*********************************************************************/

bool ValidUtf8(const char* p, size_t n)
{
	auto u = reinterpret_cast<const unsigned char*>(p);
	for(size_t i = 0; i < n;)
	{
		const unsigned c = u[i];
		const size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
		if(len == 0 || i + len > n)
			return false;
		for(size_t k = 1; k < len; ++k)
			if((u[i + k] & 0xC0) != 0x80)
				return false;
		if((c == 0xE0 && u[i + 1] < 0xA0) || (c == 0xED && u[i + 1] >= 0xA0) || (c == 0xF0 && u[i + 1] < 0x90) || (c == 0xF4 && u[i + 1] >= 0x90))
			return false;
		i += len;
	}
	return true;
}

uint32_t WireTypeOf(Kind k)
{
	switch(k)
	{
		case Kind::Double:
		case Kind::Fixed64:
		case Kind::SFixed64: return PB_T64BIT;
		case Kind::Float:
		case Kind::Fixed32:
		case Kind::SFixed32: return PB_T32BIT;
		case Kind::String:
		case Kind::Bytes:
		case Kind::Message: return PB_TBYTES;
		case Kind::Group: return PB_TGSTART;
		default: return PB_TVARINT;
	}
}

bool Packable(Kind k) { return k != Kind::String && k != Kind::Bytes && k != Kind::Message && k != Kind::Group; }

/*********************************************************************/
/*  Data to the wire                                                 */
/*********************************************************************/

Value ConvertTo(const Value& in, FieldType type, const Field& field, const ConvContext& cc)
{
	Value out;
	auto result = ConvertValue(in, type, out, OnRangeError::Error, cc);
	if(!result.Ok())
		Fail("The field '" + field.Name + "': " + result.Message);
	return out;
}

class Writer
{
public:
	Writer() { pb_initbuffer(&b); }
	~Writer() { pb_resetbuffer(&b); }
	Writer(const Writer&) = delete;
	Writer& operator=(const Writer&) = delete;

	void Varint(uint64_t v) { Need(pb_addvarint64(&b, v)); }
	void Tag(const Field& f, uint32_t wire_type) { Need(pb_addvarint32(&b, pb_pair(f.Number, wire_type))); }
	void Fixed32(uint32_t v) { Need(pb_addfixed32(&b, v)); }
	void Fixed64(uint64_t v) { Need(pb_addfixed64(&b, v)); }
	void Str(const char* p, size_t n) { Need(pb_addbytes(&b, pb_lslice(p, n))); }
	//a length delimited part: the length goes in front of what f writes
	template<typename F>
	void Delimited(F&& f)
	{
		Need(pb_addvarint32(&b, 0));
		const auto start = pb_bufflen(&b);
		f();
		Need(pb_addlength(&b, start, 1));
	}
	odc::Bytes Result() const { return odc::Bytes(reinterpret_cast<const uint8_t*>(pb_buffer(&b)), reinterpret_cast<const uint8_t*>(pb_buffer(&b)) + pb_bufflen(&b)); }

private:
	static void Need(size_t written)
	{
		if(!written)
			throw std::bad_alloc();
	}
	pb_Buffer b;
};

//Writes a value of a field (what's after the tag). Returns false, without writing, for a default value that a field without presence doesn't write.
//	(When it's not a field of its own, as an element of a packed field, there's no default to leave out.)
bool WriteScalar(Writer& w, const Field& field, const Value& v, const ConvContext& cc, bool own_field, bool implicit)
{
	const bool tagged = own_field;
	const bool skip = own_field && implicit;
	auto tag = [&] { if(tagged) w.Tag(field, WireTypeOf(field.Type));};
	switch(field.Type)
	{
		case Kind::Bool:
		{
			const bool b = std::get<bool>(ConvertTo(v, FieldType::Bool, field, cc));
			if(skip && !b) return false;
			tag();
			w.Varint(b ? 1 : 0);
			return true;
		}
		case Kind::Int32:
		case Kind::Int64:
		case Kind::SInt32:
		case Kind::SInt64:
		case Kind::SFixed32:
		case Kind::SFixed64:
		{
			const auto n = std::get<int64_t>(ConvertTo(v, FieldType::Int, field, cc));
			const bool narrow = field.Type == Kind::Int32 || field.Type == Kind::SInt32 || field.Type == Kind::SFixed32;
			if(narrow && (n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max()))
				Fail("The field '" + field.Name + "': " + std::to_string(n) + " doesn't fit a 32 bit integer");
			if(skip && n == 0) return false;
			tag();
			if(field.Type == Kind::SInt32)
				w.Varint(pb_encode_sint32(static_cast<int32_t>(n)));
			else if(field.Type == Kind::SInt64)
				w.Varint(pb_encode_sint64(n));
			else if(field.Type == Kind::SFixed32)
				w.Fixed32(static_cast<uint32_t>(n));
			else if(field.Type == Kind::SFixed64)
				w.Fixed64(static_cast<uint64_t>(n));
			else
				w.Varint(static_cast<uint64_t>(n)); //(a negative int32 is 10 bytes)
			return true;
		}
		case Kind::UInt32:
		case Kind::UInt64:
		case Kind::Fixed32:
		case Kind::Fixed64:
		{
			const auto n = std::get<uint64_t>(ConvertTo(v, FieldType::UInt, field, cc));
			const bool narrow = field.Type == Kind::UInt32 || field.Type == Kind::Fixed32;
			if(narrow && n > std::numeric_limits<uint32_t>::max())
				Fail("The field '" + field.Name + "': " + std::to_string(n) + " doesn't fit a 32 bit unsigned integer");
			if(skip && n == 0) return false;
			tag();
			if(field.Type == Kind::Fixed32)
				w.Fixed32(static_cast<uint32_t>(n));
			else if(field.Type == Kind::Fixed64)
				w.Fixed64(n);
			else
				w.Varint(n);
			return true;
		}
		case Kind::Float:
		{
			const auto bits = pb_encode_float(static_cast<float>(std::get<double>(ConvertTo(v, FieldType::Double, field, cc))));
			if(skip && bits == 0) return false;
			tag();
			w.Fixed32(bits);
			return true;
		}
		case Kind::Double:
		{
			const auto bits = pb_encode_double(std::get<double>(ConvertTo(v, FieldType::Double, field, cc)));
			if(skip && bits == 0) return false;
			tag();
			w.Fixed64(bits);
			return true;
		}
		case Kind::String:
		{
			const auto s = std::get<std::string>(ConvertTo(v, FieldType::Text, field, cc));
			if(skip && s.empty()) return false;
			if(field.Utf8 && !ValidUtf8(s.data(), s.size()))
				Fail("The field '" + field.Name + "' is a string, and the value isn't valid UTF-8");
			tag();
			w.Str(s.data(), s.size());
			return true;
		}
		case Kind::Bytes:
		{
			const auto b = std::get<odc::Bytes>(ConvertTo(v, FieldType::Bytes, field, cc));
			if(skip && b.empty()) return false;
			tag();
			w.Str(reinterpret_cast<const char*>(b.data()), b.size());
			return true;
		}
		case Kind::Enum:
		{
			int64_t n;
			if(std::holds_alternative<std::string>(v))
			{
				const auto& name = std::get<std::string>(v);
				const auto found = field.Enumeration ? field.Enumeration->Numbers.find(name) : std::map<std::string,int32_t>::const_iterator();
				if(!field.Enumeration || found == field.Enumeration->Numbers.end())
					Fail("The field '" + field.Name + "': '" + name + "' isn't a " + (field.Enumeration ? field.Enumeration->FullName : std::string("known enum")));
				n = found->second;
			}
			else
			{
				n = std::get<int64_t>(ConvertTo(v, FieldType::Int, field, cc));
				if(n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max())
					Fail("The field '" + field.Name + "': " + std::to_string(n) + " isn't a " + (field.Enumeration ? field.Enumeration->FullName : std::string("known enum")));
			}
			if(skip && n == 0) return false;
			tag();
			w.Varint(static_cast<uint64_t>(n));
			return true;
		}
		case Kind::Message:
		case Kind::Group:
			break;
	}
	Fail("The field '" + field.Name + "' is a message, so it needs members");
}

struct Entry
{
	const Field* F;
	const Data* D;
};

void EncodeMessage(Writer& w, const Message& msg, const Data& data, const ConvContext& cc, int depth);

void EncodeTimestamp(Writer& w, const Field& field, const Data& data, const ConvContext& cc)
{
	if(data.Type != Data::Kind::Scalar)
		Fail("The field '" + field.Name + "' is a Timestamp, so it needs a time");
	const auto ms = std::get<TimeValue>(ConvertTo(data.Scalar, FieldType::Time, field, cc)).Ms;
	const auto seconds = static_cast<int64_t>(ms / 1000);
	const auto nanos = static_cast<int32_t>((ms % 1000) * 1000000);
	if(seconds)
	{
		w.Varint(pb_pair(1, PB_TVARINT));
		w.Varint(static_cast<uint64_t>(seconds));
	}
	if(nanos)
	{
		w.Varint(pb_pair(2, PB_TVARINT));
		w.Varint(static_cast<uint64_t>(static_cast<int64_t>(nanos)));
	}
}

void EncodeSubmessage(Writer& w, const Field& field, const Data& data, const ConvContext& cc, int depth)
{
	w.Tag(field, PB_TBYTES);
	if(field.Msg->Timestamp)
		return w.Delimited([&]{ EncodeTimestamp(w, field, data, cc); });
	if(data.Type != Data::Kind::Map)
		Fail("The field '" + field.Name + "' is a message, so it needs members");
	w.Delimited([&]{ EncodeMessage(w, *field.Msg, data, cc, depth + 1); });
}

//The fields that the members of data are: a oneof's name has the member that's set
void Collect(const Message& msg, const Data& data, const ConvContext& cc, std::vector<Entry>& out)
{
	for(const auto& [key, value] : data.Entries)
	{
		if(value.Type == Data::Kind::Null)
			continue;
		const auto name = ValueToText(key, cc);
		const auto* field = msg.FindByName(name);
		if(!field && msg.FindOneof(name))
		{
			if(value.Type != Data::Kind::Map)
				Fail("The oneof '" + name + "' needs the member that's set");
			Collect(msg, value, cc, out);
			continue;
		}
		if(!field)
			Fail("The message " + msg.FullName + " has no field '" + name + "'");
		//one that's there twice is the last
		auto same = std::find_if(out.begin(), out.end(), [&](const Entry& e){ return e.F == field; });
		if(same != out.end())
			same->D = &value;
		else
			out.push_back({field, &value});
	}
}

void EncodeField(Writer& w, const Field& field, const Data& value, const ConvContext& cc, int depth)
{
	const bool is_message = field.Type == Kind::Message;
	if(field.Repeated)
	{
		if(value.Type != Data::Kind::Array)
			Fail("The field '" + field.Name + "' is repeated, so it needs a list");
		std::vector<const Data*> elements;
		for(const auto& element : value.Elements)
			if(element.Type != Data::Kind::Null)
				elements.push_back(&element);
		if(elements.empty())
			return;
		if(is_message)
		{
			for(const auto* e : elements)
				EncodeSubmessage(w, field, *e, cc, depth);
			return;
		}
		for(const auto* e : elements)
			if(e->Type != Data::Kind::Scalar)
				Fail("An element of the field '" + field.Name + "' has to be a value");
		if(field.Packed && Packable(field.Type))
		{
			w.Tag(field, PB_TBYTES);
			w.Delimited([&]
				{
					for(const auto* e : elements)
						WriteScalar(w, field, e->Scalar, cc, false, false);
				});
			return;
		}
		for(const auto* e : elements)
			WriteScalar(w, field, e->Scalar, cc, true, false);
		return;
	}
	if(is_message)
		return EncodeSubmessage(w, field, value, cc, depth);
	if(value.Type != Data::Kind::Scalar)
		Fail("The field '" + field.Name + "' has to be a value");
	WriteScalar(w, field, value.Scalar, cc, true, !field.Presence);
}

void EncodeMessage(Writer& w, const Message& msg, const Data& data, const ConvContext& cc, int depth)
{
	if(depth > MaxDepth)
		Fail("The message is nested too deeply");
	std::vector<Entry> entries;
	Collect(msg, data, cc, entries);
	std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b){ return a.F->Number < b.F->Number; });
	std::vector<bool> oneof_set(msg.Oneofs.size());
	for(const auto& e : entries)
	{
		if(e.F->Oneof < 0)
			continue;
		if(oneof_set[static_cast<size_t>(e.F->Oneof)])
			Fail("More than one member of the oneof '" + msg.Oneofs[static_cast<size_t>(e.F->Oneof)].Name + "' is set (" + e.F->Name + ")");
		oneof_set[static_cast<size_t>(e.F->Oneof)] = true;
	}
	for(const auto& e : entries)
		EncodeField(w, *e.F, *e.D, cc, depth);
}

/*********************************************************************/
/*  The wire to Data                                                 */
/*********************************************************************/

//Why a message can't be read: Decode() gives it the name of the message
struct WireError
{
	std::string Why;
};

[[noreturn]] void Bad(const std::string& why) { throw WireError{why}; }

Data DecodeMessage(const Message& msg, pb_Slice s, int depth);

//A oneof's member is in the Data twice (by its name, and under the oneof's), so messages nested in oneofs double at each level.
//	The nodes that are copied are counted, so that a hostile message can't make that exponential.
const size_t MaxOneofCopies = 1000000;
thread_local size_t OneofCopies = 0;

size_t CountNodes(const Data& d)
{
	size_t n = 1;
	for(const auto& e : d.Elements)
		n += CountNodes(e);
	for(const auto& e : d.Entries)
		n += CountNodes(e.second);
	return n;
}

Data DecodeScalar(const Field& field, pb_Slice* s, bool proto3)
{
	uint32_t u32 = 0;
	uint64_t u64 = 0;
	auto bad = [&]() -> WireError { return WireError{"the field '" + field.Name + "' is cut short"}; };
	switch(field.Type)
	{
		case Kind::Double: if(!pb_readfixed64(s, &u64)) throw bad();return Data::FromValue(pb_decode_double(u64));
		case Kind::Float: if(!pb_readfixed32(s, &u32)) throw bad();return Data::FromValue(static_cast<double>(pb_decode_float(u32)));
		case Kind::Int32: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(u64))));
		case Kind::Int64: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(static_cast<int64_t>(u64));
		case Kind::UInt32: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(static_cast<uint64_t>(static_cast<uint32_t>(u64)));
		case Kind::UInt64: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(u64);
		case Kind::SInt32: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(static_cast<int64_t>(pb_decode_sint32(static_cast<uint32_t>(u64))));
		case Kind::SInt64: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(pb_decode_sint64(u64));
		case Kind::Fixed32: if(!pb_readfixed32(s, &u32)) throw bad();return Data::FromValue(static_cast<uint64_t>(u32));
		case Kind::Fixed64: if(!pb_readfixed64(s, &u64)) throw bad();return Data::FromValue(u64);
		case Kind::SFixed32: if(!pb_readfixed32(s, &u32)) throw bad();return Data::FromValue(static_cast<int64_t>(static_cast<int32_t>(u32)));
		case Kind::SFixed64: if(!pb_readfixed64(s, &u64)) throw bad();return Data::FromValue(static_cast<int64_t>(u64));
		case Kind::Bool: if(!pb_readvarint64(s, &u64)) throw bad();return Data::FromValue(u64 != 0);
		case Kind::Enum:
		{
			if(!pb_readvarint64(s, &u64)) throw bad();
			const auto n = static_cast<int32_t>(static_cast<uint32_t>(u64));
			if(field.Enumeration)
			{
				auto it = field.Enumeration->Names.find(n);
				if(it != field.Enumeration->Names.end())
					return Data::FromValue(it->second);
			}
			return Data::FromValue(static_cast<int64_t>(n));
		}
		case Kind::String:
		{
			pb_Slice sub;
			if(!pb_readbytes(s, &sub)) throw bad();
			if(proto3 && !ValidUtf8(sub.p, pb_len(sub)))
				Bad("the string '" + field.Name + "' isn't valid UTF-8");
			return Data::FromValue(std::string(sub.p, pb_len(sub)));
		}
		case Kind::Bytes:
		{
			pb_Slice sub;
			if(!pb_readbytes(s, &sub)) throw bad();
			auto p = reinterpret_cast<const uint8_t*>(sub.p);
			return Data::FromValue(Bytes(p, p + pb_len(sub)));
		}
		case Kind::Message:
		case Kind::Group:
			break;
	}
	Bad("the field '" + field.Name + "' is of a type that isn't supported");
}

TimeValue DecodeTimestamp(pb_Slice s)
{
	int64_t seconds = 0;
	int32_t nanos = 0;
	while(pb_len(s))
	{
		uint32_t tag;
		if(!pb_readvarint32(&s, &tag))
			Bad("a Timestamp is cut short");
		uint64_t v = 0;
		if(pb_gettag(tag) == 1 && pb_gettype(tag) == PB_TVARINT)
		{
			if(!pb_readvarint64(&s, &v)) Bad("a Timestamp is cut short");
			seconds = static_cast<int64_t>(v);
		}
		else if(pb_gettag(tag) == 2 && pb_gettype(tag) == PB_TVARINT)
		{
			if(!pb_readvarint64(&s, &v)) Bad("a Timestamp is cut short");
			nanos = static_cast<int32_t>(static_cast<uint32_t>(v));
		}
		else if(!pb_skipvalue(&s, tag))
			Bad("a Timestamp is cut short");
	}
	//(the times that an event can have: from 1970, and not so late that the milliseconds overflow)
	if(seconds < 0 || seconds > std::numeric_limits<int64_t>::max() / 1000 - 1)
		Bad("a Timestamp is out of range");
	return TimeValue{static_cast<uint64_t>(seconds * 1000 + nanos / 1000000)};
}

Data DecodeSubmessage(const Field& field, pb_Slice* s, int depth)
{
	pb_Slice sub;
	if(!pb_readbytes(s, &sub))
		Bad("the message '" + field.Name + "' is cut short");
	if(field.Msg->Timestamp)
		return Data::FromValue(DecodeTimestamp(sub));
	return DecodeMessage(*field.Msg, sub, depth + 1);
}

Data DecodeValue(const Message& msg, const Field& field, pb_Slice* s, int depth)
{
	return field.Type == Kind::Message ? DecodeSubmessage(field, s, depth) : DecodeScalar(field, s, msg.Proto3);
}

//what a field without presence is when the message hasn't got it
Data DefaultOf(const Field& field)
{
	switch(field.Type)
	{
		case Kind::Bool: return Data::FromValue(false);
		case Kind::Double:
		case Kind::Float: return Data::FromValue(0.0);
		case Kind::UInt32:
		case Kind::UInt64:
		case Kind::Fixed32:
		case Kind::Fixed64: return Data::FromValue(uint64_t(0));
		case Kind::String: return Data::FromValue(std::string());
		case Kind::Bytes: return Data::FromValue(Bytes());
		case Kind::Enum:
			if(field.Enumeration)
			{
				auto it = field.Enumeration->Names.find(0);
				if(it != field.Enumeration->Names.end())
					return Data::FromValue(it->second);
			}
			return Data::FromValue(int64_t(0));
		default: return Data::FromValue(int64_t(0));
	}
}

Data DecodeMessage(const Message& msg, pb_Slice s, int depth)
{
	if(depth > MaxDepth)
		Bad("it is nested too deeply");

	struct Slot
	{
		bool Seen = false;
		Data One;
		std::vector<Data> List;
	};
	std::vector<Slot> slots(msg.Fields.size());
	std::vector<int> oneof_member(msg.Oneofs.size(), -1);

	while(pb_len(s))
	{
		uint32_t tag;
		if(!pb_readvarint32(&s, &tag))
			Bad("a field's tag is cut short");
		if(!pb_gettag(tag))
			Bad("there's a field with the number 0");
		const auto* field = msg.FindByNumber(static_cast<int32_t>(pb_gettag(tag)));
		const auto wire_type = pb_gettype(tag);
		if(!field || field->IsMap)
		{
			if(!pb_skipvalue(&s, tag))
				Bad("a field that isn't known is cut short");
			continue;
		}
		if(field->Type == Kind::Group)
			Bad("the field '" + field->Name + "' is a group, which isn't supported");
		auto& slot = slots[msg.IndexOf(*field)];
		const bool matches = wire_type == WireTypeOf(field->Type);

		if(field->Repeated)
		{
			if(wire_type == PB_TBYTES && Packable(field->Type))
			{
				pb_Slice packed;
				if(!pb_readbytes(&s, &packed))
					Bad("the field '" + field->Name + "' is cut short");
				while(pb_len(packed))
					slot.List.push_back(DecodeValue(msg, *field, &packed, depth));
			}
			else if(matches)
				slot.List.push_back(DecodeValue(msg, *field, &s, depth));
			else
				Bad("the field '" + field->Name + "' has the wrong wire type");
			continue;
		}

		if(!matches)
			Bad("the field '" + field->Name + "' has the wrong wire type");
		slot.One = DecodeValue(msg, *field, &s, depth);
		slot.Seen = true;
		if(field->Oneof >= 0)
		{
			//the last member of a oneof is the one that's set
			auto& current = oneof_member[static_cast<size_t>(field->Oneof)];
			const auto me = static_cast<int>(msg.IndexOf(*field));
			if(current >= 0 && current != me)
				slots[static_cast<size_t>(current)].Seen = false;
			current = me;
		}
	}

	auto map = Data::NewMap();
	for(size_t i = 0; i < msg.Fields.size(); ++i)
	{
		const auto& field = msg.Fields[i];
		auto& slot = slots[i];
		if(field.IsMap || field.Type == Kind::Group)
			continue;
		if(field.Repeated)
		{
			if(slot.List.empty())
				continue;
			auto list = Data::NewArray();
			list.Elements = std::move(slot.List);
			map.Entries.emplace_back(Value(field.Name), std::move(list));
		}
		else if(slot.Seen)
			map.Entries.emplace_back(Value(field.Name), std::move(slot.One));
		else if(!field.Presence)
			map.Entries.emplace_back(Value(field.Name), DefaultOf(field));
	}
	//a oneof's member is also there under the name of the oneof
	for(size_t i = 0; i < msg.Oneofs.size(); ++i)
	{
		if(msg.Oneofs[i].Synthetic || oneof_member[i] < 0 || !slots[static_cast<size_t>(oneof_member[i])].Seen)
			continue;
		const auto& member = msg.Fields[static_cast<size_t>(oneof_member[i])];
		auto holder = Data::NewMap();
		if(const auto* found = map.Find(Value(member.Name)))
		{
			OneofCopies += CountNodes(*found);
			if(OneofCopies > MaxOneofCopies)
				Bad("its oneofs are nested too deeply");
			holder.Entries.emplace_back(Value(member.Name), *found);
		}
		map.Entries.emplace_back(Value(msg.Oneofs[i].Name), std::move(holder));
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
				if(!def["MessageIndexes"].isArray() || def["MessageIndexes"].empty())
					Fail("MessageIndexes has to be a list of numbers (leave it out for the first message, [0])");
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
		Pool(Schema::Get(def.isMember("DescriptorSet") && def["DescriptorSet"].isString() ? def["DescriptorSet"].asString() : throw TranslationError("A Protobuf codec needs a DescriptorSet"))),
		Root(Pool->FindMessage(RootName(def))),
		Frame(def.isMember("Framing") ? def["Framing"] : Json::Value())
	{
		if(!def.isMember("Item") && !def.isMember("Envelope") && !def.isMember("Variants"))
			throw TranslationError("A Protobuf codec needs an Item (or an Envelope), written with the names of the fields of " + Root.FullName);
		CheckDefinition(def, Root);
	}

	Bytes Encode(const Data& data, const ConvContext& cc) const override
	{
		if(data.Type != Data::Kind::Map)
			throw TranslationError("A Protobuf message has to be made of members");
		Writer w;
		EncodeMessage(w, Root, data, cc, 0);
		return Frame.Wrap(w.Result());
	}

	Data Decode(const uint8_t* data, size_t size) const override
	{
		const auto [body, body_size] = Frame.Unwrap(data, size);
		try
		{
			OneofCopies = 0;
			return DecodeMessage(Root, pb_lslice(reinterpret_cast<const char*>(body), body_size), 0);
		}
		catch(const WireError& e)
		{
			throw TranslationError("The message isn't a valid " + Root.FullName + ": " + e.Why);
		}
	}

private:
	const std::shared_ptr<const Schema> Pool;
	const Message& Root;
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

std::shared_ptr<const IWireFormat> CreateProtobufFormat(const Json::Value& definition, const CodecEnv& env)
{
	return std::make_shared<ProtobufFormat>(definition, env);
}

}
