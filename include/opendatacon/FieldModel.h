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
 * FieldModel.h
 *
 *  The values that translation codecs move between events and messages: typed values, the placeholders
 *  that name them (<INDEX>, <PAYLOAD:part>, <POINT:name>, ...), named conversions between types, and the
 *  parts of composite payloads and quality flags.
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_FIELDMODEL_H
#define ODC_FIELDMODEL_H

#include <opendatacon/IOTypes.h>
#include <opendatacon/util.h>
#include <json/json.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace odc
{

//An event or config error that stops one message or the config loading
class TranslationError: public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

//What to do when a value doesn't fit its target
enum class OnRangeError { Error, Clamp, Default };

//An event attribute that is stored as a number but is an enumeration
struct EnumValue
{
	enum class Kind: uint8_t { EventType, ControlCode, CommandStatus, ConnectState, QualityFlags };
	Kind Type;
	uint64_t Num;
	friend bool operator==(const EnumValue&, const EnumValue&) = default;
};
//Milliseconds since the Unix epoch
struct TimeValue
{
	msSinceEpoch_t Ms;
	friend bool operator==(const TimeValue&, const TimeValue&) = default;
};

using Bytes = std::vector<uint8_t>;
//An absent value is std::monostate
using Value = std::variant<std::monostate,bool,int64_t,uint64_t,double,std::string,Bytes,EnumValue,TimeValue,float>;

inline bool IsAbsent(const Value& v) { return std::holds_alternative<std::monostate>(v); }

//Per-point name/value pairs from the point translation map: <POINT:name>
using ExtraPointFields = std::unordered_map<std::string, std::string>;
//ExtraPointFields converted at codec build time to the types the codec wants
using TypedPointFields = std::unordered_map<std::string, Value>;
//Values a codec is created with: <PARAM:name>
using CodecParams = std::unordered_map<std::string, Value>;
//Values the port gives with each message: <DYN:name>
using DynamicFields = std::vector<std::pair<std::string, Value>>;

/*********************************************************************/
/*  Placeholders                                                     */
/*********************************************************************/

enum class FieldKind
{
	EventType, Index, Payload, PayloadPart, Timestamp, Quality, QualityFlag, SourcePort, SenderName,
	PointField, Param, Dyn, Now, Uuid, Items, ItemCount
};

//Which source lookup makes a SenderName/SourcePort placeholder static
enum class SourceLookupMethod
{
	SenderName,
	SourcePort,
	None
};

struct FieldRef
{
	FieldKind Kind = FieldKind::Index;
	std::string Name; //the part, flag, point field, parameter or dynamic field name
	//As written, eg. "<PAYLOAD:Code>"
	std::string Text() const;
	//Whether it's the same for every message for a point
	bool IsStatic(SourceLookupMethod lookup) const;
	//Whether it belongs in an item rather than an envelope
	bool IsItemField() const;
	friend bool operator==(const FieldRef&, const FieldRef&) = default;
};

//Parses "<NAME>" or "<NAME:arg>". Returns nothing if it isn't a built-in placeholder.
std::optional<FieldRef> ParsePlaceholder(const std::string& text);
//Whether a name is a built-in placeholder name (so can't be an alias)
bool IsBuiltInPlaceholderName(const std::string& name);

/*********************************************************************/
/*  Values and conversions                                           */
/*********************************************************************/

//Options for converting values to text
struct ConvContext
{
	DataToStringMethod OctetStrings = DataToStringMethod::Base64;
	DateTimeOptions DateTime;
};

struct ConvResult
{
	enum class Status { Ok, RangeError, Failed } Code = Status::Ok;
	std::string Message;
	bool Ok() const { return Code == Status::Ok; }
	static ConvResult Fail(std::string msg) { return {Status::Failed, std::move(msg)}; }
	static ConvResult Range(std::string msg) { return {Status::RangeError, std::move(msg)}; }
};

//Conversion target types
enum class FieldType { Any, Bool, Int, UInt, Double, Float, Text, Bytes, Time, EventType, ControlCode, CommandStatus, ConnectState, QualityFlags };

//Default conversion of a value to a type
ConvResult ConvertValue(const Value& in, FieldType to, Value& out, OnRangeError policy, const ConvContext& cc);

//Overlays the JSON members (Zone, Format, Ambiguous) onto base. Only the chrono style is used.
//Throws TranslationError if invalid, including a legacy style pattern (%S.%e).
DateTimeOptions TranslationDateTimeOptions(const Json::Value& json, const DateTimeOptions& base);

//A value as text, as templates write it
std::string ValueToText(const Value& v, const ConvContext& cc);
//A value as JSON text, for messages
std::string ValueDescription(const Value& v);

//A conversion compiled and checked at config load. Immutable; callable from any thread.
class ICompiledConversion
{
public:
	virtual ~ICompiledConversion() = default;
	//event to message
	virtual ConvResult Write(const Value& in, Value& out) const = 0;
	//message to event
	virtual ConvResult Read(const Value& in, Value& out) const = 0;
};

//Input to IConversionType::Compile()
struct ConversionSpec
{
	//the field's other members: "Factor", "Map", "Zone", ...
	Json::Value Options;
	OnRangeError Policy = OnRangeError::Error;
	ConvContext Context; //codec defaults, then port defaults
};

class IConversionType
{
public:
	virtual ~IConversionType() = default;
	virtual std::string Name() const = 0;
	//Returns nullptr, with the reason in error, if the options are invalid
	virtual std::shared_ptr<const ICompiledConversion> Compile(const ConversionSpec& spec, std::string& error) const = 0;
};

//Global registry. Built-in conversions are registered on first use.
class ConversionRegistry
{
public:
	//Throws std::invalid_argument if the name is taken
	static void Register(std::shared_ptr<const IConversionType> type);
	//Returns nullptr if not found
	static std::shared_ptr<const IConversionType> Find(const std::string& name);
	//A conversion from a compile function
	static std::shared_ptr<const IConversionType> FromFunctions(const std::string& name,
		std::function<std::shared_ptr<const ICompiledConversion>(const ConversionSpec&, std::string&)> compile);
};

/*********************************************************************/
/*  Payloads and quality have parts                                  */
/*********************************************************************/

//Part names of a composite payload type (empty if not composite)
const std::vector<std::string>& PayloadPartNames(EventType type);
inline bool IsCompositePayload(EventType type) { return !PayloadPartNames(type).empty(); }
//The quality flags that can be named
const std::vector<std::pair<std::string,QualityFlags>>& QualityFlagNames();
//Throws TranslationError for a <QUALITY:x> or <PAYLOAD:x> that can never be valid, so it's found at codec build
void CheckFieldRef(const FieldRef& ref);

//A scalar payload as a value (monostate if composite or none)
Value PayloadValue(const EventInfo& event);
//A part of a composite payload (monostate if absent)
Value PayloadPartValue(const EventInfo& event, const std::string& part);
//The parts of a composite payload, in order
std::vector<std::pair<std::string,Value>> PayloadPartValues(const EventInfo& event);

//Throws TranslationError if the value can't be set as the payload
void SetPayloadFromValue(EventInfo& event, const Value& v, const ConvContext& cc);
//Parts not given keep the payload's default value
void SetPayloadFromParts(EventInfo& event, const std::map<std::string,Value>& parts, const ConvContext& cc);

//An event type from a number or name
std::optional<EventType> EventTypeFromValue(const Value& v);

} //namespace odc

#endif // ODC_FIELDMODEL_H
