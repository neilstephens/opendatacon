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
 * TranslationTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * TranslationTests.cpp
 *
 *  The Template codec, the settings and point map, and the engine: points, keys, channels and (de)serialiser lookup.
 */

#include "../TranslationTestHelpers.h"
#include <opendatacon/TranslationEngine.h>
#include <catch.hpp>
#include <limits>
#include <string>

using namespace odc;
using namespace odctest;

#define SUITE(name) "TranslationTestSuite - " name

namespace
{
Json::Value Tmpl(const std::string& tmpl, const std::string& fields = "[]")
{
	Json::Value def(Json::objectValue);
	def["Type"] = "Template";
	def["Template"] = tmpl;
	def["Fields"] = ParseJSON(fields);
	return def;
}

Json::Value KeyTmpl(const std::string& tmpl)
{
	return Tmpl(tmpl);
}

const char* datetime_field = R"([{"$Alias" : "DT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"}])";
}

TEST_CASE(SUITE("Template datetime options round trip"))
{
	const auto def = R"({"Type" : "Template", "Template" : "<DT>",
		"DateTimeOptions" : {"Zone" : "America/New_York", "Format" : "%FT%T%Ez"},
		"Fields" : [{"$Alias" : "DT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"}]})";
	SerialiserHarness ser(def);
	DeserialiserHarness des(def);

	auto event = MakeAnalog(7, 123.5, "SrcPort", 1705320000123);
	auto text = ser.Serialise(event);
	CHECK(text == "2024-01-15T07:00:00.123-05:00");

	KeyContext key;
	key.Hint = PointIdentity{EventType::Analog, 7, std::nullopt, nullptr};
	auto got = des.First(text, key);
	REQUIRE(got);
	CHECK(got->GetTimestamp() == 1705320000123);
}

TEST_CASE(SUITE("Template round trip"))
{
	auto def = ParseJSON("{}");
	def = *BuiltInCodec("builtin:default-template");
	std::ostringstream ss;
	ss << def;
	SerialiserHarness ser(ss.str());
	DeserialiserHarness des(ss.str());

	auto event = MakeAnalog(7, 123.5);
	auto text = ser.Serialise(event, "SenderA", {
		{"Name", "Point Seven"}
	});
	CHECK(text.find("\"Index\": 7") != std::string::npos);
	CHECK(text.find("Point Seven") != std::string::npos);
	CHECK(text.find("SenderA") != std::string::npos);
	//RFC 3339 in UTC, by default
	CHECK(text.find("\"DateTime\": \"2023-11-14T22:13:20.123+00:00\"") != std::string::npos);

	CheckSameEvent(des.First(text), event);
}

TEST_CASE(SUITE("Template deserialise of garbage reports an error"))
{
	DeserialiserHarness des(R"({"Type" : "Template", "Template" : "i=<INDEX>,t=<EVENTTYPE>,v=<PAYLOAD>"})");
	CHECK_THROWS(des.Deserialise("garbage"));
	CHECK_FALSE(des.Errors.empty());
	CHECK(des.Deserialise("i=7,t=Analog,v=1.5").size() == 1);
}

TEST_CASE(SUITE("Template static check"))
{
	auto check = [](const std::string& tmpl, SourceLookupMethod lookup)
			 {
				 return SerialiserHarness(R"({"Type" : "Template", "Template" : ")" + tmpl + R"("})").Ser->Analyse(lookup);
			 };
	CHECK(check("ai/<INDEX>/<EVENTTYPE>/<POINT:x>", SourceLookupMethod::None) == "");
	CHECK(check("<TIMESTAMP>", SourceLookupMethod::None) == "<TIMESTAMP>");
	CHECK(check("a<PAYLOAD>", SourceLookupMethod::None) == "<PAYLOAD>");
	CHECK(check("<PAYLOAD:Code>", SourceLookupMethod::None) == "<PAYLOAD:Code>");
	CHECK(check("<QUALITY:ONLINE>", SourceLookupMethod::None) == "<QUALITY:ONLINE>");
	CHECK(check("<DYN:seq>", SourceLookupMethod::None) == "<DYN:seq>");
	CHECK(check("<SENDERNAME>", SourceLookupMethod::None) == "<SENDERNAME>");
	CHECK(check("<SENDERNAME>", SourceLookupMethod::SenderName) == "");
	CHECK(check("<SOURCEPORT>", SourceLookupMethod::SenderName) == "<SOURCEPORT>");
	CHECK(check("<SOURCEPORT>", SourceLookupMethod::SourcePort) == "");
	//a parameter doesn't change from message to message
	CHECK(SerialiserHarness(R"({"Type" : "Template", "Template" : "<PARAM:Site>/<INDEX>"})", TranslationConfig(), {
		{"Site", Value(std::string("S1"))}
	}).Ser->Analyse(SourceLookupMethod::None) == "");
	//an alias is what it's an alias of
	CHECK(SerialiserHarness(R"({"Type" : "Template", "Template" : "<DT>", "Fields" : [{"$Alias" : "DT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"}]})").Ser->Analyse(SourceLookupMethod::None) == "<TIMESTAMP>");
}

TEST_CASE(SUITE("Template deserialise with key hint"))
{
	//the template doesn't say which point it is, so the key has to
	DeserialiserHarness des(R"({"Type" : "Template", "Template" : "val=<PAYLOAD>"})");
	std::string payload = "val=99.5";

	KeyContext ctx;
	ctx.Hint = PointIdentity{EventType::Analog, 12, std::string("PortX"), nullptr};
	auto event = des.First(payload, ctx);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 12);
	CHECK(event->GetSourcePort() == "PortX");
	CHECK(event->GetPayload<EventType::Analog>() == 99.5);

	//without the hint it can't work
	CHECK(des.First(payload) == nullptr);
}

TEST_CASE(SUITE("Template deserialise - key wins over payload"))
{
	DeserialiserHarness des(R"({"Type" : "Template", "Template" : "t=<EVENTTYPE>,i=<INDEX>,v=<PAYLOAD>"})");
	KeyContext ctx;
	ctx.Hint = PointIdentity{EventType::Analog, 8, std::nullopt, nullptr};
	auto event = des.First("t=Analog,i=3,v=1.5", ctx);
	REQUIRE(event);
	CHECK(event->GetIndex() == 8);
	CHECK(event->GetEventType() == EventType::Analog);
	event = des.First("t=Binary,i=3,v=1", ctx);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog); //key wins, even over the payload's type
	CHECK(event->GetIndex() == 8);
}

TEST_CASE(SUITE("Settings parsing"))
{
	TranslationSettings s;
	CHECK(s.ClashDetection == KeyClashDetection::Warn);
	CHECK(s.DefaultPayloadCodec.isNull());
	CHECK(s.Config.DateTime.zone.empty());

	ParseTranslationSettings(ParseJSON(R"({
		"Codecs": {"a": {"Type": "Template", "Template": "<INDEX>"}},
		"DefaultPayloadCodec": "a",
		"DefaultKeyCodec": {"Type": "Literal", "Value": "mykey"},
		"KeyClashDetection": "STRICT",
		"PointTranslationSource": "SenderName",
		"OctetStringFormat": "Hex",
		"RegexEscapeTemplates": false,
		"OnRangeError": "Clamp",
		"PointIdentities": [["Alias"], ["Name"]]
	})"), s);
	CHECK(s.Codecs.count("a") == 1);
	CHECK(s.DefaultPayloadCodec.asString() == "a");
	CHECK(s.DefaultKeyCodec["Value"].asString() == "mykey");
	CHECK(s.ClashDetection == KeyClashDetection::Strict);
	CHECK(s.PointTranslationSource == SourceLookupMethod::SenderName);
	CHECK(s.Config.OctetStringFormat == DataToStringMethod::Hex);
	CHECK_FALSE(s.Config.RegexEscapeTemplates);
	CHECK(s.Config.RangeErrorPolicy == OnRangeError::Clamp);
	CHECK(s.Config.PointIdentities == std::vector<std::vector<std::string>>{
		{"Alias"}, {"Name"}
	});

	//layers add to the codecs: a definition replaces one of the same name
	ParseTranslationSettings(ParseJSON(R"({"Codecs": {"b": {"Type": "Template", "Template": "b"}, "a": {"Type": "Template", "Template": "<TIMESTAMP>"}}})"), s);
	CHECK(s.Codecs.size() == 2);
	CHECK(s.Codecs.at("a")["Template"].asString() == "<TIMESTAMP>");

	ParseTranslationSettings(ParseJSON(R"({
		"DateTimeOptions": {
			"Zone": "+05:45",
			"Format": "%FT%T%Ez",
			"Ambiguous": "latest"
		}
	})"), s);
	const auto datetime_options = s.Config.DateTime;
	CHECK(datetime_options.zone == "+05:45");
	CHECK(datetime_options.format == "%FT%T%Ez");
	CHECK(datetime_options.style == DateTimeFormatStyle::Chrono);
	CHECK(datetime_options.ambiguous == AmbiguousTimePolicy::Latest);
	CHECK(since_epoch_to_datetime(1784118896123,datetime_options) == "2026-07-15T18:19:56.123+05:45");

	//config errors
	CHECK_THROWS(ParseTranslationSettings(ParseJSON(R"({"Codecs": {"x": {"Template": "no type"}}})"), s));
	CHECK_THROWS(ParseTranslationSettings(ParseJSON(R"({"Codecs": {"builtin:x": {"Type": "Template", "Template": "a"}}})"), s));
	CHECK_THROWS(ParseTranslationSettings(ParseJSON(R"({"Codecs": [1]})"), s));
	//the legacy style, and the legacy way of writing milliseconds, aren't used in translation
	CHECK_THROWS_WITH(ParseTranslationSettings(ParseJSON(R"({"DateTimeOptions": {"Style": "legacy"}})"), s), Catch::Contains("legacy"));
	CHECK_THROWS_WITH(ParseTranslationSettings(ParseJSON(R"({"DateTimeOptions": {"Format": "%S.%e"}})"), s), Catch::Contains("%S"));
}

TEST_CASE(SUITE("Point map parsing"))
{
	auto ptm = ParsePTM(R"({
		"Analog": [
			{"Index": 1, "Topic": "t1", "PayloadCodec": "p", "KeyCodec": {"Type": "Literal", "Value": "k1"}, "Colour": "red"},
			{"Range": {"Start": 10, "Stop": 14, "Increment": 2}, "Source": "S", "KeyCodec": "k"}
		],
		"Binary": [ {"Index": 3} ],
		"Nonsense": [ {"Index": 1} ],
		"Counter": [ {"Foo": 1} ]
	})", [&](const std::string& member, const Json::Value& entry, PointTranslationEntry& pte)
		{
			if(member != "Topic")
				return false;
			pte.Channel = entry[member].asString();
			return true;
		});

	REQUIRE(ptm.size() == 5);
	const auto& p1 = ptm.at({"",1,EventType::Analog});
	CHECK(p1.Channel == "t1");
	CHECK(p1.PayloadCodec.asString() == "p");
	CHECK(p1.KeyCodec["Value"].asString() == "k1");
	CHECK(p1.ExtraFields.at("Colour") == "red");
	CHECK(p1.ExtraFields.size() == 1);

	for(size_t i : {10,12,14})
		CHECK(ptm.at({"S",i,EventType::Analog}).KeyCodec.asString() == "k");
	CHECK(ptm.count({"S",11,EventType::Analog}) == 0);

	const auto& b = ptm.at({"",3,EventType::Binary});
	CHECK(b.PayloadCodec.isNull());

	//the members that this redesign retired aren't special: they're extra fields
	auto retired = ParsePTM(R"({"Analog": [{"Index": 1, "Template": "x", "Key": "k"}]})");
	CHECK(retired.at({"",1,EventType::Analog}).ExtraFields.at("Template") == "x");
	CHECK(retired.at({"",1,EventType::Analog}).PayloadCodec.isNull());
}

TEST_CASE(SUITE("Point map parsing - overrides"))
{
	auto base = ParsePTM(R"({"Analog": [{"Index": 1, "PayloadCodec": "base"}, {"Index": 2, "PayloadCodec": "base2"}]})");

	auto overridden = base;
	ParsePointTranslationMap(ParseJSON(R"({"Analog": [{"Index": 1, "PayloadCodec": "over"}, {"Index": 9, "PayloadCodec": "new"}]})"), overridden, true, false, "opendatacon");
	CHECK(overridden.size() == 2);
	CHECK(overridden.at({"",1,EventType::Analog}).PayloadCodec.asString() == "over");
	CHECK(overridden.at({"",1,EventType::Analog}).override);
	CHECK_FALSE(overridden.at({"",2,EventType::Analog}).override);

	overridden = base;
	ParsePointTranslationMap(ParseJSON(R"({"Analog": [{"Index": 9, "PayloadCodec": "new"}]})"), overridden, true, true, "opendatacon");
	CHECK(overridden.size() == 3);
}

TEST_CASE(SUITE("Engine - forward mapping"))
{
	TranslationSettings s;
	s.DefaultChannel = "defchan";
	s.Codecs["default"] = Tmpl("d:<INDEX>=<PAYLOAD>");
	s.Codecs["point"] = Tmpl("p:<INDEX>=<PAYLOAD>");
	s.DefaultPayloadCodec = "default";
	s.DefaultKeyCodec = ParseJSON(R"({"Type": "Literal", "Value": "defkey"})");
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 5, "Channel": "x", "PayloadCodec": "point", "KeyCodec": {"Type": "Literal", "Value": "pointkey"}}]})",
		[](const std::string& m, const Json::Value& e, PointTranslationEntry& pte){ if(m=="Channel"){pte.Channel=e[m].asString(); return true;} return false; });

	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);

	auto mapped = MakeAnalog(5, 1.5);
	CHECK(engine.IsMapped(mapped, ""));
	auto msg = engine.Serialise(mapped, "sender");
	CHECK(msg.Channel == "x");
	CHECK(Str(msg.Key) == "pointkey");
	CHECK(Str(msg.Value) == "p:5=1.5");

	auto unmapped = MakeAnalog(6, 2.5);
	CHECK_FALSE(engine.IsMapped(unmapped, ""));
	msg = engine.Serialise(unmapped, "sender");
	CHECK(msg.Channel == "defchan");
	CHECK(Str(msg.Key) == "defkey");
	CHECK(Str(msg.Value) == "d:6=2.5");
}

TEST_CASE(SUITE("Engine - default codecs"))
{
	//no codec set: the default template, and an empty key
	TranslationSettings s;
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
	auto msg = engine.Serialise(MakeAnalog(1, 1.5), "");
	CHECK(msg.Key.empty());
	CHECK(Str(msg.Value).find("\"Index\": 1,") != std::string::npos);
}

TEST_CASE(SUITE("Engine - codec references"))
{
	TranslationSettings s;
	s.Codecs["site"] = ParseJSON(R"({"Type": "Template", "Template": "<PARAM:Site>:<INDEX>", "RequiredParams": ["Site"]})");
	s.Codecs["withdefault"] = ParseJSON(R"({"Type": "Template", "Template": "<PARAM:Site>:<INDEX>", "Params": {"Site": "DEF"}})");

	SECTION("a name, with the parameters from the reference")
	{
		s.DefaultPayloadCodec = ParseJSON(R"({"Codec": "site", "Params": {"Site": "S1"}})");
		TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
		CHECK(Str(engine.Serialise(MakeAnalog(4, 1), "").Value) == "S1:4");
	}
	SECTION("a parameter that's required, and wasn't given")
	{
		s.DefaultPayloadCodec = "site";
		CHECK_THROWS_WITH(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward), Catch::Contains("Site"));
	}
	SECTION("the reference overrides the definition's default")
	{
		s.DefaultPayloadCodec = "withdefault";
		TestEngine def(s, {}, TranslationEngine::Direction::Forward);
		CHECK(Str(def.Serialise(MakeAnalog(4, 1), "").Value) == "DEF:4");
		s.DefaultPayloadCodec = ParseJSON(R"({"Codec": "withdefault", "Params": {"Site": "OVER"}})");
		TestEngine over(s, {}, TranslationEngine::Direction::Forward);
		CHECK(Str(over.Serialise(MakeAnalog(4, 1), "").Value) == "OVER:4");
	}
	SECTION("parameters from the port")
	{
		s.DefaultPayloadCodec = "site";
		s.PortParams["Site"] = std::string("PORT");
		TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
		CHECK(Str(engine.Serialise(MakeAnalog(4, 1), "").Value) == "PORT:4");

		//a name that the port and the config both give is an error
		s.DefaultPayloadCodec = ParseJSON(R"({"Codec": "site", "Params": {"Site": "CONFIG"}})");
		CHECK_THROWS_WITH(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward), Catch::Contains("port"));
	}
	SECTION("an inline definition")
	{
		s.DefaultPayloadCodec = ParseJSON(R"({"Type": "Template", "Template": "inline <INDEX>"})");
		TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
		CHECK(Str(engine.Serialise(MakeAnalog(4, 1), "").Value) == "inline 4");
	}
	SECTION("a codec that doesn't exist, and a reference that makes no sense")
	{
		s.DefaultPayloadCodec = "nothing";
		CHECK_THROWS_WITH(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward), Catch::Contains("nothing"));
		s.DefaultPayloadCodec = 5;
		CHECK_THROWS(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward));
	}
	SECTION("a codec of a type that doesn't exist")
	{
		s.DefaultPayloadCodec = ParseJSON(R"({"Type": "Fax"})");
		CHECK_THROWS_WITH(TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward), Catch::Contains("Fax"));
	}
	SECTION("the built in codecs")
	{
		s.DefaultPayloadCodec = "builtin:default-cbor";
		TestEngine cbor(s, {}, TranslationEngine::Direction::Forward);
		CHECK((Hex(cbor.Serialise(MakeAnalog(4, 1), "").Value)).substr(0, 2) == "aa"); //a map of 10 members (the default layout has 11, but the point has no Name for the Description)
	}
}

TEST_CASE(SUITE("Engine - point lookup source"))
{
	TranslationSettings s;
	s.Codecs["default"] = Tmpl("default");
	s.Codecs["fromA"] = Tmpl("from A");
	s.DefaultPayloadCodec = "default";
	s.PointTranslationSource = SourceLookupMethod::SenderName;
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Source": "A", "PayloadCodec": "fromA"}]})");
	{
		TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
		auto event = MakeAnalog(1, 1);
		CHECK(engine.IsMapped(event, "A"));
		CHECK_FALSE(engine.IsMapped(event, "B"));
		CHECK(Str(engine.Serialise(event, "A").Value) == "from A");
		CHECK(Str(engine.Serialise(event, "B").Value) == "default");
	}
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
	CHECK(engine.IsMapped(MakeAnalog(1, 1, "A"), "whatever"));
	CHECK_FALSE(engine.IsMapped(MakeAnalog(1, 1, "B"), "A"));
}

TEST_CASE(SUITE("Engine - channels"))
{
	TranslationSettings s;
	s.DefaultChannel = "d";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Channel": "c1"}, {"Index": 2, "Channel": "c2"}, {"Index": 3}]})",
		[](const std::string& m, const Json::Value& e, PointTranslationEntry& pte){ if(m=="Channel"){pte.Channel=e[m].asString(); return true;} return false; });
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);
	CHECK(engine.Channels() == std::set<std::string>{"d","c1","c2"});
}

TEST_CASE(SUITE("Engine - static key template, reverse lookup with hint"))
{
	TranslationSettings s;
	s.DefaultChannel = "chan";
	s.Codecs["key"] = KeyTmpl("site/<EVENTTYPE>/<INDEX>/<POINT:Tag>");
	s.DefaultKeyCodec = "key";
	//the payload only carries the value, the key says which point it is
	s.Codecs["value"] = Tmpl("<PAYLOAD>");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Range": {"Start": 1, "Stop": 3}, "Tag": "t"}]})");

	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	auto msg = engine.Serialise(MakeAnalog(2, 77.25), "");
	CHECK(Str(msg.Key) == "site/Analog/2/t");
	CHECK(Str(msg.Value) == "77.25");

	bool matched = false;
	auto event = engine.Deserialise("chan", msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), &matched);
	CHECK(matched);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 2);
	CHECK(event->GetPayload<EventType::Analog>() == 77.25);

	//unknown key
	std::string other = "site/Analog/9/t";
	event = engine.Deserialise("chan", RawBytes(other), other.size(), msg.Value.data(), msg.Value.size(), &matched);
	CHECK_FALSE(matched);
	CHECK(event == nullptr);
	//right key, wrong channel
	event = engine.Deserialise("nochan", msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), &matched);
	CHECK_FALSE(matched);
}

TEST_CASE(SUITE("Engine - CBOR key"))
{
	TranslationSettings s;
	s.DefaultChannel = "chan";
	s.Codecs["value"] = ParseJSON(R"({"Type": "CBOR", "Item": ["<PAYLOAD>"]})");
	s.Codecs["key"] = ParseJSON(R"({"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>"], "Fields": [{"$Field": "<EVENTTYPE>", "$As": "Integer"}]})");
	s.DefaultPayloadCodec = "value";
	s.DefaultKeyCodec = "key";
	auto ptm = ParsePTM(R"({"Analog": [{"Range": {"Start": 1, "Stop": 3}}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	auto msg1 = engine.Serialise(MakeAnalog(1, 1.5), "");
	auto msg2 = engine.Serialise(MakeAnalog(2, 1.5), "");
	CHECK(msg1.Key != msg2.Key);
	CHECK(msg1.Key == engine.Serialise(MakeAnalog(1, 9.5, "other", 5), "").Key); //static
	CHECK(Hex(msg2.Key) == "820302");

	auto event = engine.Deserialise("chan", msg2.Key.data(), msg2.Key.size(), msg2.Value.data(), msg2.Value.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 2);
	CHECK(event->GetPayload<EventType::Analog>() == 1.5);
}

TEST_CASE(SUITE("Engine - non-static keys"))
{
	TranslationSettings s;
	s.Codecs["key"] = KeyTmpl("k/<INDEX>/<TIMESTAMP>");
	s.DefaultKeyCodec = "key";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1}]})");

	SECTION("WARN rejects")
	{
		s.ClashDetection = KeyClashDetection::Warn;
		CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
		CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Reverse));
	}
	SECTION("STRICT rejects")
	{
		s.ClashDetection = KeyClashDetection::Strict;
		CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
	}
	SECTION("DYNAMIC evaluates per event")
	{
		s.ClashDetection = KeyClashDetection::Dynamic;
		s.Codecs["value"] = Tmpl("<PAYLOAD>");
		s.DefaultPayloadCodec = "value";
		TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
		CHECK(Str(engine.Serialise(MakeAnalog(1, 1, "s", 100), "").Key) == "k/1/100");
		CHECK(Str(engine.Serialise(MakeAnalog(1, 1, "s", 200), "").Key) == "k/1/200");
		//also for points that aren't mapped
		CHECK(Str(engine.Serialise(MakeAnalog(8, 1, "s", 300), "").Key) == "k/8/300");
	}
}

TEST_CASE(SUITE("Engine - parameters make static keys"))
{
	TranslationSettings s;
	s.Codecs["key"] = ParseJSON(R"({"Type": "Template", "Template": "<PARAM:Site>/<INDEX>", "RequiredParams": ["Site"]})");
	s.DefaultKeyCodec = ParseJSON(R"({"Codec": "key", "Params": {"Site": "S1"}})");
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "").Key) == "S1/1");
}

TEST_CASE(SUITE("Engine - sender/source placeholders in keys"))
{
	TranslationSettings s;
	s.Codecs["key"] = KeyTmpl("<SENDERNAME>/<INDEX>");
	s.DefaultKeyCodec = "key";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Source": "Snd"}]})");

	s.PointTranslationSource = SourceLookupMethod::None;
	CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
	s.PointTranslationSource = SourceLookupMethod::SenderName;
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "Snd").Key) == "Snd/1");
}

TEST_CASE(SUITE("Engine - key clashes"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.DefaultKeyCodec = ParseJSON(R"({"Type": "Literal", "Value": "shared"})");
	s.Codecs["a"] = Tmpl("A:<INDEX>,<EVENTTYPE>,<PAYLOAD>");
	s.Codecs["b"] = Tmpl("B:<INDEX>,<EVENTTYPE>,<PAYLOAD>");
	s.DefaultPayloadCodec = "a";
	//two points share a key, but have different deserialisers
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1}, {"Index": 2, "PayloadCodec": "b"}]})");

	SECTION("WARN - first wins")
	{
		s.ClashDetection = KeyClashDetection::Warn;
		TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
		std::string a = "A:1,Analog,5", b = "B:2,Analog,5";
		auto key = std::string("shared");
		CHECK(engine.Deserialise("c", RawBytes(key), key.size(), RawBytes(a), a.size()) != nullptr);
		CHECK(engine.Deserialise("c", RawBytes(key), key.size(), RawBytes(b), b.size()) == nullptr);
	}
	SECTION("STRICT - error")
	{
		s.ClashDetection = KeyClashDetection::Strict;
		CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Reverse));
		//only consumers care
		CHECK_NOTHROW(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
	}
	SECTION("many points with the same deserialiser is fine")
	{
		s.ClashDetection = KeyClashDetection::Strict;
		auto same = ParsePTM(R"({"Analog": [{"Range": {"Start": 1, "Stop": 100}}]})");
		CHECK_NOTHROW(TranslationEngine::Create(s, same, TranslationEngine::Direction::Reverse));
	}
}

TEST_CASE(SUITE("Engine - literal keys never give a hint"))
{
	//with a literal key, the payload says which point it is
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.DefaultKeyCodec = ParseJSON(R"({"Type": "Literal", "Value": "k"})");
	s.Codecs["value"] = Tmpl("<INDEX>,<EVENTTYPE>,<PAYLOAD>");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 5}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	std::string key = "k", val = "7,Analog,1.5";
	auto event = engine.Deserialise("c", RawBytes(key), key.size(), RawBytes(val), val.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 7);
}

TEST_CASE(SUITE("Engine - DYNAMIC falls back to the default deserialiser"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.ClashDetection = KeyClashDetection::Dynamic;
	s.Codecs["key"] = KeyTmpl("k/<TIMESTAMP>");
	s.Codecs["value"] = Tmpl("<INDEX>,<EVENTTYPE>,<PAYLOAD>");
	s.DefaultKeyCodec = "key";
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 5}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	std::string key = "k/12345", val = "7,Analog,1.5";
	bool matched = false;
	auto event = engine.Deserialise("anything", RawBytes(key), key.size(), RawBytes(val), val.size(), &matched);
	CHECK(matched);
	REQUIRE(event);
	CHECK(event->GetIndex() == 7);
}

TEST_CASE(SUITE("Engine - Lua"))
{
	TranslationSettings s;
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "Lua", "Code": "function serialise(context) odc.emit_message{payload = 'lua:'..context.event.Index} end"})");
	PointTranslationMap ptm;
	if(!TranslationFactory::IsAvailable("Lua"))
	{
		//the LuaWrappers library isn't there
		CHECK_THROWS_WITH(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward), Catch::Contains("LuaWrappers"));
		return;
	}
	//nothing in this executable links to LuaWrappers or registers it, so the factory must have loaded it
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
	//the script runs on its own strand, so the result isn't ready when Feed returns: see the Lua tests
	CHECK(engine.Messages.empty());
}

namespace
{
//a trivial codec type, to test the registration hook
class IndexSerialiser: public SyncSerialiser
{
protected:
	std::optional<std::vector<uint8_t>> Serialise(const SerialiseContext& ctx) const override
	{
		auto str = "IDX" + std::to_string(ctx.Event->GetIndex()) + (ctx.Variant.empty() ? "" : "/" + ctx.Variant);
		return std::vector<uint8_t>(str.begin(), str.end());
	}
	std::set<std::string> VariantNames() const override { return {"v"}; }
};
}

TEST_CASE(SUITE("Factory - registered codec type"))
{
	TranslationFactory::Register("TestIndex",
		[](const Json::Value&, const CodecEnv&)->std::shared_ptr<ISerialiser> { return std::make_shared<IndexSerialiser>(); },
		[](const Json::Value&, const CodecEnv&)->std::shared_ptr<IDeserialiser> { return nullptr; });
	CHECK(TranslationFactory::IsRegistered("TestIndex"));
	CHECK_FALSE(TranslationFactory::IsRegistered("NotRegistered"));

	TranslationSettings s;
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "TestIndex"})");
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(engine.Serialise(MakeAnalog(3, 1), "").Value) == "IDX3");
	//the variant is passed on
	CHECK(Str(engine.Serialise(MakeAnalog(3, 1), "", "v").Value) == "IDX3/v");
	//and a port can ask what a point's codecs have
	CHECK(engine.Engine->PayloadVariants({"", 3, EventType::Analog}) == std::set<std::string>{"v"});
}

TEST_CASE(SUITE("Engine - variants"))
{
	TranslationSettings s;
	s.Codecs["spb"] = ParseJSON(R"({"Type": "Template", "Template": "base <INDEX>", "Variants": {"birth": {"Template": "birth <INDEX>"}, "data": {}}})");
	s.Codecs["topic"] = ParseJSON(R"({"Type": "Template", "Template": "t/<INDEX>", "Variants": {"birth": {"Template": "t/birth/<INDEX>"}}})");
	s.DefaultPayloadCodec = "spb";
	s.DefaultKeyCodec = "topic";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);

	CHECK(engine.Engine->PayloadVariants({"", 1, EventType::Analog}) == std::set<std::string>{"birth", "data"});
	CHECK(engine.Engine->KeyVariants({"", 1, EventType::Analog}) == std::set<std::string>{"birth"});
	//an unmapped point has the default codecs
	CHECK(engine.Engine->PayloadVariants({"", 9, EventType::Binary}) == std::set<std::string>{"birth", "data"});

	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "").Value) == "base 1");
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "", "birth").Value) == "birth 1");
	//a variant that the codec hasn't got uses the base layout
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "", "nothing").Value) == "base 1");
	//the key has the variant too, if its codec has it
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "", "birth").Key) == "t/birth/1");
	CHECK(Str(engine.Serialise(MakeAnalog(1, 1), "", "data").Key) == "t/1");
}

TEST_CASE(SUITE("Engine - point identified by a <POINT:> field"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	s.Codecs["value"] = Tmpl(R"({"Id":"<POINT:Id>","Val":<PAYLOAD>,"TS":<TIMESTAMP>})");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [
		{"Index": 0, "Source": "ES1", "Id": "ES1.SetPoint"},
		{"Index": 7, "Source": "ES1", "Id": "ES1.Power"},
		{"Index": 0, "Source": "ES2", "Id": "ES2.SetPoint"}
	]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	//no key, so all the points share (channel, "")
	std::string msg = R"({"Id":"ES1.Power","Val":12.5,"TS":99})";
	bool matched = false;
	auto event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size(), &matched);
	CHECK(matched);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 7);
	CHECK(event->GetSourcePort() == "ES1");
	CHECK(event->GetPayload<EventType::Analog>() == 12.5);
	CHECK(event->GetTimestamp() == 99);

	msg = R"({"Id":"ES2.SetPoint","Val":1,"TS":1})";
	event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetSourcePort() == "ES2");

	//unknown id, and nothing else says which point it is
	msg = R"({"Id":"nope","Val":1,"TS":1})";
	CHECK(engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size()) == nullptr);
	CHECK_FALSE(engine.Errors.empty());

	//round trip from the serialising side
	auto out = engine.Serialise(MakeAnalog(7, 3.5, "ES1", 5), "");
	CHECK(Str(out.Value) == R"({"Id":"ES1.Power","Val":3.5,"TS":5})");
	event = engine.Deserialise("c", nullptr, 0, out.Value.data(), out.Value.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 7);
}

TEST_CASE(SUITE("Engine - point identified by several <POINT:> fields, with regex sub-components"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["value"] = Tmpl(R"({"Id":"<POINT:Site>.<POINT:Name>","Val":<PAYLOAD>})");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [
		{"Index": 1, "Site": "A", "Name": "BC"},
		{"Index": 2, "Site": "AB", "Name": "C"},
		{"Index": 3, "Site": "A", "Name": "Other"}
	]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	auto get = [&](const std::string& msg){ return engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size()); };

	//the captures are lazy, so the split is at the first '.', and the tuple is hashed as a whole
	auto event = get(R"({"Id":"A.BC","Val":1})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 1);
	event = get(R"({"Id":"A.Other","Val":1})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 3);
	//("AB","C") is a different point to ("A","BC")
	event = get(R"({"Id":"AB.C","Val":1})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 2);
	//case sensitive
	CHECK(get(R"({"Id":"a.BC","Val":1})") == nullptr);
}

TEST_CASE(SUITE("Engine - alternative point identities"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["value"] = ParseJSON(R"({"Type": "JSON", "Item": {"alias": "<POINT:Alias>", "name": "<POINT:Name>", "v": "<PAYLOAD>"},
		"PointIdentities": [["Alias"], ["Name"]]})");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [
		{"Index": 1, "Alias": "10", "Name": "One"},
		{"Index": 2, "Name": "Two"}
	]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	auto get = [&](const std::string& msg){ return engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size()); };

	//the first list that the message has all of
	auto event = get(R"({"alias": 10, "v": 1.5})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 1);
	event = get(R"({"name": "Two", "v": 1.5})");
	REQUIRE(event);
	CHECK(event->GetIndex() == 2);
	//when there's an alias, it's the one that's used (even if the name would find another point)
	CHECK(get(R"({"alias": 99, "name": "Two", "v": 1.5})") == nullptr);
	CHECK(get(R"({"v": 1.5})") == nullptr);
}

TEST_CASE(SUITE("Engine - <POINT:> field clashes"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["value"] = Tmpl(R"({"Id":"<POINT:Id>","Val":<PAYLOAD>})");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Id": "x"}, {"Index": 2, "Id": "x"}, {"Index": 3, "Id": "y"}]})");

	SECTION("WARN - first wins")
	{
		s.ClashDetection = KeyClashDetection::Warn;
		TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
		std::string msg = R"({"Id":"x","Val":1})";
		auto event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
		REQUIRE(event);
		CHECK(event->GetIndex() == 1);
	}
	SECTION("STRICT - error, but only for consumers")
	{
		s.ClashDetection = KeyClashDetection::Strict;
		CHECK_THROWS(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Reverse));
		CHECK_NOTHROW(TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward));
	}
}

TEST_CASE(SUITE("Engine - <POINT:> lookup precedence"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["value"] = Tmpl(R"(<EVENTTYPE>|<INDEX>|<POINT:Id>|<PAYLOAD>)");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Id": "x"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);

	//the payload's own identity wins over the lookup
	std::string msg = "Analog|9|x|1.5";
	auto event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 9);

	//and an unresolvable <POINT:> is fine when the payload has its own identity
	msg = "Analog|4|unknown|1.5";
	event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 4);
}

TEST_CASE(SUITE("Engine - key wins over <POINT:> lookup"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.Codecs["key"] = KeyTmpl("k<INDEX>");
	s.Codecs["value"] = Tmpl("<POINT:Id>=<PAYLOAD>");
	s.DefaultKeyCodec = "key";
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 1, "Id": "x"}, {"Index": 2, "Id": "y"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	std::string key = "k2", msg = "x=1.5";
	auto event = engine.Deserialise("c", RawBytes(key), key.size(), RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 2);
}

TEST_CASE(SUITE("Engine - CBOR point identified by a <POINT:> field"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	s.Codecs["value"] = ParseJSON(R"({"Type": "CBOR", "Item": {"Id": "<POINT:Id>", "Val": "<PAYLOAD>"}})");
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [
		{"Index": 3, "Source": "S", "Id": "p3"},
		{"Index": 4, "Source": "S", "Id": "p4"}
	]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	auto out = engine.Serialise(MakeAnalog(4, 6.25, "S"), "");
	auto event = engine.Deserialise("c", nullptr, 0, out.Value.data(), out.Value.size());
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 4);
	CHECK(event->GetSourcePort() == "S");
	CHECK(event->GetPayload<EventType::Analog>() == 6.25);
}

TEST_CASE(SUITE("Engine - template for an externally defined message with an id"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	s.Config.DateTime = DateTimeOptions{"UTC", "%FT%T", DateTimeFormatStyle::Chrono};
	s.Codecs["value"] = Tmpl(R"({"Id":"<POINT:Id>","Val":<PAYLOAD>,"TS":"<DT>"})", datetime_field);
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 0, "Source": "ES00000001", "Id": "ES00000001.BatterySetPoint"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	std::string msg = R"({"Id":"ES00000001.BatterySetPoint","Val":100,"TS":"2026-11-11T06:24:08.563"})";
	auto event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetSourcePort() == "ES00000001");
	CHECK(event->GetPayload<EventType::Analog>() == 100.0);
	CHECK(event->GetTimestamp() == 1794378248563ULL);
}

TEST_CASE(SUITE("Engine - regex template handles trailing microseconds and Z"))
{
	TranslationSettings s;
	s.DefaultChannel = "c";
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	s.Config.DateTime = DateTimeOptions{"UTC", "%FT%T", DateTimeFormatStyle::Chrono};
	s.Config.RegexEscapeTemplates = false;
	//the template is a regex now, so the literal braces need escaping, and the sub-millisecond digits and Z can be matched
	s.Codecs["value"] = Tmpl(R"(\{"Id":"<POINT:Id>","Val":<PAYLOAD>,"TS":"<DT>[0-9]{3}Z"\})", datetime_field);
	s.DefaultPayloadCodec = "value";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 0, "Source": "ES00000001", "Id": "ES00000001.BatterySetPoint"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);

	std::string msg = R"({"Id":"ES00000001.BatterySetPoint","Val":100,"TS":"2026-11-11T06:24:08.563000Z"})";
	auto event = engine.Deserialise("c", RawBytes(msg), 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetPayload<EventType::Analog>() == 100.0);
	CHECK(event->GetTimestamp() == 1794378248563ULL);
}

TEST_CASE(SUITE("Engine - FeedBatch and completion"))
{
	TranslationSettings s;
	s.Codecs["batch"] = ParseJSON(R"({"Type": "JSON", "Envelope": {"n": "<ITEMCOUNT>", "p": "<ITEMS>"}, "Item": {"i": "<INDEX>"}})");
	s.DefaultPayloadCodec = "batch";
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);

	bool done_ok = false;
	engine.Engine->FeedBatch({MakeAnalog(1, 1), MakeAnalog(2, 2), MakeAnalog(3, 3)}, "", {}, "", nullptr, [&](bool ok){ done_ok = ok; });
	engine.Drain();
	REQUIRE(engine.Messages.size() == 1);
	CHECK(Str(engine.Messages[0].Value) == R"({"n":3,"p":[{"i":1},{"i":2},{"i":3}]})");
	CHECK(done_ok);

	//a single event is a batch of one
	engine.Messages.clear();
	bool single_ok = false;
	engine.Engine->Feed(MakeAnalog(7, 1), "", {}, "", nullptr, [&](bool ok){ single_ok = ok; });
	engine.Drain();
	REQUIRE(engine.Messages.size() == 1);
	CHECK(Str(engine.Messages[0].Value) == R"({"n":1,"p":[{"i":7}]})");
	CHECK(single_ok);

	//the cookie comes back with the message
	engine.Messages.clear();
	auto cookie = std::make_shared<int>(5);
	engine.Engine->Feed(MakeAnalog(7, 1), "", {}, "", cookie);
	engine.Drain();
	REQUIRE(engine.Messages.size() == 1);
	CHECK(engine.Messages[0].Cookie == cookie);
}

TEST_CASE(SUITE("Engine - errors"))
{
	TranslationSettings s;
	s.Codecs["strict"] = ParseJSON(R"({"Type": "JSON", "Item": {"s": {"$Field": "<POINT:Site>", "$IfAbsent": "Error"}}})");
	s.DefaultPayloadCodec = "strict";
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);

	bool ok = true;
	engine.Engine->Feed(MakeAnalog(1, 1), "Snd", {}, "", nullptr, [&](bool o){ ok = o; });
	engine.Drain();
	CHECK_FALSE(ok);
	REQUIRE(engine.Errors.size() == 1);
	//the error says which event
	CHECK(engine.Errors[0].find("Analog(1)") != std::string::npos);
	CHECK(engine.Errors[0].find("Snd") != std::string::npos);
	CHECK(engine.Messages.empty());
}

TEST_CASE(SUITE("An engine built both ways keeps the variants of its points' codecs"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({"KeyClashDetection": "DYNAMIC", "Codecs": {"v": {"Type": "Template", "Template": "<INDEX>", "Variants": {"short": {"Template": "<INDEX>"}}}},
		"DefaultPayloadCodec": "v"})"), s);
	TestEngine engine(s, ParsePTM(R"({"Analog": [{"Index": 1}]})"), TranslationEngine::Direction::Both);
	//(the reverse build used to wipe the payload codecs of the mapped points)
	CHECK(engine.Engine->PayloadVariants({"", 1, EventType::Analog}) == std::set<std::string>{"short"});
}

TEST_CASE(SUITE("Feeding an event to an engine that only reads is an error"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({"KeyClashDetection": "DYNAMIC"})"), s);
	TestEngine engine(s, {}, TranslationEngine::Direction::Reverse);
	CHECK_THROWS(engine.Serialise(MakeAnalog(1, 1.0), ""));
	REQUIRE(engine.Errors.size() == 1);
	CHECK(engine.Errors[0].find("read messages only") != std::string::npos);
}

TEST_CASE(SUITE("A Range with an Increment of 0 is skipped, and one that ends at the last index stops"))
{
	auto ptm = ParsePTM(R"({"Analog": [{"Range": {"Start": 1, "Stop": 3, "Increment": 0}}, {"Range": {"Start": 2, "Stop": 7, "Increment": 2}}]})");
	CHECK(ptm.size() == 3);
	CHECK(ptm.count({"", 2, EventType::Analog}) == 1);
	CHECK(ptm.count({"", 6, EventType::Analog}) == 1);
	CHECK(ptm.count({"", 1, EventType::Analog}) == 0);
	const auto last = std::to_string(std::numeric_limits<uint32_t>::max());
	CHECK(ParsePTM(R"({"Analog": [{"Range": {"Start": )" + last + R"(, "Stop": )" + last + R"(}}]})").size() == 1);
}

TEST_CASE(SUITE("<ITEMS> and <ITEMCOUNT> can only be in an envelope"))
{
	CHECK_THROWS_WITH(SerialiserHarness(R"({"Type": "JSON", "Item": {"x": ["<ITEMS>", 1]}})"), Catch::Contains("only be in an Envelope"));
	CHECK_THROWS(SerialiserHarness(R"({"Type": "JSON", "Item": {"n": "<ITEMCOUNT>"}})"));
	CHECK_NOTHROW(SerialiserHarness(R"({"Type": "JSON", "Envelope": {"n": "<ITEMCOUNT>", "x": "<ITEMS>"}, "Item": {"i": "<INDEX>"}})"));
}

TEST_CASE(SUITE("The default point identities are one list for each layout, and leave out fields that only switch"))
{
	using Lists = std::vector<std::vector<std::string>>;
	DeserialiserHarness json(R"({"Type": "JSON", "Item": {"a": "<POINT:Alias>"},
		"Variants": {"birth": {"Item": {"n": "<POINT:Name>", "a": "<POINT:Alias>", "u": {"$Switch": "<POINT:Unit>", "$Cases": {"x": 1}}}}}})");
	CHECK(json.Des->PointIdentities() == Lists{
		{"Alias"}, {"Alias", "Name"}
	});
	DeserialiserHarness tmpl(R"({"Type": "Template", "Template": "<POINT:Alias>=<VALUE>", "Variants": {"birth": {"Template": "<POINT:Name>/<POINT:Alias>=<VALUE>"}}})");
	CHECK(tmpl.Des->PointIdentities() == Lists{
		{"Alias"}, {"Name", "Alias"}
	});
}

TEST_CASE(SUITE("PublishSequenceGuarantee: the messages are in the order of the events, unless it's false"))
{
	constexpr size_t N = 2000;
	for(const bool guarantee : {true, false})
	{
		INFO("PublishSequenceGuarantee " << guarantee);
		TranslationConfig config;
		config.PublishSequenceGuarantee = guarantee;
		SerialiserHarness h(R"({"Type": "Template", "Template": "<INDEX>"})", config);
		for(size_t i = 0; i < N; ++i)
			h.Ser->Feed(h.Context(MakeAnalog(i, 1.0)));
		DoneWaiter waiter;
		h.Ser->Drain(waiter.Callback());
		waiter.Wait();

		std::scoped_lock lck(h.Mutex);
		REQUIRE(h.Out.size() == N);
		std::set<std::string> distinct;
		size_t in_order = 0;
		for(size_t i = 0; i < N; ++i)
		{
			const auto text = std::string(h.Out[i].Payload.begin(), h.Out[i].Payload.end());
			distinct.insert(text);
			in_order += text == std::to_string(i);
		}
		//none lost, none twice
		CHECK(distinct.size() == N);
		if(guarantee)
			CHECK(in_order == N);
	}
}

TEST_CASE(SUITE("A cookie comes back with its message or its events, and Drain waits for everything that was fed"))
{
	auto s = MakeSettings(R"({"KeyClashDetection": "DYNAMIC", "DefaultPayloadCodec": {"Type": "Template", "Template": "<EVENTTYPE>,<INDEX>,<PAYLOAD>"}})");
	TestEngine engine(s, ParsePTM(R"({"Analog": [{"Index": 1}]})"), TranslationEngine::Direction::Both);
	auto cookie = std::make_shared<int>(42);

	DoneWaiter fed;
	engine.Engine->Feed(MakeAnalog(1, 2.5), "", {}, "", cookie, fed.Callback());
	CHECK(fed.Wait());
	std::vector<TranslationEngine::Message> messages;
	{
		std::scoped_lock lck(engine.Mutex);
		messages = engine.Messages;
	}
	REQUIRE(messages.size() == 1);
	CHECK(messages[0].Cookie == cookie);

	//and the same for the events of a message
	DoneWaiter read;
	CHECK(engine.Engine->FeedPayload(messages[0].Channel, messages[0].Key.data(), messages[0].Key.size(), messages[0].Value.data(), messages[0].Value.size(), "", cookie, read.Callback()));
	CHECK(read.Wait());
	{
		std::scoped_lock lck(engine.Mutex);
		REQUIRE(engine.Events.size() == 1);
		CHECK(engine.Events[0].Cookie == cookie);
		CHECK(engine.Events[0].Items.size() == 1);
	}

	//Drain: when it's done, the outputs of everything that was fed before are made
	constexpr size_t N = 500;
	{
		std::scoped_lock lck(engine.Mutex);
		engine.Messages.clear();
	}
	for(size_t i = 0; i < N; ++i)
		engine.Engine->Feed(MakeAnalog(1, static_cast<double>(i)), "");
	engine.Drain();
	std::scoped_lock lck(engine.Mutex);
	CHECK(engine.Messages.size() == N);
}
