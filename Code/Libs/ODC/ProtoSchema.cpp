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
 * ProtoSchema.cpp
 *
 *  Author: Neil Stephens
 */

#include "ProtoSchema.h"
#include "SparkplugBDescriptor.h"
#include <opendatacon/Layout.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <mutex>

#include "pb.h"

namespace odc
{
namespace protobuf
{

namespace
{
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

//(a pb_Name is its text, after a header)
const char* Text(const pb_Name* n) { return reinterpret_cast<const char*>(n); }

//the names in pb.h have a leading '.'
std::string FullName(const pb_Type* t)
{
	std::string name = Text(t->name);
	return !name.empty() && name[0] == '.' ? name.substr(1) : name;
}

Kind KindOf(unsigned type_id)
{
	switch(type_id)
	{
		case PB_Tdouble: return Kind::Double;
		case PB_Tfloat: return Kind::Float;
		case PB_Tint32: return Kind::Int32;
		case PB_Tint64: return Kind::Int64;
		case PB_Tuint32: return Kind::UInt32;
		case PB_Tuint64: return Kind::UInt64;
		case PB_Tsint32: return Kind::SInt32;
		case PB_Tsint64: return Kind::SInt64;
		case PB_Tfixed32: return Kind::Fixed32;
		case PB_Tfixed64: return Kind::Fixed64;
		case PB_Tsfixed32: return Kind::SFixed32;
		case PB_Tsfixed64: return Kind::SFixed64;
		case PB_Tbool: return Kind::Bool;
		case PB_Tstring: return Kind::String;
		case PB_Tbytes: return Kind::Bytes;
		case PB_Tenum: return Kind::Enum;
		case PB_Tmessage: return Kind::Message;
		default: return Kind::Group;
	}
}
}

const Field* Message::FindByName(const std::string& name) const
{
	auto it = ByName.find(name);
	return it == ByName.end() ? nullptr : &Fields[it->second];
}

const Field* Message::FindByNumber(int32_t number) const
{
	auto it = std::lower_bound(Fields.begin(), Fields.end(), number, [](const Field& f, int32_t n){ return f.Number < n; });
	return it != Fields.end() && it->Number == number ? &*it : nullptr;
}

const Oneof* Message::FindOneof(const std::string& name) const
{
	for(const auto& o : Oneofs)
		if(!o.Synthetic && o.Name == name)
			return &o;
	return nullptr;
}

Schema::Schema(const std::string& descriptor_set)
{
	const auto bytes = DescriptorBytes(descriptor_set);

	//pb.h's state is only for reading the descriptors: what's kept is ours (and so is immutable, and free of pb.h)
	pb_State S;
	pb_init(&S);
	struct Guard { pb_State* S; ~Guard() { pb_free(S); } } guard{&S};
	auto slice = pb_lslice(bytes.data(), bytes.size());
	//(a set that stops part way through a tag loads what came before it: so all of it has to have been read)
	if(pb_load(&S, &slice) != PB_OK || slice.p != slice.end)
		throw TranslationError("'" + descriptor_set + "' isn't a descriptor set (make one with protoc --include_imports --descriptor_set_out)");

	std::map<const pb_Type*,Message*> messages;
	std::map<const pb_Type*,const Enum*> enums;
	const pb_Type* t = nullptr;
	while(pb_nexttype(&S, &t))
	{
		if(t->is_dead)
			continue;
		if(t->is_enum)
		{
			auto e = std::make_unique<Enum>();
			e->FullName = FullName(t);
			const pb_Field* f = nullptr;
			while(pb_nextfield(t, &f))
			{
				e->Names.emplace(f->number, Text(f->name));
				e->Numbers.emplace(Text(f->name), f->number);
			}
			//(pb_nextfield has one name for each number: the names table has the aliases too. Its entries are pb.h's pb_FieldEntry, which isn't in the header.)
			struct NameEntry
			{
				pb_Entry entry;
				const pb_Field* value;
			};
			const pb_Entry* entry = nullptr;
			while(pb_nextentry(&t->field_names, &entry))
				if(auto alias = reinterpret_cast<const NameEntry*>(entry)->value)
					e->Numbers.emplace(Text(alias->name), alias->number);
			enums[t] = e.get();
			Enums.push_back(std::move(e));
		}
		else
		{
			auto m = std::make_unique<Message>();
			m->FullName = FullName(t);
			m->Proto3 = t->is_proto3;
			m->Timestamp = m->FullName == "google.protobuf.Timestamp";
			messages[t] = m.get();
			Messages[m->FullName] = std::move(m);
		}
	}

	for(const auto& [type, msg] : messages)
	{
		const pb_Field* f = nullptr;
		while(pb_nextfield(type, &f))
		{
			Field field;
			field.Name = Text(f->name);
			field.Number = f->number;
			field.Type = KindOf(f->type_id);
			field.Repeated = f->repeated;
			field.Packed = f->repeated && f->packed;
			field.IsMap = f->type && f->type->is_map;
			field.Utf8 = field.Type == Kind::String && msg->Proto3;
			if(field.Type == Kind::Message || field.Type == Kind::Group)
			{
				auto it = messages.find(f->type);
				field.Msg = it == messages.end() ? nullptr : it->second;
			}
			else if(field.Type == Kind::Enum)
			{
				auto it = enums.find(f->type);
				field.Enumeration = it == enums.end() ? nullptr : it->second;
			}
			//pb.h's oneof index is from 1
			field.Oneof = static_cast<int>(f->oneof_idx) - 1;
			msg->Fields.push_back(std::move(field));
		}
		std::sort(msg->Fields.begin(), msg->Fields.end(), [](const Field& a, const Field& b){ return a.Number < b.Number; });

		for(size_t i = 0; i < msg->Fields.size(); ++i)
		{
			auto& field = msg->Fields[i];
			msg->ByName[field.Name] = i;
			if(field.Oneof < 0)
				continue;
			if(static_cast<size_t>(field.Oneof) >= msg->Oneofs.size())
				msg->Oneofs.resize(static_cast<size_t>(field.Oneof) + 1);
			auto& oneof = msg->Oneofs[static_cast<size_t>(field.Oneof)];
			if(oneof.Name.empty())
				if(auto name = pb_oneofname(type, field.Oneof + 1))
					oneof.Name = Text(name);
			oneof.Members.push_back(i);
		}
		for(auto& oneof : msg->Oneofs)
			oneof.Synthetic = msg->Proto3 && oneof.Members.size() == 1 && oneof.Name == "_" + msg->Fields[oneof.Members[0]].Name;
		for(auto& field : msg->Fields)
			field.Presence = !field.Repeated && (field.Type == Kind::Message || field.Oneof >= 0 || !msg->Proto3);
	}
}

const Message& Schema::FindMessage(const std::string& full_name) const
{
	auto it = Messages.find(!full_name.empty() && full_name[0] == '.' ? full_name.substr(1) : full_name);
	if(it == Messages.end())
		throw TranslationError("There's no message called '" + full_name + "' in the descriptor set");
	return *it->second;
}

std::shared_ptr<const Schema> Schema::Get(const std::string& descriptor_set)
{
	static std::mutex mutex;
	static std::map<std::string,std::weak_ptr<const Schema>> cache;
	std::scoped_lock lck(mutex);
	//(the entries of schemas that nothing uses any more are dropped)
	for(auto it = cache.begin(); it != cache.end();)
		it = it->second.expired() ? cache.erase(it) : std::next(it);
	if(auto found = cache[descriptor_set].lock())
		return found;
	auto schema = std::make_shared<const Schema>(descriptor_set);
	cache[descriptor_set] = schema;
	return schema;
}

}
}
