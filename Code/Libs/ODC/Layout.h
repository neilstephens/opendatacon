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
 * Layout.h
 *
 *  A layout is the shape of a message. It's compiled from the codec's JSON when the codec is made, then walked
 *  for each event (to write a message) or each message (to read events). The structured codecs (JSON, CBOR,
 *  Protobuf) share it: they only differ in how the data tree that a layout makes is encoded and decoded.
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_LAYOUT_H
#define ODC_LAYOUT_H

#include <opendatacon/Translation.h>
#include <regex>

namespace odc
{

//A message as a tree of values: what a layout makes, and what a decoded message is matched against
struct Data
{
	enum class Kind { Null, Scalar, Array, Map } Type = Kind::Null;
	Value Scalar;
	std::vector<Data> Elements;
	//the key is a scalar
	std::vector<std::pair<Value,Data>> Entries;

	static Data Null() { return {}; }
	static Data FromValue(Value v)
	{
		Data d;
		if(IsAbsent(v)) return d;
		d.Type = Kind::Scalar;
		d.Scalar = std::move(v);
		return d;
	}
	static Data NewArray() { Data d; d.Type = Kind::Array; return d; }
	static Data NewMap() { Data d; d.Type = Kind::Map; return d; }
	const Data* Find(const Value& key) const;
};

/*********************************************************************/
/*  Fields: a placeholder, and how it's converted                    */
/*********************************************************************/

struct IfAbsent
{
	enum class Action { Omit, Null, Error, Default } What = Action::Omit;
	Value Constant;
	//or a field: only <POINT:>, <PARAM:> and the like make sense
	std::optional<FieldRef> From;
	bool Given = false;
};

struct FieldSpec
{
	FieldRef Ref;
	//what's written in the layout, to find it in the codec's Fields, and in messages
	std::string Key;
	std::shared_ptr<const ICompiledConversion> Conversion;
	//what Conversion was made from, to make it again if a layout changes the policy
	std::string ConversionName;
	Json::Value ConversionOptions;
	OnRangeError Policy = OnRangeError::Error;
	IfAbsent Absent;
};

//Everything that every codec type has in its definition
//A codec's parameters: the definition's defaults, then the reference's (`reference_params`, if it's an object), then the port's.
//	A name that the port gives too is an error, as is a RequiredParams name that isn't given. The one place that merges them: a codec is made with the result (CodecEnv::Params).
CodecParams ResolveCodecParams(const Json::Value& definition, const Json::Value& reference_params, const CodecParams& port_params, const std::string& origin);

struct CodecCommon
{
	CodecParams Params;
	ConvContext Conversion;
	OnRangeError Policy = OnRangeError::Error;
	//by Alias, or by the placeholder
	std::map<std::string,FieldSpec> Fields;
	//lists of <POINT:> fields. Empty if not given.
	std::vector<std::vector<std::string>> PointIdentities;

	//Reads the common members, and checks the required parameters. Throws TranslationError.
	static CodecCommon Parse(const Json::Value& definition, const CodecEnv& env);
	//The spec of a placeholder: its entry in Fields, or the plain default
	FieldSpec Spec(const FieldRef& ref) const;
	//Compiles a field from a placeholder string or a {"$Field" : ...} object, using Fields for what it doesn't say
	FieldSpec CompileField(const Json::Value& json) const;
};

/*********************************************************************/
/*  Layout                                                           */
/*********************************************************************/

struct LayoutNode;
using NodePtr = std::shared_ptr<const LayoutNode>;
struct PlaceholderPattern;

struct LayoutNode
{
	enum class Kind { Literal, Field, Text, Object, Array, Switch, Items } Type = Kind::Literal;
	Value Literal;
	FieldSpec Field;
	//Text: literal pieces and fields, in order. A piece that's a field has Pieces[i].first empty.
	struct Piece
	{
		std::string Literal;
		std::optional<FieldSpec> Field;
	};
	std::vector<Piece> Pieces;
	//Object: the key is a Literal or a Field node
	std::vector<std::pair<NodePtr,NodePtr>> Members;
	std::vector<NodePtr> Elements;
	FieldSpec SwitchOn;
	std::map<std::string,NodePtr> Cases;
	NodePtr Default;
	//Text, when reading: finds the fields in the text
	std::shared_ptr<const PlaceholderPattern> Pattern;
};

//The layouts of a codec: the base, and each variant's (a variant that doesn't have one uses the base's)
struct CodecLayouts
{
	struct Set
	{
		NodePtr Item;
		NodePtr Envelope;
		//whether the envelope has <ITEMS> (one that doesn't is a message of its own)
		bool EnvelopeHasItems = false;
		//the point fields that this layout set uses (not those only used to switch), in order
		std::vector<std::string> PointFieldNames;
	};
	Set Base;
	std::map<std::string,Set> Variants;
	//whether any layout has a $Switch
	bool HasSwitch = false;
	//the point fields that have a conversion
	std::vector<FieldSpec> PointSpecs;
	//all the point fields that the layouts use, in order
	std::vector<std::string> PointFieldNames;
	//one list for the base and each variant (without repeats) that has point fields: the default identities of a point
	std::vector<std::vector<std::string>> DefaultPointIdentities() const;
	const Set& Get(const std::string& variant) const;
	static CodecLayouts Compile(const Json::Value& definition, const CodecCommon& common, bool reading);
};

//Everything that writing needs to evaluate a layout
struct WriteEnv
{
	const SerialiseContext* Item = nullptr;
	//for an envelope: the values of <DYN:>, and the items that were made
	const DynamicFields* EnvelopeDynamic = nullptr;
	std::vector<Data>* Items = nullptr;
	const CodecCommon* Common = nullptr;
	//called for something that isn't an error but that the user should know
	std::function<void(const std::string&)> Warn;
	msSinceEpoch_t Now = 0;
};

//Evaluates a layout. Returns null Data for "no value". Throws TranslationError if the event can't be written.
std::optional<Data> WriteLayout(const LayoutNode& node, WriteEnv& env);

//The values captured from a message, by placeholder (eg. "<INDEX>", "<POINT:Name>")
//	A default that's a point field, for a field that the message hasn't got, can only be found once the point is known:
//	it's captured as DeferredDefaultPrefix + the field's placeholder, with the placeholder of the point field as the value.
using Captures = std::unordered_map<std::string,Value>;
inline constexpr const char* DeferredDefaultPrefix = "\001default:";

struct ReadEnv
{
	const CodecCommon* Common = nullptr;
	Captures* Out = nullptr;
	//the items of an envelope are left for the caller
	const Data** ItemsData = nullptr;
	//a switch can only be decided once the point is known. If it isn't, the cases are skipped.
	const PointIdentity* Point = nullptr;
	std::function<void(const std::string&)> Warn;
};

//Applies the conversion of a field to a value from a message and captures the result. Returns false (with the reason) if it fails.
bool CaptureFieldValue(const FieldSpec& spec, const Value& raw, ReadEnv& env, std::string& why);

//Splits text into literal pieces and the placeholders (and aliases) that it has
std::vector<LayoutNode::Piece> ScanPieces(const std::string& text, const CodecCommon& common);

//Reads text made of literals and fields (what a Text layout and a Template are) with a regex, in which a field is the shortest text between the literals.
//	escape: the literals are text. If not, they're regex (as a Template can have it).
//	looseWhitespace: whitespace in a literal matches any whitespace, or none.
//	A placeholder that's repeated is only captured the first time, and <SENDERNAME> isn't captured (it's not in a message).
struct PlaceholderPattern
{
	//Throws TranslationError if the regex is bad
	PlaceholderPattern(const std::vector<LayoutNode::Piece>& pieces, bool escape, bool looseWhitespace);
	//The text of what each of Fields captured, in order. False if the text doesn't match.
	bool Match(const std::string& text, std::vector<std::string>& captured) const;

	//the field that each capture is for
	std::vector<FieldSpec> Fields;
	std::string Regex;
private:
	std::regex Re;
};

//Matches a layout against a message. Fills in the captures. Returns whether it matches.
bool ReadLayout(const LayoutNode& node, const Data* data, ReadEnv& env, std::string& why);

//Whether a layout has <ITEMS> in it

//The first field in a layout that makes the output depend on more than the point (or empty if it's static for any one point)
std::string FirstNonStaticField(const LayoutNode& node, SourceLookupMethod lookup);

//The <DYN:> values in captures
DynamicFields DynamicOf(const Captures& captures);

//The point's extra fields for a codec. Checks that the conversions of the fields that have them work for these values.
std::shared_ptr<const TypedPointFields> TypePointFieldsFor(const CodecCommon& common, const std::vector<FieldSpec>& point_specs, const ExtraPointFields& extra);

//The value of a field for a switch (event side), then its case text
std::string SwitchText(const FieldSpec& spec, const Value& value, const CodecCommon& common);

//What's needed to make a value of a field
Value GetFieldValue(const FieldRef& ref, const WriteEnv& env, bool as_text);

//Applies a field's conversion (and its absent action) to a value that was written. Returns nothing for omit.
//	Throws TranslationError if the event can't be written.
std::optional<Value> ApplyWrite(const FieldSpec& spec, Value value, const WriteEnv& env);

/*********************************************************************/
/*  Assembling events from what was read                             */
/*********************************************************************/

//Finds the point that a message is for (from the key, or the captured <POINT:> fields)
//	and the pieces of identity that it has. Returns an error message if the message is bad.
struct PointResolution
{
	std::optional<PointIdentity> Point;
	std::string Error;
};
PointResolution ResolvePoint(const Captures& item, const KeyContext& key, const LogHelpers& log);

//Makes the event. Returns null with a reason if it can't be made.
std::shared_ptr<EventInfo> AssembleEvent(const Captures& item, const Captures* envelope, const PointResolution& resolution, const KeyContext& key,
	const CodecCommon& common, const LogHelpers& log, std::string& error);

//Encoders and decoders for the data tree
Bytes EncodeJSON(const Data& data, const ConvContext& cc);
Bytes EncodeCBOR(const Data& data, const ConvContext& cc);
//Throw TranslationError for a message that can't be decoded
Data DecodeJSON(const uint8_t* data, size_t size);
Data DecodeCBOR(const uint8_t* data, size_t size);

//How a structured codec's data tree is written as bytes, and read back
class IWireFormat
{
public:
	virtual ~IWireFormat() = default;
	//Throws TranslationError if the data can't be written in the format
	virtual Bytes Encode(const Data& data, const ConvContext& cc) const = 0;
	//Throws TranslationError for a message that can't be decoded
	virtual Data Decode(const uint8_t* data, size_t size) const = 0;
	//Whether a codec of this type with no layout gets the default event layout (JSON and CBOR do)
	virtual bool HasDefaultLayout() const { return false; }
};
//Called for each serialiser or deserialiser. Throws TranslationError if the definition is bad (a layout that the format can't write, say).
using WireFormatCreator = std::function<std::shared_ptr<const IWireFormat>(const Json::Value& definition, const CodecEnv& env)>;
//Adds a codec type that has the layouts, fields and conversions of the JSON codec and a format of its own. (Protobuf is one.)
void RegisterStructuredCodec(const std::string& type, WireFormatCreator creator);

//The default event layout of the JSON and CBOR codecs (same members as the default template)
const Json::Value& DefaultEventLayoutDefinition();

} //namespace odc

#endif // ODC_LAYOUT_H
