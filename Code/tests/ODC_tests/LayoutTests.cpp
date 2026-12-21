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
 * LayoutTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * LayoutTests.cpp
 *
 *  The JSON and CBOR codecs: writing and reading layouts, the directives, and the encoders and decoders.
 *  (Members of an object are in alphabetical order, because that's how the config is read.)
 */

#include "../TranslationTestHelpers.h"
#include <catch.hpp>
#include <cmath>
#include <regex>

using namespace odc;
using namespace odctest;

#define SUITE(name) "LayoutTestSuite - " name

namespace
{
std::string JsonCodec(const std::string& item, const std::string& more = "")
{
	return R"({"Type": "JSON", "Item": )" + item + (more.empty() ? "" : ", " + more) + "}";
}
std::string CborCodec(const std::string& item, const std::string& more = "")
{
	return R"({"Type": "CBOR", "Item": )" + item + (more.empty() ? "" : ", " + more) + "}";
}

//The message of a codec for an event
std::string WriteJson(const std::string& item, const std::shared_ptr<const EventInfo>& event, const std::string& more = "", const ExtraPointFields& extra = {},
	const std::string& sender = "", const CodecParams& params = {}, const DynamicFields& dyn = {})
{
	SerialiserHarness ser(JsonCodec(item, more), TranslationConfig(), params);
	return ser.Serialise(event, sender, extra, dyn);
}

std::string HexOf(const std::string& definition, const std::shared_ptr<const EventInfo>& event, const ExtraPointFields& extra = {})
{
	SerialiserHarness ser(definition);
	const auto bytes = ser.SerialiseBytes(event, "", extra);
	return buf2hex(bytes.data(), bytes.size());
}

std::vector<uint8_t> FromHex(const std::string& hex)
{
	return hex2buf(hex);
}
}

/*********************************************************************/
/*  JSON: writing                                                    */
/*********************************************************************/

TEST_CASE(SUITE("JSON values are typed"))
{
	const std::string item = R"({"a": "<INDEX>", "b": "<PAYLOAD>", "c": "<EVENTTYPE>", "d": "<QUALITY>", "e": "<TIMESTAMP>", "f": "<SOURCEPORT>", "g": "<SENDERNAME>"})";
	CHECK(WriteJson(item, MakeAnalog(7, 230.5), "", {}, "Snd") == R"({"a":7,"b":230.5,"c":"Analog","d":"|ONLINE|","e":1700000000123,"f":"SrcPort","g":"Snd"})");
	CHECK(WriteJson(item, MakeBinary(3, true), "", {}, "Snd").find(R"("b":true)") != std::string::npos);
	CHECK(WriteJson(item, MakeBinary(3, false), "", {}, "Snd").find(R"("b":false)") != std::string::npos);

	auto counter = std::make_shared<EventInfo>(EventType::Counter, 1, "", QualityFlags::ONLINE, TS);
	counter->SetPayload<EventType::Counter>(4000000000u);
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", counter) == R"({"v":4000000000})");

	//octet strings are text, as OctetStringFormat says
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeOctets(1, "ab")) == R"({"v":"YWI="})");
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeOctets(1, "ab"), R"("OctetStringFormat": "Hex")") == R"({"v":"6162"})");

	//a quality event's payload is the flags, as text
	auto quality = std::make_shared<EventInfo>(EventType::BinaryQuality, 1, "", QualityFlags::ONLINE, TS);
	quality->SetPayload<EventType::BinaryQuality>(QualityFlags::COMM_LOST);
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", quality) == R"({"v":"|COMM_LOST|"})");

	//numbers are written as short as they can be
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeAnalog(1, 1.0)) == R"({"v":1.0})");
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeAnalog(1, 0.1)) == R"({"v":0.1})");
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeAnalog(1, -1234.5678)) == R"({"v":-1234.5678})");
	CHECK(WriteJson(R"({"v": "<PAYLOAD>"})", MakeAnalog(1, std::nan(""))) == R"({"v":null})");

	//point fields and parameters
	CHECK(WriteJson(R"({"n": "<POINT:Name>", "s": "<PARAM:Site>"})", MakeAnalog(1, 1), R"("RequiredParams": ["Site"])", {
		{"Name", "Pt"}
	}, "",
	{
		{"Site", Value(std::string("S1"))}
	}) == R"({"n":"Pt","s":"S1"})");
}

TEST_CASE(SUITE("JSON text is escaped"))
{
	//(the expected value is a plain string, not raw: stringifying a raw string with backslashes/quotes for CHECK's
	//	failure message confuses MSVC's preprocessor)
	CHECK(WriteJson(R"({"n": "<POINT:Name>"})", MakeAnalog(1, 1), "", {
		{"Name", "a\"b\\c\nd\te\x01"}
	}) == "{\"n\":\"a\\\"b\\\\c\\nd\\te\\u0001\"}");
	//other text goes through, UTF-8 included
	CHECK(WriteJson(R"({"n": "<POINT:Name>"})", MakeAnalog(1, 1), "", {
		{"Name", "caf\xC3\xA9 <b>"}
	}) == "{\"n\":\"caf\xC3\xA9 <b>\"}");
	//a literal that looks like a placeholder, but isn't
	CHECK(WriteJson(R"({"n": "<html>"})", MakeAnalog(1, 1)) == R"({"n":"<html>"})");
	//literals of any type
	CHECK(WriteJson(R"({"a": 1, "b": 2.5, "c": true, "d": null, "e": "x", "f": [1, "y"]})", MakeAnalog(1, 1)) == R"({"a":1,"b":2.5,"c":true,"d":null,"e":"x","f":[1,"y"]})");
}

TEST_CASE(SUITE("JSON composite payloads are maps of their parts"))
{
	CHECK(WriteJson(R"({"p": "<PAYLOAD>"})", MakeCROB(1, ControlCode::LATCH_ON)) ==
		R"({"p":{"Code":"LATCH_ON","Count":1,"OnTimeMs":100,"OffTimeMs":100,"Status":"SUCCESS"}})");
	CHECK(WriteJson(R"({"c": "<PAYLOAD:Code>", "n": "<PAYLOAD:OnTimeMs>", "s": "<PAYLOAD:Status>"})", MakeCROB(1, ControlCode::PULSE_ON, 2, 750)) ==
		R"({"c":"PULSE_ON","n":750,"s":"SUCCESS"})");

	auto ao = std::make_shared<EventInfo>(EventType::AnalogOutputDouble64, 1, "", QualityFlags::ONLINE, TS);
	ao->SetPayload<EventType::AnalogOutputDouble64>(AOD(5.5, CommandStatus::TIMEOUT));
	CHECK(WriteJson(R"({"p": "<PAYLOAD>"})", ao) == R"({"p":{"Value":5.5,"Status":"TIMEOUT"}})");
	CHECK(WriteJson(R"({"v": "<PAYLOAD:Value>"})", ao) == R"({"v":5.5})");
	//a part that the event's type hasn't got has no value
	CHECK(WriteJson(R"({"v": "<PAYLOAD:Code>", "i": "<INDEX>"})", ao) == R"({"i":1})");
	//the whole payload can be converted: it's then the text of the payload
	CHECK(WriteJson(R"({"p": {"$Field": "<PAYLOAD>", "$As": "Text"}})", MakeCROB(1, ControlCode::LATCH_ON)) == R"({"p":"|LATCH_ON|Count 1|ON 100ms|OFF 100ms|"})");
}

TEST_CASE(SUITE("JSON quality flags"))
{
	auto event = MakeAnalog(1, 1);
	event->SetQuality(QualityFlags::ONLINE | QualityFlags::RESTART);
	CHECK(WriteJson(R"({"o": "<QUALITY:ONLINE>", "r": "<QUALITY:RESTART>", "c": "<QUALITY:COMM_LOST>"})", event) == R"({"c":false,"o":true,"r":true})");
	CHECK_THROWS_WITH(SerialiserHarness(JsonCodec(R"({"o": "<QUALITY:NOSUCH>"})")).Serialise(event), Catch::Contains("NOSUCH"));
}

TEST_CASE(SUITE("JSON conversions"))
{
	auto binary = MakeBinary(1, true);
	CHECK(WriteJson(R"({"a": {"$Field": "<EVENTTYPE>", "$As": "Integer"}, "b": {"$Field": "<PAYLOAD>", "$As": "Number"}, "c": {"$Field": "<TIMESTAMP>", "$As": "DateTime"}})", binary) ==
		R"({"a":1,"b":1,"c":"2023-11-14T22:13:20.123+00:00"})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Text"}})", MakeAnalog(1, 230.5)) == R"({"a":"230.5"})");
	CHECK(WriteJson(R"({"a": {"$Field": "<INDEX>", "$As": "Text"}})", MakeAnalog(12, 1)) == R"({"a":"12"})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Scale", "Factor": 0.5}})", MakeAnalog(1, 10)) == R"({"a":5.0})");
	CHECK(WriteJson(R"({"a": {"$Field": "<TIMESTAMP>", "$As": "DateTime", "Zone": "America/New_York", "Format": "%FT%T%Ez"}})", MakeAnalog(1, 1, "", 1705320000123)) ==
		R"({"a":"2024-01-15T07:00:00.123-05:00"})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD:Code>", "$As": "Map", "Map": {"LATCH_ON": "CLOSE", "LATCH_OFF": "OPEN"}}})", MakeCROB(1, ControlCode::LATCH_OFF)) == R"({"a":"OPEN"})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD:Code>", "$As": "Map", "Map": {"LATCH_ON": true, "LATCH_OFF": false}}})", MakeCROB(1, ControlCode::LATCH_ON)) == R"({"a":true})");

	//a number that's out of range is an error, unless the field says otherwise
	CHECK_THROWS(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Int32Bits"}})", MakeAnalog(1, 1e12)));
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Int32Bits", "$OnRangeError": "Clamp"}})", MakeAnalog(1, 1e12)) == R"({"a":2147483647})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Integer"}})", MakeAnalog(1, 1e30), R"("OnRangeError": "Clamp")") == R"({"a":9223372036854775807})");
	//and an unmapped value
	CHECK_THROWS(WriteJson(R"({"a": {"$Field": "<PAYLOAD:Code>", "$As": "Map", "Map": {"LATCH_ON": 1}}})", MakeCROB(1, ControlCode::PULSE_OFF)));
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD:Code>", "$As": "Map", "Map": {"LATCH_ON": 1}, "$OnRangeError": "Default"}, "i": "<INDEX>"})", MakeCROB(1, ControlCode::PULSE_OFF)) == R"({"i":1})");
}

TEST_CASE(SUITE("JSON Fields: conversions for a placeholder everywhere, and aliases"))
{
	//Fields changes the placeholder wherever it is in the codec, and an inline conversion overrides it
	CHECK(WriteJson(R"({"a": "<TIMESTAMP>", "b": {"$Field": "<TIMESTAMP>", "$As": "Integer"}, "c": ["<TIMESTAMP>"]})", MakeAnalog(1, 1),
		R"("Fields": [{"$Field": "<TIMESTAMP>", "$As": "DateTime", "Format": "%FT%TZ"}])") ==
		R"({"a":"2023-11-14T22:13:20.123Z","b":1700000000123,"c":["2023-11-14T22:13:20.123Z"]})");

	//an alias is another placeholder, so a value can be written two ways
	const std::string fields = R"("Fields": [{"$Alias": "TYPE_NUMBER", "$Field": "<EVENTTYPE>", "$As": "Integer"}, {"$Alias": "TS_TEXT", "$Field": "<TIMESTAMP>", "$As": "DateTime"}])";
	CHECK(WriteJson(R"({"name": "<EVENTTYPE>", "num": "<TYPE_NUMBER>", "ts": "<TIMESTAMP>", "text": "<TS_TEXT>"})", MakeAnalog(1, 1), fields) ==
		R"({"name":"Analog","num":3,"text":"2023-11-14T22:13:20.123+00:00","ts":1700000000123})");
	//and it can be in text
	CHECK(WriteJson(R"({"id": "<TYPE_NUMBER>-<INDEX>"})", MakeAnalog(9, 1), fields) == R"({"id":"3-9"})");
	//and a key
	CHECK(WriteJson(R"({"<TYPE_NUMBER>": "<INDEX>"})", MakeAnalog(9, 1), fields) == R"({"3":9})");

	//the codec's options are the defaults of a conversion
	CHECK(WriteJson(R"({"t": "<TS_TEXT>"})", MakeAnalog(1, 1), R"("DateTimeOptions": {"Zone": "UTC", "Format": "%Y/%m/%d %T"}, )" + fields) == R"({"t":"2023/11/14 22:13:20.123"})");
}

TEST_CASE(SUITE("JSON Fields: a layout can change the range policy of an inherited conversion"))
{
	const std::string fields = R"("Fields": [{"$Field": "<PAYLOAD>", "$As": "Int32Bits", "$OnRangeError": "Clamp"}])";
	//Clamp from Fields, and a layout that has Default instead (the default of an integer is 0)
	CHECK(WriteJson(R"({"a": "<PAYLOAD>"})", MakeAnalog(1, 1e12), fields) == R"({"a":2147483647})");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD>", "$OnRangeError": "Default"}})", MakeAnalog(1, 1e12), fields) == R"({"a":0})");
}

TEST_CASE(SUITE("JSON absent values"))
{
	const std::string item = R"({"a": {"$Field": "<POINT:X>"}, "b": {"$Field": "<POINT:X>", "$IfAbsent": "Null"}, "c": {"$Field": "<POINT:X>", "$IfAbsent": {"Default": "dflt"}},
		"d": {"$Field": "<POINT:X>", "$IfAbsent": {"Default": "<PARAM:P>"}}, "e": "<INDEX>", "f": {"$Field": "<POINT:X>", "$IfAbsent": "Omit"}, "g": {"$Field": "<POINT:X>", "$IfAbsent": {"Default": 7}}})";
	CodecParams params{
		{"P", Value(std::string("pv"))}
	};
	//by default, the member isn't there
	CHECK(WriteJson(item, MakeAnalog(1, 1), "", {}, "", params) == R"({"b":null,"c":"dflt","d":"pv","e":1,"g":7})");
	CHECK(WriteJson(item, MakeAnalog(1, 1), "", {
		{"X", "x"}
	}, "", params) == R"({"a":"x","b":"x","c":"x","d":"x","e":1,"f":"x","g":"x"})");

	CHECK_THROWS_WITH(WriteJson(R"({"a": {"$Field": "<POINT:X>", "$IfAbsent": "Error"}})", MakeAnalog(1, 1)), Catch::Contains("<POINT:X>"));
	//text with a missing value isn't sent
	CHECK_THROWS(WriteJson(R"({"id": "<POINT:Site>.<POINT:Name>"})", MakeAnalog(1, 1), "", {
		{"Site", "S"}
	}));
	CHECK(WriteJson(R"({"id": "<POINT:Site>.<POINT:Name>"})", MakeAnalog(1, 1), "", {
		{"Site", "S"}, {"Name", "N"}
	}) == R"({"id":"S.N"})");
	//an event with no payload
	auto bare = std::make_shared<EventInfo>(EventType::Analog, 1, "", QualityFlags::ONLINE, TS);
	CHECK(WriteJson(R"({"p": "<PAYLOAD>", "i": "<INDEX>"})", bare) == R"({"i":1})");
	CHECK(WriteJson(R"({"p": {"$Field": "<PAYLOAD>", "$IfAbsent": "Null"}})", bare) == R"({"p":null})");
	//in an array, an absent value is null: the positions matter
	CHECK(WriteJson(R"(["<INDEX>", "<PAYLOAD>", "<INDEX>"])", bare) == "[1,null,1]");
	CHECK(WriteJson(R"({"a": {"$Field": "<PAYLOAD:Code>", "$IfAbsent": {"Default": "LATCH_ON"}}})", bare) == R"({"a":"LATCH_ON"})");
}

TEST_CASE(SUITE("JSON $Switch, $Ref and $$"))
{
	const std::string sw = R"({"v": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": {"a": "<PAYLOAD>"}, "Binary": {"b": "<PAYLOAD>"}}, "$Default": {}}})";
	CHECK(WriteJson(sw, MakeAnalog(1, 230.5)) == R"({"v":{"a":230.5}})");
	CHECK(WriteJson(sw, MakeBinary(1, true)) == R"({"v":{"b":true}})");
	CHECK(WriteJson(sw, MakeCROB(1, ControlCode::LATCH_ON)) == R"({"v":{}})");
	//no case, and no default: the member isn't there
	CHECK(WriteJson(R"({"v": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": 1}}, "i": "<INDEX>"})", MakeBinary(1, true)) == R"({"i":1})");

	//the cases are the text of the field as the codec writes it
	CHECK(WriteJson(R"({"v": {"$Switch": "<EVENTTYPE_NUMBER>", "$Cases": {"3": "analog", "1": "binary"}}})", MakeBinary(1, true),
		R"("Fields": [{"$Alias": "EVENTTYPE_NUMBER", "$Field": "<EVENTTYPE>", "$As": "Integer"}])") == R"({"v":"binary"})");
	//on a point field, or a parameter
	CHECK(WriteJson(R"({"v": {"$Switch": "<POINT:DataType>", "$Cases": {"Float": {"f": "<PAYLOAD>"}, "Int": {"i": "<PAYLOAD>"}}}})", MakeAnalog(1, 2.5), "", {
		{"DataType", "Float"}
	}) == R"({"v":{"f":2.5}})");
	CHECK(WriteJson(R"({"v": {"$Switch": "<PARAM:Mode>", "$Cases": {"a": "A", "b": "B"}}})", MakeAnalog(1, 2.5), "", {}, "", {
		{"Mode", Value(std::string("b"))}
	}) == R"({"v":"B"})");

	CHECK(WriteJson(R"({"x": {"$Ref": "frag"}, "y": {"$Ref": "frag"}})", MakeAnalog(1, 1), R"("Fragments": {"frag": {"i": "<INDEX>"}})") == R"({"x":{"i":1},"y":{"i":1}})");
	//a fragment can use another
	CHECK(WriteJson(R"({"x": {"$Ref": "outer"}})", MakeAnalog(1, 1), R"("Fragments": {"outer": {"o": {"$Ref": "inner"}}, "inner": "<INDEX>"})") == R"({"x":{"o":1}})");

	//a member whose name starts with $
	CHECK(WriteJson(R"({"$$name": "<INDEX>", "$$$x": 1})", MakeAnalog(4, 1)) == R"({"$$x":1,"$name":4})");
}

TEST_CASE(SUITE("JSON envelopes and items"))
{
	const std::string layout = R"("Envelope": {"count": "<ITEMCOUNT>", "id": "<UUID>", "points": "<ITEMS>", "seq": "<DYN:seq>", "site": "<PARAM:Site>", "sent": "<NOW>"}, "RequiredParams": ["Site"])";
	SerialiserHarness ser(JsonCodec(R"({"i": "<INDEX>", "s": "<DYN:s>"})", layout), TranslationConfig(), {
		{"Site", Value(std::string("S1"))}
	});

	//a single event is a batch of one
	auto text = ser.Serialise(MakeAnalog(4, 1), "", {}, {
		{"seq", Value(int64_t(5))}, {"s", Value(std::string("x"))}
	});
	auto json = ParseJSON(text);
	CHECK(json["count"].asInt() == 1);
	CHECK(json["seq"].asInt() == 5);
	CHECK(json["site"].asString() == "S1");
	CHECK(json["points"].size() == 1);
	CHECK(json["points"][0]["i"].asInt() == 4);
	CHECK(json["points"][0]["s"].asString() == "x");
	CHECK(std::regex_match(json["id"].asString(), std::regex("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}")));
	CHECK(json["sent"].asUInt64() > 1700000000123ULL);
	//a new id for each message
	CHECK(ParseJSON(ser.Serialise(MakeAnalog(4, 1)))["id"] != json["id"]);

	//the port chooses what goes in a message
	ser.Out.clear();
	std::vector<SerialiseContext> items;
	for(size_t i = 1; i <= 3; ++i)
		items.push_back(ser.Context(MakeAnalog(i, 1), "", {}, {
			{"s", Value(int64_t(i))}
		}));
	ser.FeedBatch(items, {
		{"seq", Value(int64_t(9))}
	});
	REQUIRE(ser.Out.size() == 1);
	json = ParseJSON(Str(ser.Out[0].Payload));
	CHECK(json["count"].asInt() == 3);
	CHECK(json["seq"].asInt() == 9);
	REQUIRE(json["points"].size() == 3);
	CHECK(json["points"][2]["i"].asInt() == 3);
	CHECK(json["points"][2]["s"].asInt() == 3);
}

TEST_CASE(SUITE("JSON codec without an envelope: a message for each item"))
{
	SerialiserHarness ser(JsonCodec(R"({"i": "<INDEX>"})"));
	std::vector<SerialiseContext> items;
	for(size_t i = 1; i <= 3; ++i)
		items.push_back(ser.Context(MakeAnalog(i, 1)));
	ser.FeedBatch(items, {});
	REQUIRE(ser.Out.size() == 3);
	CHECK(Str(ser.Out[0].Payload) == R"({"i":1})");
	CHECK(Str(ser.Out[2].Payload) == R"({"i":3})");
}

TEST_CASE(SUITE("JSON: arrays, and a field as a key"))
{
	CHECK(WriteJson(R"(["<INDEX>", "<PAYLOAD>", "<EVENTTYPE>"])", MakeAnalog(7, 230.5)) == R"([7,230.5,"Analog"])");
	CHECK(WriteJson(R"({"<INDEX>": "<PAYLOAD>"})", MakeAnalog(7, 230.5)) == R"({"7":230.5})");
	CHECK(WriteJson(R"({"<EVENTTYPE>": {"<INDEX>": "<PAYLOAD>"}})", MakeAnalog(7, 230.5)) == R"({"Analog":{"7":230.5}})");
}

TEST_CASE(SUITE("JSON variants"))
{
	SerialiserHarness ser(R"({"Type": "JSON", "Item": {"i": "<INDEX>"}, "Variants": {"long": {"Item": {"i": "<INDEX>", "p": "<PAYLOAD>"}}, "wrapped": {"Envelope": {"w": "<ITEMS>"}}}})");
	CHECK(ser.Serialise(MakeAnalog(1, 2.5)) == R"({"i":1})");
	CHECK(ser.Serialise(MakeAnalog(1, 2.5), "", {}, {}, "long") == R"({"i":1,"p":2.5})");
	CHECK(ser.Serialise(MakeAnalog(1, 2.5), "", {}, {}, "wrapped") == R"({"w":[{"i":1}]})");
	//a variant that the codec hasn't got is the base layout
	CHECK(ser.Serialise(MakeAnalog(1, 2.5), "", {}, {}, "nothing") == R"({"i":1})");
	CHECK(ser.Ser->VariantNames() == std::set<std::string>{"long", "wrapped"});
}

TEST_CASE(SUITE("JSON default layout"))
{
	SerialiserHarness ser(R"({"Type": "JSON"})");
	auto text = ser.Serialise(MakeAnalog(7, 230.5), "Snd", {
		{"Name", "Seven"}
	});
	CHECK(text == R"({"DateTime":"2023-11-14T22:13:20.123+00:00","Description":"Seven","EventType":"Analog","Index":7,"NumericEventType":3,"NumericQuality":1,)"
		R"("Payload":230.5,"Quality":"|ONLINE|","SenderName":"Snd","SourcePort":"SrcPort","Timestamp":1700000000123})");
	auto json = ParseJSON(text);
	CHECK(json["EventType"].asString() == "Analog");
	CHECK(json["NumericEventType"].asInt() == 3);
	CHECK(json["Index"].asInt() == 7);
	CHECK(json["Description"].asString() == "Seven");
	CHECK(json["Timestamp"].asUInt64() == TS);
	CHECK(json["DateTime"].asString() == "2023-11-14T22:13:20.123+00:00");
	CHECK(json["Quality"].asString() == "|ONLINE|");
	CHECK(json["NumericQuality"].asInt() == 1);
	CHECK(json["Payload"].asDouble() == 230.5);
	CHECK(json["SourcePort"].asString() == "SrcPort");
	CHECK(json["SenderName"].asString() == "Snd");
	//a point without a Name has no Description
	CHECK_FALSE(ParseJSON(ser.Serialise(MakeAnalog(7, 230.5))).isMember("Description"));
	//a binary is a boolean
	CHECK(ParseJSON(ser.Serialise(MakeBinary(7, true)))["Payload"].asBool());

	//and it can be read back
	DeserialiserHarness des(R"({"Type": "JSON"})");
	CheckSameEvent(des.First(text), MakeAnalog(7, 230.5, "SrcPort"));
}

TEST_CASE(SUITE("layout config errors"))
{
	auto error = [](const std::string& def){ return SerialiserHarness(def); };
	auto fails = [&](const std::string& item, const std::string& more, const char* what)
			 {
				 CAPTURE(item, more);
				 CHECK_THROWS_WITH(error(JsonCodec(item, more)), Catch::Contains(what));
			 };
	fails(R"({"a": {"$Bad": 1}})", "", "$Bad");
	//a flag or a part that can never exist is found when the codec is made, not for every event
	fails(R"({"a": "<QUALITY:NOPE>"})", "", "isn't a quality flag");
	fails(R"({"a": "<PAYLOAD:Nope>"})", "", "isn't a part of any payload");
	fails(R"({"a": {"$Field": "<QUALITY:online>"}})", "", "isn't a quality flag");
	CHECK_NOTHROW(error(JsonCodec(R"({"a": "<QUALITY:ONLINE>", "b": "<PAYLOAD:Count>"})")));
	fails(R"({"a": {"$Ref": "nothing"}})", "", "nothing");
	fails(R"({"a": {"$Ref": "x"}})", R"("Fragments": {"x": {"$Ref": "x"}})", "refers to itself");
	fails(R"({"a": {"$Ref": "x"}})", R"("Fragments": {"x": {"b": {"$Ref": "y"}}, "y": {"c": {"$Ref": "x"}}})", "refers to itself");
	fails(R"({"a": {"$Switch": "<INDEX>"}})", "", "$Cases");
	fails(R"({"a": {"$Switch": "<EVENTTYPE>", "$Cases": {"Nonsense": 1}}})", "", "Nonsense");
	fails(R"({"a": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": 1}, "$Extra": 2}})", "", "$Extra");
	fails(R"({"a": {"$Switch": "NOTAFIELD", "$Cases": {"x": 1}}})", "", "NOTAFIELD");
	fails(R"({"a": {"$Field": "<INDEX>", "$As": "Nothing"}})", "", "Nothing");
	fails(R"({"a": {"$Field": "<INDEX>", "$OnRangeError": "Sometimes"}})", "", "Sometimes");
	fails(R"({"a": {"$Field": "<INDEX>", "$IfAbsent": "Whenever"}})", "", "$IfAbsent");
	fails(R"({"a": {"$Field": "<PAYLOAD>", "$As": "Scale"}})", "", "Factor");
	fails(R"({"a": {"$Field": "NOTAFIELD"}})", "", "NOTAFIELD");
	fails(R"({"a": {"$Field": "<INDEX>", "$Alias": "X"}})", "", "$Alias");
	fails(R"({"a": {"$Field": "<INDEX>", "$As": "DateTime", "Format": "%S.%e"}})", "", "legacy");
	fails(R"({"a": 1})", R"("OnRangeError": "Sometimes")", "OnRangeError");
	fails(R"({"a": 1})", R"("OctetStringFormat": "Octal")", "OctetStringFormat");
	fails(R"({"a": 1})", R"("DateTimeOptions": {"Style": "legacy"})", "legacy");
	//the envelope can only have what isn't an item's
	fails(R"({"a": 1})", R"("Envelope": {"i": "<INDEX>", "p": "<ITEMS>"})", "<INDEX>");
	fails(R"({"a": 1})", R"("Envelope": {"i": "<PAYLOAD:Code>"})", "belongs to an item");
	fails(R"({"a": "<ITEMS>x"})", "", "<ITEMS>");
	//required parameters
	fails(R"({"a": "<PARAM:Site>"})", R"("RequiredParams": ["Site"])", "Site");
	//fields
	fails(R"({"a": 1})", R"("Fields": [{"$Field": "<INDEX>"}, {"$Field": "<INDEX>"}])", "more than one");
	fails(R"({"a": 1})", R"("Fields": [{"$Alias": "INDEX", "$Field": "<TIMESTAMP>"}])", "built in");
	fails(R"({"a": 1})", R"("Fields": [{"$Alias": "A:B", "$Field": "<TIMESTAMP>"}])", "$Alias");
	fails(R"({"a": 1})", R"("Fields": [{"$Alias": "X", "$Field": "<TIMESTAMP>"}, {"$Alias": "X", "$Field": "<INDEX>"}])", "more than one");
	fails(R"({"a": 1})", R"("Fields": [{"$Field": "nothing"}])", "placeholder");
	fails(R"({"a": 1})", R"("Fields": [{"$As": "Integer"}])", "$Field");
	fails(R"({"a": 1})", R"("Fields": {"x": 1})", "array");
	//not a layout
	CHECK_THROWS(error(R"({"Type": "JSON", "Item": {"a": {"$Ref": 1}}, "Params": 5})"));
	CHECK_THROWS(error(R"({"Type": "Template"})"));
	CHECK_THROWS(error(R"({"Type": "Literal"})"));
	CHECK_THROWS(error(R"({"Type": "Template", "Template": "<ITEMS>"})"));

	//two placeholders with nothing between can't be read, but can be written
	CHECK_NOTHROW(SerialiserHarness(JsonCodec(R"({"a": "<POINT:A><POINT:B>"})")));
	CHECK_THROWS_WITH(DeserialiserHarness(JsonCodec(R"({"a": "<POINT:A><POINT:B>"})")), Catch::Contains("nothing between"));
	//<ITEMS> in an array with other things can't be read
	CHECK_THROWS(DeserialiserHarness(R"({"Type": "JSON", "Item": {"a": 1}, "Envelope": ["x", "<ITEMS>"]})"));
	CHECK_NOTHROW(DeserialiserHarness(R"({"Type": "JSON", "Item": {"a": 1}, "Envelope": ["<ITEMS>"]})"));
}

/*********************************************************************/
/*  JSON: reading                                                    */
/*********************************************************************/

TEST_CASE(SUITE("JSON reading: by key, ignoring the rest"))
{
	DeserialiserHarness des(JsonCodec(R"({"index": "<INDEX>", "type": "<EVENTTYPE>", "v": "<PAYLOAD>", "t": "<TIMESTAMP>", "q": "<QUALITY>", "s": "<SOURCEPORT>"})"));

	auto event = des.First(R"({"v": 1.5, "type": "Analog", "index": 4, "extra": {"x": [1, 2]}, "t": 99, "q": "|ONLINE|COMM_LOST|", "s": "Src"})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 4);
	CHECK(event->GetPayload<EventType::Analog>() == 1.5);
	CHECK(event->GetTimestamp() == 99);
	CHECK(event->GetQuality() == (QualityFlags::ONLINE | QualityFlags::COMM_LOST));
	CHECK(event->GetSourcePort() == "Src");

	//1 and 1.0 are both a number
	event = des.First(R"({"v": 1, "type": "Analog", "index": 4})");
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 1.0);
	event = des.First(R"({"v": 1.0, "type": "Counter", "index": 4})");
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Counter>() == 1);
	event = des.First(R"({"v": true, "type": "Binary", "index": 4})");
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Binary>());
	//the type can be a number
	event = des.First(R"({"v": 1, "type": 1, "index": 4})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Binary);

	//the timestamp is now, if there isn't one. The quality is online.
	auto before = msSinceEpoch();
	event = des.First(R"({"v": 1.5, "type": "Analog", "index": 4})");
	REQUIRE(event);
	CHECK(event->GetTimestamp() >= before);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	//and the payload is optional
	event = des.First(R"({"type": "Analog", "index": 4})");
	REQUIRE(event);
	CHECK_FALSE(event->HasPayload());

	//errors
	CHECK_THROWS(des.Deserialise("not json"));
	CHECK_THROWS(des.Deserialise("[1,2]"));
	CHECK_THROWS(des.Deserialise(R"({"v": 1.5, "type": "Nonsense", "index": 4})"));
	CHECK_THROWS(des.Deserialise(R"({"v": "x", "type": "Analog", "index": 4})"));
	CHECK_THROWS(des.Deserialise(R"({"v": 1.5, "type": "Analog", "index": -4})"));
	CHECK_THROWS(des.Deserialise(R"({"v": 1.5, "index": 4})"));       //nothing says the type
	CHECK_THROWS(des.Deserialise(R"({"v": 1.5, "type": "Analog"})")); //or the index
}

TEST_CASE(SUITE("JSON reading: literals have to match"))
{
	DeserialiserHarness des(JsonCodec(R"({"kind": "reading", "version": 2, "index": "<INDEX>", "type": "<EVENTTYPE>"})"));
	CHECK(des.First(R"({"kind": "reading", "version": 2, "index": 1, "type": "Analog"})"));
	CHECK(des.First(R"({"kind": "reading", "version": 2.0, "index": 1, "type": "Analog"})"));
	CHECK_FALSE(des.First(R"({"kind": "other", "version": 2, "index": 1, "type": "Analog"})"));
	CHECK_FALSE(des.First(R"({"kind": "reading", "version": 3, "index": 1, "type": "Analog"})"));
	CHECK_FALSE(des.First(R"({"version": 2, "index": 1, "type": "Analog"})"));
}

TEST_CASE(SUITE("JSON reading: text with placeholders is split"))
{
	DeserialiserHarness des(JsonCodec(R"({"id": "<POINT:Device>.<POINT:Name>", "type": "Analog", "v": "<PAYLOAD>"})"));
	std::vector<std::pair<std::string,std::string>> fields;
	//no point map here: see what's captured through the engine
	TranslationSettings s;
	s.Codecs["c"] = ParseJSON(JsonCodec(R"({"id": "<POINT:Device>.<POINT:Name>", "v": "<PAYLOAD>"})"));
	s.DefaultPayloadCodec = "c";
	s.DefaultChannel = "ch";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Device": "RTU1", "Name": "Bay2.Breaker"}, {"Index": 2, "Device": "RTU1.Bay2", "Name": "Breaker"}]})");
	s.ClashDetection = KeyClashDetection::Dynamic;
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	//the shortest match for the first: RTU1, and the rest is the name
	std::string msg = R"({"id": "RTU1.Bay2.Breaker", "v": 1.5})";
	auto event = engine.Deserialise("ch", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 1);
	//text that doesn't fit
	msg = R"({"id": "nodots", "v": 1.5})";
	CHECK_FALSE(engine.Deserialise("ch", nullptr, 0, RawBytes(msg), msg.size()));
}

TEST_CASE(SUITE("JSON reading: the literals in text are text, not a regex, and a value can have line breaks"))
{
	TranslationSettings s;
	s.Codecs["c"] = ParseJSON(JsonCodec(R"({"id": "(a.b)<POINT:Name>[x]", "v": "<PAYLOAD>"})"));
	s.DefaultPayloadCodec = "c";
	s.DefaultChannel = "ch";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Name": "one"}, {"Index": 2, "Name": "two\nlines"}]})");
	s.ClashDetection = KeyClashDetection::Dynamic;
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	auto read = [&](const std::string& id)
			{
				std::string msg = R"({"id": ")" + id + R"(", "v": 1.5})";
				return engine.Deserialise("ch", nullptr, 0, RawBytes(msg), msg.size());
			};
	REQUIRE(read("(a.b)one[x]"));
	CHECK(read("(a.b)one[x]")->GetIndex() == 1);
	CHECK_FALSE(read("(aXb)one[x]")); //the dot isn't a wildcard
	CHECK_FALSE(read("a.bone[x]"));   //nor are the brackets groups
	auto lines = read("(a.b)two\\nlines[x]");
	REQUIRE(lines);
	CHECK(lines->GetIndex() == 2);
}

TEST_CASE(SUITE("JSON reading: parts of a payload"))
{
	//the guide's example: a control that a message says with fewer parts than there are in the payload
	const std::string def = R"({"Type": "JSON", "Item": {"code": {"$Field": "<PAYLOAD:Code>", "$As": "Map", "Map": {"LATCH_ON": "CLOSE", "LATCH_OFF": "OPEN", "PULSE_ON": "PULSE"}},
		"on_s": {"$Field": "<PAYLOAD:OnTimeMs>", "$As": "Scale", "Factor": 0.001}}})";
	DeserialiserHarness des(def);
	KeyContext key;
	auto crob_key = [&](const std::string& fields)
			    {
				    auto extra = std::make_shared<ExtraPointFields>();
				    if(!fields.empty())
					    for(const auto& [k, v] : ExtraPointFields{
				{"OnTimeMs", "1000"}, {"Count", "3"}, {"OffTimeMs", "50"}
			})
						    if(fields.find(k) != std::string::npos)
							    (*extra)[k] = v;
				    KeyContext k;
				    k.Hint = PointIdentity{EventType::ControlRelayOutputBlock, 5, std::nullopt, extra};
				    return k;
			    };

	//the message has the code and the time; the rest is the type's default
	auto event = des.First(R"({"code": "PULSE", "on_s": 2.5})", crob_key(""));
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::ControlRelayOutputBlock);
	CHECK(event->GetIndex() == 5);
	auto crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.functionCode == ControlCode::PULSE_ON);
	CHECK(crob.onTimeMS == 2500);
	CHECK(crob.count == 1);
	CHECK(crob.offTimeMS == 100);
	CHECK(crob.status == CommandStatus::SUCCESS);

	//a part that the message hasn't got comes from the point's field of that name
	event = des.First(R"({"code": "OPEN"})", crob_key("OnTimeMs Count OffTimeMs"));
	REQUIRE(event);
	crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.functionCode == ControlCode::LATCH_OFF);
	CHECK(crob.onTimeMS == 1000);
	CHECK(crob.count == 3);
	CHECK(crob.offTimeMS == 50);
	//and what the message has wins
	event = des.First(R"({"code": "OPEN", "on_s": 0.5})", crob_key("OnTimeMs"));
	CHECK(event->GetPayload<EventType::ControlRelayOutputBlock>().onTimeMS == 500);

	//then a parameter
	DeserialiserHarness with_param(def, TranslationConfig(), {
		{"Count", Value(uint64_t(9))}, {"OffTimeMs", Value(std::string("7"))}
	});
	event = with_param.First(R"({"code": "OPEN"})", crob_key("OffTimeMs"));
	REQUIRE(event);
	crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.count == 9);
	CHECK(crob.offTimeMS == 50); //the point's, before the parameter

	//a message that doesn't map is an error
	CHECK_THROWS(des.Deserialise(R"({"code": "TOGGLE"})", crob_key("")));
	//no parts, no payload
	event = des.First(R"({})", crob_key(""));
	REQUIRE(event);
	CHECK_FALSE(event->HasPayload());

	//a member for a part that the point's type hasn't got is ignored
	KeyContext analog_key;
	analog_key.Hint = PointIdentity{EventType::AnalogOutputDouble64, 1, std::nullopt, nullptr};
	DeserialiserHarness mixed(R"({"Type": "JSON", "Item": {"code": "<PAYLOAD:Code>", "setpoint": "<PAYLOAD:Value>"}})");
	event = mixed.First(R"({"code": "LATCH_ON", "setpoint": 5.5})", analog_key);
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::AnalogOutputDouble64>() == AOD(5.5, CommandStatus::SUCCESS));
	analog_key.Hint = PointIdentity{EventType::ControlRelayOutputBlock, 1, std::nullopt, nullptr};
	event = mixed.First(R"({"code": "LATCH_ON", "setpoint": 5.5})", analog_key);
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::ControlRelayOutputBlock>().functionCode == ControlCode::LATCH_ON);
}

TEST_CASE(SUITE("JSON reading: $IfAbsent defaults for a part"))
{
	KeyContext key;
	auto fields = std::make_shared<ExtraPointFields>(ExtraPointFields{
		{"PulseMs", "300"}
	});
	key.Hint = PointIdentity{EventType::ControlRelayOutputBlock, 5, std::nullopt, fields};
	DeserialiserHarness des(R"({"Type": "JSON", "Item": {"code": "<PAYLOAD:Code>", "ms": {"$Field": "<PAYLOAD:OnTimeMs>", "$IfAbsent": {"Default": "<POINT:PulseMs>"}},
		"n": {"$Field": "<PAYLOAD:Count>", "$IfAbsent": {"Default": 4}}}})");
	//the field's default comes before the point's field of the part's name
	auto event = des.First(R"({"code": "PULSE_ON"})", key);
	REQUIRE(event);
	auto crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.onTimeMS == 300);
	CHECK(crob.count == 4);
	event = des.First(R"({"code": "PULSE_ON", "ms": 50, "n": 2})", key);
	crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.onTimeMS == 50);
	CHECK(crob.count == 2);
	//Error
	DeserialiserHarness strict(R"({"Type": "JSON", "Item": {"code": {"$Field": "<PAYLOAD:Code>", "$IfAbsent": "Error"}}})");
	CHECK(strict.First(R"({"code": "PULSE_ON"})", key));
	CHECK_THROWS_WITH(strict.Deserialise(R"({})", key), Catch::Contains("isn't in the message"));
}

TEST_CASE(SUITE("JSON reading: quality starts online, and the flags that are there change it"))
{
	KeyContext key;
	key.Hint = PointIdentity{EventType::Analog, 1, std::nullopt, nullptr};
	DeserialiserHarness des(R"({"Type": "JSON", "Item": {"v": "<PAYLOAD>", "online": "<QUALITY:ONLINE>", "lost": "<QUALITY:COMM_LOST>", "forced": "<QUALITY:LOCAL_FORCED>"}})");
	auto event = des.First(R"({"v": 1})", key);
	REQUIRE(event);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	event = des.First(R"({"v": 1, "lost": true})", key);
	CHECK(event->GetQuality() == (QualityFlags::ONLINE | QualityFlags::COMM_LOST));
	event = des.First(R"({"v": 1, "online": false, "lost": true, "forced": true})", key);
	CHECK(event->GetQuality() == (QualityFlags::COMM_LOST | QualityFlags::LOCAL_FORCED));
	event = des.First(R"({"v": 1, "online": false})", key);
	CHECK(event->GetQuality() == QualityFlags::NONE);
	//and the whole quality, with the flags changing it
	DeserialiserHarness whole(R"({"Type": "JSON", "Item": {"q": "<QUALITY>", "rs": "<QUALITY:RESTART>"}})");
	event = whole.First(R"({"q": "|COMM_LOST|", "rs": true})", key);
	CHECK(event->GetQuality() == (QualityFlags::COMM_LOST | QualityFlags::RESTART));
	event = whole.First(R"({"q": 5})", key);
	CHECK(event->GetQuality() == (QualityFlags::ONLINE | QualityFlags::COMM_LOST));
}

TEST_CASE(SUITE("JSON reading: envelopes"))
{
	const std::string def = R"({"Type": "JSON", "RequiredParams": ["Site"], "Envelope": {"site": "<PARAM:Site>", "sent": "<NOW>", "seq": "<DYN:seq>", "points": "<ITEMS>"},
		"Item": {"i": "<INDEX>", "type": "<EVENTTYPE>", "t": "<TIMESTAMP>", "v": "<PAYLOAD>", "d": "<DYN:d>"}})";
	DeserialiserHarness des(def, TranslationConfig(), {
		{"Site", Value(std::string("S1"))}
	});
	const std::string good = R"({"site": "S1", "sent": 5000, "seq": 17, "points": [{"i": 1, "type": "Analog", "v": 1.5, "d": "a", "t": 100}, {"i": 2, "type": "Binary", "v": true, "d": "b"}]})";

	des.Deserialise(good);
	REQUIRE(des.Errors.empty());
	REQUIRE(des.Out.size() == 1);
	const auto& out = des.Out[0];
	REQUIRE(out.Items.size() == 2);
	CHECK(out.Items[0].Event->GetIndex() == 1);
	CHECK(out.Items[0].Event->GetPayload<EventType::Analog>() == 1.5);
	CHECK(out.Items[0].Event->GetTimestamp() == 100);
	CHECK(out.Items[1].Event->GetEventType() == EventType::Binary);
	//the envelope's <NOW> is the time of the items that have none
	CHECK(out.Items[1].Event->GetTimestamp() == 5000);
	//the <DYN:> values go to the port: an envelope's, and each item's
	REQUIRE(out.Envelope.size() == 1);
	CHECK(out.Envelope[0].first == "seq");
	CHECK(out.Envelope[0].second == Value(int64_t(17)));
	REQUIRE(out.Items[0].Dynamic.size() == 1);
	CHECK(out.Items[0].Dynamic[0].first == "d");
	CHECK(out.Items[0].Dynamic[0].second == Value(std::string("a")));

	//a parameter has to be what the codec has, like a literal
	CHECK_THROWS_WITH(des.Deserialise(R"({"site": "S2", "sent": 5000, "seq": 17, "points": []})"), Catch::Contains("<PARAM:Site>"));
	//no items at all is an error. No items member is too.
	CHECK_THROWS(des.Deserialise(R"({"site": "S1", "sent": 5000, "seq": 17, "points": []})"));
	CHECK_THROWS(des.Deserialise(R"({"site": "S1", "sent": 5000, "seq": 17})"));
	//one bad item fails the message
	CHECK_THROWS(des.Deserialise(R"({"site": "S1", "points": [{"i": 1, "type": "Analog", "v": 1.5}, {"i": 2, "type": "Nonsense"}]})"));
}

TEST_CASE(SUITE("JSON reading: a variant whose envelope has no <ITEMS> is a message of its own"))
{
	const std::string def = R"({"Type": "JSON", "Envelope": {"seq": "<DYN:seq>", "points": "<ITEMS>"}, "Item": {"i": "<INDEX>", "type": "<EVENTTYPE>", "v": "<PAYLOAD>"},
		"Variants": {"bye": {"Envelope": {"bye": true, "id": "<DYN:id>"}}}})";
	DeserialiserHarness des(def, TranslationConfig());

	//no events, only what the envelope has
	des.Deserialise(R"({"bye": true, "id": 7})", KeyContext(), "bye");
	REQUIRE(des.Errors.empty());
	REQUIRE(des.Out.size() == 1);
	CHECK(des.Out[0].Items.empty());
	REQUIRE(des.Out[0].Envelope.size() == 1);
	CHECK(des.Out[0].Envelope[0].first == "id");
	CHECK(des.Out[0].Envelope[0].second == Value(int64_t(7)));

	//it still has to match
	CHECK_THROWS(des.Deserialise(R"({"bye": false, "id": 7})", KeyContext(), "bye"));
	//and the layout that has <ITEMS> still wants events
	CHECK_THROWS(des.Deserialise(R"({"seq": 1, "points": []})"));
}

TEST_CASE(SUITE("JSON reading: $Switch is decided once the point is known"))
{
	const std::string def = R"({"Type": "JSON", "Item": {"id": "<POINT:Id>", "v": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": {"a": "<PAYLOAD>"}, "Binary": {"b": "<PAYLOAD>"}}}}})";
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["x"] = ParseJSON(def);
	s.DefaultPayloadCodec = "x";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Id": "an"}], "Binary": [{"Index": 2, "Id": "bi"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	auto get = [&](const std::string& msg){ return engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size()); };

	auto event = get(R"({"id": "an", "v": {"a": 2.5}})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetPayload<EventType::Analog>() == 2.5);
	event = get(R"({"id": "bi", "v": {"b": true}})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Binary);
	CHECK(event->GetPayload<EventType::Binary>());
	//the case for the other type isn't looked at
	event = get(R"({"id": "an", "v": {"b": true, "a": 3}})");
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 3.0);

	//if nothing says the point, a switch can't be decided
	DeserialiserHarness des(def);
	CHECK_THROWS_WITH(des.Deserialise(R"({"id": "an", "v": {"a": 2.5}})"), Catch::Contains("$Switch"));
	//unless the message says the type itself
	DeserialiserHarness typed(R"({"Type": "JSON", "Item": {"i": "<INDEX>", "t": "<EVENTTYPE>", "v": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": {"a": "<PAYLOAD>"}, "Binary": {"b": "<PAYLOAD>"}}}}})");
	event = typed.First(R"({"i": 1, "t": "Binary", "v": {"b": true}})");
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Binary>());
}

TEST_CASE(SUITE("JSON reading: a field as a key reads the first entry"))
{
	DeserialiserHarness des(JsonCodec(R"({"<INDEX>": "<PAYLOAD>", "t": "<EVENTTYPE>"})"));
	auto event = des.First(R"({"7": 230.5, "t": "Analog"})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 7);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
}

/*********************************************************************/
/*  CBOR                                                             */
/*********************************************************************/

TEST_CASE(SUITE("CBOR output is definite length, with the shortest floats"))
{
	const std::string compact = CborCodec(R"(["<TIMESTAMP>", "<EVENTTYPE>", "<INDEX>", "<QUALITY>", "<PAYLOAD>"])",
		R"("Fields": [{"$Field": "<EVENTTYPE>", "$As": "Integer"}, {"$Field": "<QUALITY>", "$As": "Integer"}])");
	//85                           array of 5
	//1b 0000018bcfe5687b          uint64 1700000000123
	//03 07 01                     type, index, quality
	//fa 43668000                230.5 as a float32
	CHECK(HexOf(compact, MakeAnalog(7, 230.5)) == "851b0000018bcfe5687b030701fa43668000");
	//a float32 when that's exact, a double when it isn't
	CHECK(HexOf(compact, MakeAnalog(7, 1.0)) == "851b0000018bcfe5687b030701fa3f800000");
	CHECK(HexOf(compact, MakeAnalog(7, 0.1)) == "851b0000018bcfe5687b030701fb3fb999999999999a");
	//a float32 when that's exact (70000 is), a double when it isn't
	CHECK(HexOf(compact, MakeAnalog(7, 70000.0)) == "851b0000018bcfe5687b030701fa4788b800");
	CHECK(HexOf(compact, MakeAnalog(7, 65504.0)) == "851b0000018bcfe5687b030701fa477fe000");
	CHECK(HexOf(compact, MakeAnalog(7, -5.25)) == "851b0000018bcfe5687b030701fac0a80000");
	CHECK(HexOf(compact, MakeAnalog(7, 0.0)) == "851b0000018bcfe5687b030701fa00000000");
	CHECK(HexOf(compact, MakeAnalog(7, std::nan(""))) == "851b0000018bcfe5687b030701fb7ff8000000000000");
	CHECK(HexOf(compact, MakeAnalog(7, std::numeric_limits<double>::infinity())) == "851b0000018bcfe5687b030701fa7f800000");
	CHECK(HexOf(compact, MakeAnalog(7, -std::numeric_limits<double>::infinity())) == "851b0000018bcfe5687b030701faff800000");
	//a size can be forced
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])", R"("Fields": [{"$Field": "<PAYLOAD>", "$As": "Float32"}])"), MakeAnalog(7, 1.0)) == "81fa3f800000");
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])", R"("Fields": [{"$Field": "<PAYLOAD>", "$As": "Float64"}])"), MakeAnalog(7, 1.0)) == "81fa3f800000");

	//a binary is a boolean, a counter an unsigned integer
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])"), MakeBinary(1, true)) == "81f5");
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])"), MakeBinary(1, false)) == "81f4");
	auto counter = std::make_shared<EventInfo>(EventType::Counter, 1, "", QualityFlags::ONLINE, TS);
	counter->SetPayload<EventType::Counter>(70000);
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])"), counter) == "811a00011170");
	//octet strings are byte strings
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])"), MakeOctets(1, "ab")) == "814261" "62");
	//text
	CHECK(HexOf(CborCodec(R"(["<EVENTTYPE>", "<SOURCEPORT>"])"), MakeAnalog(1, 1)) == "826" "6416e616c6f67" "67537263506f7274");
}

TEST_CASE(SUITE("CBOR integers"))
{
	auto ao = [](int32_t v)
		    {
			    auto e = std::make_shared<EventInfo>(EventType::AnalogOutputInt32, 1, "", QualityFlags::ONLINE, TS);
			    e->SetPayload<EventType::AnalogOutputInt32>(AO32(v, CommandStatus::SUCCESS));
			    return e;
		    };
	const auto codec = CborCodec(R"(["<PAYLOAD:Value>"])");
	CHECK(HexOf(codec, ao(0)) == "8100");
	CHECK(HexOf(codec, ao(23)) == "8117");
	CHECK(HexOf(codec, ao(24)) == "811818");
	CHECK(HexOf(codec, ao(255)) == "8118ff");
	CHECK(HexOf(codec, ao(256)) == "81190100");
	CHECK(HexOf(codec, ao(-1)) == "8120");
	CHECK(HexOf(codec, ao(-24)) == "8137");
	CHECK(HexOf(codec, ao(-25)) == "813818");
	CHECK(HexOf(codec, ao(-1000)) == "8139" "03e7");
	CHECK(HexOf(codec, ao(std::numeric_limits<int32_t>::min())) == "813a7fffffff");
	CHECK(HexOf(codec, ao(std::numeric_limits<int32_t>::max())) == "811a7fffffff");
}

TEST_CASE(SUITE("CBOR maps: any field can be a key"))
{
	//a key is text, whatever the field is
	CHECK(HexOf(CborCodec(R"({"<INDEX>": "<PAYLOAD>"})"), MakeBinary(7, true)) == "a16137f5");
	CHECK(HexOf(CborCodec(R"({"a": "<INDEX>", "b": true})"), MakeBinary(7, true)) == "a2616107616" "2f5");
	CHECK(HexOf(CborCodec(R"({"<EVENTTYPE>": 1})"), MakeBinary(7, true)) == "a166" "42696e617279" "01");
	//the layout is written in alphabetical order of the member names
	CHECK(HexOf(CborCodec(R"({"z": 1, "a": 2})"), MakeBinary(7, true)) == "a2616102617a01");
	//nested, with an empty map and array
	CHECK(HexOf(CborCodec(R"({"a": {"b": []}, "c": {}})"), MakeBinary(7, true)) == "a2616" "1a1616280" "6" "1" "6" "3" "a0");
	CHECK(HexOf(CborCodec(R"(null)"), MakeBinary(7, true)) == "f6");
	//a composite payload is a map of its parts
	CHECK(HexOf(CborCodec(R"(["<PAYLOAD>"])"), MakeCROB(1, ControlCode::LATCH_ON)) ==
		"81" "a5" "64436f6465" "684c415443485f4f4e" /*Code: LATCH_ON*/ "65436f756e74" "01" /*Count: 1*/
		"684f6e54696d654d73" "1864" /*OnTimeMs: 100*/ "694f666654696d654d73" "1864" /*OffTimeMs: 100*/ "665374617475" "73" "67" "53554343455353" /*Status: SUCCESS*/);
}

TEST_CASE(SUITE("CBOR reading"))
{
	DeserialiserHarness des(CborCodec(R"({"i": "<INDEX>", "t": "<EVENTTYPE>", "v": "<PAYLOAD>"})"));
	//a2 61 69 04 61 74 66 416e616c6f67 61 76 f9 5b34   (the members in any order, here with an extra one at the front)
	auto event = des.First(Str(FromHex("a4" "61" "7a" "f5" "6169" "04" "6174" "66" "416e616c6f67" "6176" "f95b34")));
	REQUIRE(event);
	CHECK(event->GetIndex() == 4);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
	//float32 and float64 are read too
	event = des.First(Str(FromHex("a3" "6169" "04" "6174" "66" "416e616c6f67" "6176" "fa43668000")));
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
	event = des.First(Str(FromHex("a3" "6169" "04" "6174" "66" "416e616c6f67" "6176" "fb3fb999999999999a")));
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 0.1);
	//indefinite length is read too (bf ... ff)
	event = des.First(Str(FromHex("bf" "6169" "04" "6174" "66" "416e616c6f67" "6176" "f93c00" "ff")));
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 1.0);
	//and a tag is ignored
	event = des.First(Str(FromHex("a3" "6169" "04" "6174" "66" "416e616c6f67" "6176" "c1" "f93c00")));
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::Analog>() == 1.0);
	//negative integers
	DeserialiserHarness neg(CborCodec(R"({"i": "<INDEX>", "v": "<PAYLOAD>"})"));
	KeyContext key;
	key.Hint = PointIdentity{EventType::AnalogOutputInt32, 1, std::nullopt, nullptr};
	DeserialiserHarness aos(CborCodec(R"({"v": "<PAYLOAD:Value>"})"));
	event = aos.First(Str(FromHex("a1" "6176" "39" "03e7")), key);
	REQUIRE(event);
	CHECK(event->GetPayload<EventType::AnalogOutputInt32>().first == -1000);

	//errors: truncated, trailing, not what the layout says
	CHECK_THROWS(des.Deserialise(Str(FromHex("a3" "6169" "04"))));
	CHECK_THROWS(des.Deserialise(Str(FromHex("a1" "6169" "04" "00"))));
	CHECK_THROWS(des.Deserialise(Str(FromHex("81" "00"))));
	CHECK_THROWS(des.Deserialise(Str(FromHex(""))));
	CHECK_THROWS(des.Deserialise(Str(FromHex("a1" "6169" "5f"))));
	CHECK_THROWS(des.Deserialise(Str(FromHex("ff"))));
	CHECK_THROWS(des.Deserialise(Str(FromHex("a1" "81" "00" "00")))); //a map key that isn't a simple value
	//nested too deeply
	CHECK_THROWS(des.Deserialise(std::string(100, '\x81') + std::string(1, '\x00')));
	//a huge length that the message doesn't have
	CHECK_THROWS(des.Deserialise(Str(FromHex("9b" "ffffffffffffffff"))));
}

TEST_CASE(SUITE("CBOR reading: a field as a key, and positional arrays"))
{
	DeserialiserHarness keyed(CborCodec(R"({"<INDEX>": "<PAYLOAD>", "t": "<EVENTTYPE>"})"));
	//a2 61 37 f5 61 74 66 Binary
	auto event = keyed.First(Str(FromHex("a2" "6137" "f5" "6174" "66" "42696e617279")));
	REQUIRE(event);
	CHECK(event->GetIndex() == 7);
	CHECK(event->GetPayload<EventType::Binary>());

	DeserialiserHarness positional(CborCodec(R"(["<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"])"));
	event = positional.First(Str(FromHex("83" "66" "416e616c6f67" "09" "f93c00")));
	REQUIRE(event);
	CHECK(event->GetIndex() == 9);
	CHECK(event->GetPayload<EventType::Analog>() == 1.0);
	//a positional layout, with something missing at the end: it's absent
	event = positional.First(Str(FromHex("82" "66" "416e616c6f67" "09")));
	REQUIRE(event);
	CHECK_FALSE(event->HasPayload());
}

TEST_CASE(SUITE("CBOR round trip of every payload type"))
{
	SerialiserHarness ser(R"({"Type": "CBOR"})");
	DeserialiserHarness des(R"({"Type": "CBOR"})");
	auto trip = [&](const std::shared_ptr<EventInfo>& event)
			{
				CAPTURE(ToString(event->GetEventType()));
				auto bytes = ser.SerialiseBytes(event);
				std::shared_ptr<EventInfo> got;
				try
				{
					got = des.Deserialise(Str(bytes)).front();
				}
				catch(const std::exception& e)
				{
					FAIL(e.what());
				}
				CheckSameEvent(got, event);
			};
	trip(MakeAnalog(21, -5.25));
	trip(MakeBinary(3, true));
	trip(MakeOctets(3, "bytes\x01\xff"));
	trip(MakeCROB(4, ControlCode::PULSE_ON, 3, 1500, 250));

	auto make = [](auto et, auto payload)
			{
				auto event = std::make_shared<EventInfo>(et.value, 3, "SrcPort", QualityFlags::ONLINE, TS);
				event->template SetPayload<et.value>(std::move(payload));
				return event;
			};
	for(int16_t v : {int16_t(0), int16_t(1), int16_t(-1), std::numeric_limits<int16_t>::max(), std::numeric_limits<int16_t>::min()})
		trip(make(std::integral_constant<EventType,EventType::AnalogOutputInt16>{}, AO16{v, CommandStatus::SUCCESS}));
	for(int32_t v : {int32_t(0), int32_t(1), int32_t(-1), std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::min()})
		trip(make(std::integral_constant<EventType,EventType::AnalogOutputInt32>{}, AO32{v, CommandStatus::SUCCESS}));
	trip(make(std::integral_constant<EventType,EventType::AnalogOutputFloat32>{}, AOF{1.5f, CommandStatus::TIMEOUT}));
	trip(make(std::integral_constant<EventType,EventType::AnalogOutputDouble64>{}, AOD{-2.25, CommandStatus::BLOCKED}));
	trip(make(std::integral_constant<EventType,EventType::DoubleBitBinary>{}, DBB{true, false}));
	trip(make(std::integral_constant<EventType,EventType::TimeAndInterval>{}, TAI{TS, 5, 2}));
	trip(make(std::integral_constant<EventType,EventType::SecurityStat>{}, SS{3, 400000}));
	for(int64_t v : {int64_t(0), int64_t(5000), int64_t(-5000)})
		trip(make(std::integral_constant<EventType,EventType::TimeSync>{}, AbsTime_n_SysOffs{TS, v}));
	trip(make(std::integral_constant<EventType,EventType::Counter>{}, uint32_t(4000000000u)));
	trip(make(std::integral_constant<EventType,EventType::BinaryCommandEvent>{}, CommandStatus::NOT_AUTHORIZED));
	trip(make(std::integral_constant<EventType,EventType::AnalogQuality>{}, QualityFlags::ONLINE | QualityFlags::RESTART));
	trip(make(std::integral_constant<EventType,EventType::ConnectState>{}, ConnectState::CONNECTED));
	trip(make(std::integral_constant<EventType,EventType::AnalogOutputStatus>{}, 3.5));
}

TEST_CASE(SUITE("the same layout, read and written, in both formats"))
{
	for(const char* type : {"JSON", "CBOR"})
	{
		CAPTURE(type);
		const std::string def = std::string(R"({"Type": ")") + type + R"(", "Item": {"i": "<INDEX>", "t": "<EVENTTYPE>", "ts": "<TIMESTAMP>", "q": "<QUALITY>", "v": "<PAYLOAD>", "s": "<SOURCEPORT>"}})";
		SerialiserHarness ser(def);
		DeserialiserHarness des(def);
		auto event = MakeAnalog(12, 99.75, "Port9", 1700000001234);
		event->SetQuality(QualityFlags::ONLINE | QualityFlags::LOCAL_FORCED);
		auto bytes = ser.SerialiseBytes(event);
		CheckSameEvent(des.First(Str(bytes)), event);
	}
}
