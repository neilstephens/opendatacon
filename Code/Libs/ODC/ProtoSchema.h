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
 * ProtoSchema.h
 *
 *  Author: Neil Stephens
 */

/*
 *  What the Protobuf codec needs from a descriptor set (protoc --include_imports --descriptor_set_out): messages, fields, oneofs and enums.
 *  Immutable once read, so shared across threads by codecs using the same set.
 */
#ifndef ODC_PROTOSCHEMA_H
#define ODC_PROTOSCHEMA_H

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace odc
{
namespace protobuf
{

enum class Kind { Double, Float, Int32, Int64, UInt32, UInt64, SInt32, SInt64, Fixed32, Fixed64, SFixed32, SFixed64, Bool, String, Bytes, Enum, Message, Group };

struct Message;

struct Enum
{
	std::string FullName;
	std::map<int32_t,std::string> Names;
	std::map<std::string,int32_t> Numbers;
};

struct Field
{
	std::string Name;
	int32_t Number = 0;
	Kind Type = Kind::Int32;
	bool Repeated = false;
	//packed when proto3 default or the field says so
	bool Packed = false;
	//presence is distinct from default for: a message, a oneof member (including proto3 'optional'), any singular proto2 field
	bool Presence = false;
	bool IsMap = false;
	//proto3 string that must be valid UTF-8
	bool Utf8 = false;
	//index into the message's Oneofs, or -1
	int Oneof = -1;
	const Message* Msg = nullptr;
	const Enum* Enumeration = nullptr;
};

struct Oneof
{
	std::string Name;
	//proto3 'optional' is a synthetic one-member oneof (protoc names it _<field>); layouts don't treat it as a oneof
	bool Synthetic = false;
	std::vector<size_t> Members; //indexes into the message's Fields
};

struct Message
{
	std::string FullName;
	bool Proto3 = false;
	bool Timestamp = false;
	std::vector<Field> Fields; //by number
	std::vector<Oneof> Oneofs;

	const Field* FindByName(const std::string& name) const;
	const Field* FindByNumber(int32_t number) const;
	const Oneof* FindOneof(const std::string& name) const; //not a synthetic one
	size_t IndexOf(const Field& f) const { return static_cast<size_t>(&f - Fields.data()); }

	std::unordered_map<std::string,size_t> ByName;
};

class Schema
{
public:
	//A descriptor set file, or "builtin:sparkplug_b"; shared while in use. Throws TranslationError.
	static std::shared_ptr<const Schema> Get(const std::string& descriptor_set);

	//Throws TranslationError if absent
	const Message& FindMessage(const std::string& full_name) const;

	explicit Schema(const std::string& descriptor_set);

private:
	std::map<std::string,std::unique_ptr<Message>> Messages;
	std::vector<std::unique_ptr<Enum>> Enums;
};

}
}

#endif // ODC_PROTOSCHEMA_H
