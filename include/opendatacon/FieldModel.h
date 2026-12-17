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
 *  that name them (<INDEX>, <PAYLOAD:part>, <POINT:name>, ...), conversions between types (named, and global
 *  like codec types), and the parts of composite payloads and of quality flags.
 *  See Code/Libs/ODC/TranslationConfig.md.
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

//An event or config error that stops one message (or the config loading)
class TranslationError: public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

//What to do when a value doesn't fit its target
enum class OnRangeError { Error, Clamp, Default };

//Event attributes that are numbers in the event, but mean something else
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

//Extra, per-point, name/value pairs from the point translation map. Available to codecs as <POINT:name>
using ExtraPointFields = std::unordered_map<std::string, std::string>;
//The same, converted for a codec when it's built (a codec can say how it wants a field: see Fields)
using TypedPointFields = std::unordered_map<std::string, Value>;
//Values that a codec is created with: <PARAM:name>
using CodecParams = std::unordered_map<std::string, Value>;
//Values that the port gives with each message: <DYN:name>. Small, so a flat vector.
using DynamicFields = std::vector<std::pair<std::string, Value>>;

/*********************************************************************/
/*  Placeholders                                                     */
/*********************************************************************/

enum class FieldKind
{
	EventType, Index, Payload, PayloadPart, Timestamp, Quality, QualityFlag, SourcePort, SenderName,
	PointField, Param, Dyn, Now, Uuid, Items, ItemCount
};

//Which source lookup a SenderName/SourcePort placeholder can be static for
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
	//The placeholder as it is written, eg. "<PAYLOAD:Code>"
	std::string Text() const;
	//Whether it's the same for every message for a point (see the keys section of the guide)
	bool IsStatic(SourceLookupMethod lookup) const;
	//Whether it belongs in an item (as opposed to an envelope)
	bool IsItemField() const;
	friend bool operator==(const FieldRef&, const FieldRef&) = default;
};

//Parses one whole placeholder: "<NAME>" or "<NAME:arg>". Returns nothing if it isn't a built-in placeholder.
std::optional<FieldRef> ParsePlaceholder(const std::string& text);
//Whether a name is a built-in placeholder name (so can't be an alias)
bool IsBuiltInPlaceholderName(const std::string& name);

/*********************************************************************/
/*  Values and conversions                                           */
/*********************************************************************/

//Options for text conversion of values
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

//The types that a value can be converted to
enum class FieldType { Any, Bool, Int, UInt, Double, Float, Text, Bytes, Time, EventType, ControlCode, CommandStatus, ConnectState, QualityFlags };

//The default conversion of a value to a type (see "Default conversions" in the guide)
ConvResult ConvertValue(const Value& in, FieldType to, Value& out, OnRangeError policy, const ConvContext& cc);

//Overlays the members given in a JSON object (Zone, Format, Ambiguous) onto base. Only the chrono style is used in translation.
//	Throws TranslationError if the options are invalid, including a legacy style pattern (%S.%e) that chrono patterns don't need.
DateTimeOptions TranslationDateTimeOptions(const Json::Value& json, const DateTimeOptions& base);

//A value as text, as a template writes it
std::string ValueToText(const Value& v, const ConvContext& cc);
//A value as a JSON value, for debugging and messages
std::string ValueDescription(const Value& v);

//A conversion that was compiled (and checked) when the config loaded. Immutable, and called from any thread.
class ICompiledConversion
{
public:
	virtual ~ICompiledConversion() = default;
	//event to message
	virtual ConvResult Write(const Value& in, Value& out) const = 0;
	//message to event
	virtual ConvResult Read(const Value& in, Value& out) const = 0;
};

//Everything that Compile() can look at
struct ConversionSpec
{
	//the other members of the field: "Factor", "Map", "Zone", ...
	Json::Value Options;
	OnRangeError Policy = OnRangeError::Error;
	ConvContext Context; //the codec's, then the port's, defaults
};

class IConversionType
{
public:
	virtual ~IConversionType() = default;
	virtual std::string Name() const = 0;
	//Checks the options. Returns nullptr, with the reason, if it can't be made.
	virtual std::shared_ptr<const ICompiledConversion> Compile(const ConversionSpec& spec, std::string& error) const = 0;
};

//Global, like the codec types. The built-in conversions are registered when it's first used.
class ConversionRegistry
{
public:
	//A name that's taken is an error (std::invalid_argument)
	static void Register(std::shared_ptr<const IConversionType> type);
	//Returns nullptr if there's no conversion of that name
	static std::shared_ptr<const IConversionType> Find(const std::string& name);
	//Convenience: a conversion made from two functions
	static std::shared_ptr<const IConversionType> FromFunctions(const std::string& name,
		std::function<std::shared_ptr<const ICompiledConversion>(const ConversionSpec&, std::string&)> compile);
};

/*********************************************************************/
/*  Payloads and quality have parts                                  */
/*********************************************************************/

//The names of the parts of a composite payload type (empty if the payload type has none)
const std::vector<std::string>& PayloadPartNames(EventType type);
inline bool IsCompositePayload(EventType type) { return !PayloadPartNames(type).empty(); }
//The quality flags that can be named
const std::vector<std::pair<std::string,QualityFlags>>& QualityFlagNames();
//Throws TranslationError for a <QUALITY:x> or <PAYLOAD:x> that can never be right, so that it's found when the codec is made
void CheckFieldRef(const FieldRef& ref);

//A scalar payload as a value (monostate for a composite payload, or none)
Value PayloadValue(const EventInfo& event);
//A part of a composite payload (monostate if the type hasn't got it)
Value PayloadPartValue(const EventInfo& event, const std::string& part);
//The parts of a composite payload, in order
std::vector<std::pair<std::string,Value>> PayloadPartValues(const EventInfo& event);

//Sets a scalar payload from a value (a number, text, bytes, ...). Throws TranslationError if it can't be.
void SetPayloadFromValue(EventInfo& event, const Value& v, const ConvContext& cc);
//Sets a composite payload from its parts. Parts that aren't given have the payload's default value.
void SetPayloadFromParts(EventInfo& event, const std::map<std::string,Value>& parts, const ConvContext& cc);

//The type of a value that's an event type, from a number or a name
std::optional<EventType> EventTypeFromValue(const Value& v);

} //namespace odc

#endif // ODC_FIELDMODEL_H
