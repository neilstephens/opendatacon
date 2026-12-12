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
 * TranslationGoldenTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * TranslationGoldenTests.cpp
 *
 *  Regression ("golden") tests that pin the byte-exact behaviour of the translation engine for the
 *  configurations that are in use, as documented in Code/Libs/ODC/TranslationConfig.md (the current options) and
 *  Design/PayloadSerialisation/TranslationConfig_v2.md.
 *
 *  They were first written (Phase 0) for the Template and CBOR translation before the redesign (see Plan.md), and ported to the codecs:
 *  the Template ones are byte for byte the same, except for the datetime (RFC 3339 in UTC by default) and the default CBOR,
 *  which is a new design. Expected values were worked out independently of the code under test
 *  (eg. the CBOR bytes and the datetime/base64 text were produced with Python), not copied from its output.
 *  Where a test pins behaviour that is a known limitation, a comment says so.
 */

#include "TranslationTestHelpers.h"
#include <opendatacon/TranslationEngine.h>
#include <catch.hpp>
#include <sstream>
#include <string>

using namespace odc;
using namespace odctest;

#define SUITE(name) "TranslationGoldenTestSuite - " name

namespace
{
//One layer of a point map, as KafkaPort does it: the first layer creates entries, later layers only update existing ones
//	(unless OverridesCreateNewPTMEntries)
void AddPTMLayer(PointTranslationMap& ptm, const std::string& json, bool create_new = false)
{
	const bool overriding = !ptm.empty();
	ParsePointTranslationMap(ParseJSON(json), ptm, overriding, create_new, "opendatacon");
}

//What KafkaPort does when MustOverridePTMEntries is set: only keep the points that were overridden
PointTranslationMap KeepOverridden(const PointTranslationMap& ptm)
{
	PointTranslationMap kept;
	for(const auto& [tid,pte] : ptm)
		if(pte.override)
			kept[tid] = pte;
	return kept;
}

Json::Value TemplateCodec(const std::string& tmpl, const std::string& fields = "[]")
{
	Json::Value def(Json::objectValue);
	def["Type"] = "Template";
	def["Template"] = tmpl;
	def["Fields"] = ParseJSON(fields);
	return def;
}
}

/*********************************************************************/
/*  Built-in defaults                                                */
/*********************************************************************/

TEST_CASE(SUITE("default template output"))
{
	TranslationSettings s;
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);

	//There's no point map entry, so the default point is used: default channel, empty literal key
	auto msg = engine.Serialise(MakeAnalog(7, 230.5), "Sender");
	CHECK(msg.Channel == "");
	CHECK(msg.Key.empty());
	CHECK_FALSE(engine.Deferred);

	//Analog payloads use std::to_string(double): always 6 decimal places.
	//<POINT:Name> isn't a field of this point, so the placeholder is left as it is.
	//The datetime is RFC 3339 in UTC (the 1.12 default was local time, like 2023-11-14 22:13:20.123)
	CHECK(Str(msg.Value) ==
		"\n{\n"
		"\t\"EventType\": \"Analog\",\n"
		"\t\"NumericEventType\": 3,\n"
		"\t\"Index\": 7,\n"
		"\t\"Description\": \"<POINT:Name>\",\n"
		"\t\"Timestamp\": 1700000000123,\n"
		"\t\"DateTime\": \"2023-11-14T22:13:20.123+00:00\",\n"
		"\t\"Quality\": \"|ONLINE|\",\n"
		"\t\"NumericQuality\": 1,\n"
		"\t\"Payload\": 230.500000,\n"
		"\t\"SourcePort\": \"SrcPort\",\n"
		"\t\"SenderName\": \"Sender\"\n"
		"}\n");

	//Binary payloads are 1 or 0 (std::to_string(bool)), not true/false
	auto bin = Str(engine.Serialise(MakeBinary(3, false), "Sender").Value);
	CHECK(bin.find("\t\"NumericEventType\": 1,\n") != std::string::npos);
	CHECK(bin.find("\t\"Payload\": 0,\n") != std::string::npos);
	bin = Str(engine.Serialise(MakeBinary(3, true), "Sender").Value);
	CHECK(bin.find("\t\"Payload\": 1,\n") != std::string::npos);
}

TEST_CASE(SUITE("default template with another time zone"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({"DateTimeOptions": {"Zone": "America/New_York", "Format": "%Y-%m-%d %H:%M:%S"}})"), s);
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
	auto text = Str(engine.Serialise(MakeAnalog(7, 230.5, "SrcPort", 1705320000123), "Sender").Value);
	//New York is 5 hours behind UTC: 12:00 UTC is 07:00
	CHECK(text.find("\t\"DateTime\": \"2024-01-15 07:00:00.123\",\n") != std::string::npos);
}

TEST_CASE(SUITE("default CBOR output"))
{
	TranslationSettings s;
	s.DefaultPayloadCodec = "builtin:default-cbor";
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);

	//The default layout is a map, with the members of the default template, in alphabetical order:
	//	aa                              a map of 10 members (there's no Description: the point has no Name)
	//	DateTime, EventType, Index, NumericEventType, NumericQuality, Payload, Quality, SenderName, SourcePort, Timestamp
	//	(the payload, 230.5, is a float32: fa 43668000)
	auto msg = engine.Serialise(MakeAnalog(7, 230.5), "Sender");
	CHECK(Hex(msg.Value) ==
		"aa684461746554696d65781d323032332d31312d31345432323a31333a32302e3132332b30303a3030694576656e745479706566416e616c6f67"
		"65496e64657807704e756d657269634576656e7454797065036e4e756d657269635175616c69747901675061796c6f6164fa43668000"
		"675175616c697479687c4f4e4c494e457c6a53656e6465724e616d656653656e6465726a536f75726365506f727467537263506f72746954696d657374616d701b0000018bcfe5687b");

	//other floats are as short as they can be
	CHECK(Hex(engine.Serialise(MakeAnalog(7, 1.0), "Sender").Value).find("675061796c6f6164fa3f800000") != std::string::npos);
	CHECK(Hex(engine.Serialise(MakeAnalog(7, 0.1), "Sender").Value).find("675061796c6f6164fb3fb999999999999a") != std::string::npos);
}

TEST_CASE(SUITE("default CBOR round trip through the engine"))
{
	TranslationSettings s;
	s.DefaultPayloadCodec = "builtin:default-cbor";
	s.ClashDetection = KeyClashDetection::Dynamic; //so the default deserialiser handles messages that aren't from a mapped point
	TestEngine engine(s, {}, TranslationEngine::Direction::Both);

	auto msg = engine.Serialise(MakeAnalog(7, 230.5), "Sender");
	bool matched = false;
	auto event = engine.Deserialise(msg.Channel, nullptr, 0, msg.Value.data(), msg.Value.size(), &matched);
	CHECK(matched);
	CheckSameEvent(event, MakeAnalog(7, 230.5));
}

TEST_CASE(SUITE("CBOR layout with maps and literals"))
{
	SerialiserHarness ser(R"({"Type": "CBOR", "Item": {"v": 1, "i": "<INDEX>", "nested": {"t": "<EVENTTYPE>"}}, "Fields": [{"$Field": "<EVENTTYPE>", "$As": "Integer"}]})");
	//a3 616 9 07  6 36e 6573746564 a1 6174 03 6176 01   (members in alphabetical order: i, nested, v)
	const auto bytes = ser.SerialiseBytes(MakeAnalog(7, 1.0));
	CHECK(buf2hex(bytes.data(), bytes.size()) == "a3" "6169" "07" "666e6573746564" "a1" "6174" "03" "6176" "01");
}

TEST_CASE(SUITE("missing <POINT:> fields"))
{
	//Template: the placeholder is left as it is
	SerialiserHarness tmpl(R"({"Type": "Template", "Template": "id=<POINT:Site><POINT:Device>"})");
	CHECK(tmpl.Serialise(MakeAnalog(1, 1), "", {
		{"Site", "S1"}
	}) == "id=S1<POINT:Device>");

	//JSON: the member isn't there (unless the layout says otherwise)
	SerialiserHarness json(R"({"Type": "JSON", "Item": {"n": "<POINT:Name>"}})");
	CHECK(json.Serialise(MakeAnalog(1, 1), "", {}) == "{}");
	CHECK(json.Serialise(MakeAnalog(1, 1), "", {
		{"Name", "ab"}
	}) == R"({"n":"ab"})");

	//CBOR: in a positional layout, null; when the field is there: text(2) 62 "ab"
	SerialiserHarness cbor(R"({"Type": "CBOR", "Item": ["<POINT:Name>"]})");
	cbor.Serialise(MakeAnalog(1, 1), "", {});
	CHECK(Hex(cbor.Out.front().Payload) == "81f6");
	cbor.Serialise(MakeAnalog(1, 1), "", {
		{"Name", "ab"}
	});
	CHECK(Hex(cbor.Out.front().Payload) == "81626162");
}

TEST_CASE(SUITE("template payload text for each kind of payload"))
{
	SerialiserHarness ser(R"({"Type": "Template", "Template": "<PAYLOAD>"})");
	auto Text = [&](const std::shared_ptr<EventInfo>& event){ return ser.Serialise(event); };
	auto Make = [](EventType type)
			{
				return std::make_shared<EventInfo>(type, 1, "SrcPort", QualityFlags::ONLINE, TS);
			};

	auto counter = Make(EventType::Counter);
	counter->SetPayload<EventType::Counter>(42u);
	CHECK(Text(counter) == "42");

	auto crob = Make(EventType::ControlRelayOutputBlock);
	crob->SetPayload<EventType::ControlRelayOutputBlock>(ControlRelayOutputBlock{ControlCode::PULSE_ON, 2, 150, 250, CommandStatus::SUCCESS});
	CHECK(Text(crob) == "|PULSE_ON|Count 2|ON 150ms|OFF 250ms|"); //(the command status isn't included)

	auto aod = Make(EventType::AnalogOutputDouble64);
	aod->SetPayload<EventType::AnalogOutputDouble64>(AOD{2.5, CommandStatus::SUCCESS});
	CHECK(Text(aod) == "2.500000"); //(nor is it here)

	auto quality = Make(EventType::AnalogQuality);
	quality->SetPayload<EventType::AnalogQuality>(QualityFlags::ONLINE | QualityFlags::RESTART);
	CHECK(Text(quality) == "|ONLINE|RESTART|");

	auto connect = Make(EventType::ConnectState);
	connect->SetPayload<EventType::ConnectState>(ConnectState::CONNECTED);
	CHECK(Text(connect) == "CONNECTED");

	auto timesync = Make(EventType::TimeSync);
	timesync->SetPayload<EventType::TimeSync>(AbsTime_n_SysOffs{1700000000123ULL, -5});
	CHECK(Text(timesync) == "1700000000123;-5");

	//Known limitation: some payloads have no text form. (The parts of them can be written: see <PAYLOAD:part>)
	auto dbb = Make(EventType::DoubleBitBinary);
	dbb->SetPayload<EventType::DoubleBitBinary>(DBB{true, false});
	CHECK(Text(dbb) == "<no_string_representation>");
	auto status = Make(EventType::BinaryCommandEvent);
	status->SetPayload<EventType::BinaryCommandEvent>(CommandStatus::SUCCESS);
	CHECK(Text(status) == "<no_string_representation>");
	SerialiserHarness parts(R"({"Type": "Template", "Template": "<PAYLOAD:First>/<PAYLOAD:Second>"})");
	CHECK(parts.Serialise(dbb) == "1/0");
}

TEST_CASE(SUITE("octet string formats in a template"))
{
	const std::string octets("\xde\xad\xbe\xef\x01", 5);
	const std::string tmpl = R"({"Value":"<PAYLOAD>"})";

	struct Case { const char* config_value; const std::string expected; };
	for(const auto& [fmt, expected] : {Case{"Base64", R"({"Value":"3q2+7wE="})"},
	                                   Case{"Hex",    R"({"Value":"deadbeef01"})"},
	                                   Case{"Raw",    std::string("{\"Value\":\"")+octets+"\"}"}
	    })
	{
		TranslationSettings s;
		ParseTranslationSettings(ParseJSON(std::string(R"({"OctetStringFormat":")")+fmt+"\"}"), s);
		s.Codecs["t"] = TemplateCodec(tmpl);
		s.DefaultPayloadCodec = "t";
		TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
		INFO(fmt);
		CHECK(Str(engine.Serialise(MakeOctets(1, octets), "").Value) == expected);
	}

	//The default format is Base64
	TranslationSettings s;
	s.Codecs["t"] = TemplateCodec(tmpl);
	s.DefaultPayloadCodec = "t";
	TestEngine engine(s, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(engine.Serialise(MakeOctets(1, octets), "").Value) == R"({"Value":"3q2+7wE="})");

	//a codec can have its own
	s.Codecs["t"]["OctetStringFormat"] = "Hex";
	TestEngine own(s, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(own.Serialise(MakeOctets(1, octets), "").Value) == R"({"Value":"deadbeef01"})");

	//Known limitation: the default template has <PAYLOAD> unquoted, so an octet string makes invalid JSON
	TranslationSettings d;
	TestEngine default_engine(d, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(default_engine.Serialise(MakeOctets(1, octets), "").Value).find("\t\"Payload\": 3q2+7wE=,\n") != std::string::npos);
	//The structured codecs write it as text (or bytes, in CBOR)
	CHECK(SerialiserHarness(R"({"Type": "JSON"})").Serialise(MakeOctets(1, octets)).find("\"Payload\":\"3q2+7wE=\"") != std::string::npos);
}

TEST_CASE(SUITE("deserialisation: what's required and the defaults"))
{
	const KeyContext no_key;

	//Template: the event type and index are needed, unless the key or the <POINT:> fields say which point it is
	DeserialiserHarness no_index(R"({"Type": "Template", "Template": "<EVENTTYPE>:<PAYLOAD>"})");
	CHECK_FALSE(no_index.First("Analog:1.5", no_key));
	DeserialiserHarness no_type(R"({"Type": "Template", "Template": "<INDEX>:<PAYLOAD>"})");
	CHECK_FALSE(no_type.First("5:1.5", no_key));

	//the payload is optional, and everything else is defaulted: quality is ONLINE, the time is now, there's no source
	DeserialiserHarness minimal(R"({"Type": "Template", "Template": "<EVENTTYPE>/<INDEX>"})");
	const auto before = msSinceEpoch();
	auto event = minimal.First("Analog/5", no_key);
	const auto after = msSinceEpoch();
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 5);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	CHECK(event->GetTimestamp() >= before);
	CHECK(event->GetTimestamp() <= after);
	CHECK(event->GetSourcePort() == "");
	CHECK_FALSE(event->HasPayload());

	//The template has to match the whole message, and whitespace in the template matches any amount of whitespace
	//	(including none). Whitespace that the template doesn't have doesn't match.
	DeserialiserHarness spaced(R"({"Type": "Template", "Template": "<EVENTTYPE> / <INDEX>;"})");
	for(const auto& text : {"Analog/5;", "Analog / 5;", "Analog   /\t5;"})
	{
		INFO(text);
		CHECK(spaced.First(text, no_key));
	}
	CHECK_FALSE(spaced.First("Analog/5;junk", no_key));
	CHECK_FALSE(minimal.First("Analog / 5", no_key)); //"Analog " isn't an event type
	CHECK_FALSE(minimal.First("Analog/5 and more", no_key));

	//JSON and CBOR: the layout has to match, and the payload is optional. The timestamp is now, as it is for Template.
	DeserialiserHarness cbor(R"({"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"]})");
	SerialiserHarness cbor_ser(R"({"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"]})");
	auto bytes = cbor_ser.SerialiseBytes(MakeAnalog(5, 1.5));
	const auto before_cbor = msSinceEpoch();
	event = cbor.First(Str(bytes), no_key);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 5);
	CHECK(event->GetPayload<EventType::Analog>() == 1.5);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	CHECK(event->GetTimestamp() >= before_cbor);

	SerialiserHarness no_payload(R"({"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>"]})");
	DeserialiserHarness cbor_no_payload(R"({"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>"]})");
	event = cbor_no_payload.First(Str(no_payload.SerialiseBytes(MakeAnalog(5, 1.5))), no_key);
	REQUIRE(event);
	CHECK_FALSE(event->HasPayload());

	//literals in the layout have to match too
	SerialiserHarness literal(R"({"Type": "CBOR", "Item": ["v1", "<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"]})");
	DeserialiserHarness cbor_literal(R"({"Type": "CBOR", "Item": ["v1", "<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"]})");
	bytes = literal.SerialiseBytes(MakeAnalog(5, 1.5));
	CHECK(cbor_literal.First(Str(bytes), no_key));
	bytes[3] = '2'; //"v1" -> "v2"
	CHECK_FALSE(cbor_literal.First(Str(bytes), no_key));
}

TEST_CASE(SUITE("date and time: chrono patterns, with the milliseconds in %S"))
{
	DateTimeOptions options{"UTC", "%Y-%m-%dT%H:%M:%SZ", DateTimeFormatStyle::Chrono};
	CHECK(since_epoch_to_datetime(TS, options) == "2023-11-14T22:13:20.123Z");
	//and it reads what it writes, with or without a fraction, up to nine digits (milliseconds, truncated)
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123Z", options) == TS);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20Z", options) == TS - 123);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456789Z", options) == TS);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.1239Z", options) == TS);
}

TEST_CASE(SUITE("the documented way to consume a datetime with microseconds and a trailing Z"))
{
	//The example in the guide: a codec's own time pattern, and a template that is a regex
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({
		"DateTimeOptions" : {"Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%S"},
		"RegexEscapeTemplates" : false,
		"Codecs" : { "c" : { "Type" : "Template",
			"Template" : "\\{\"Id\":\"<POINT:Id>\",\"Val\":<PAYLOAD>,\"TS\":\"<TS_TEXT>[0-9]{3}Z\"\\}",
			"Fields" : [ {"$Alias" : "TS_TEXT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"} ] } },
		"DefaultPayloadCodec" : "c"
	})"), s);
	s.DefaultChannel = "c";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [{"Index": 4, "Id": "ES1.SetPoint"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);

	const std::string msg = R"({"Id":"ES1.SetPoint","Val":12.5,"TS":"2023-11-14T22:13:20.123456Z"})";
	auto event = engine.Deserialise("c", nullptr, 0, RawBytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 4);
	CHECK(event->GetPayload<EventType::Analog>() == 12.5);
	CHECK(event->GetTimestamp() == TS);
}

TEST_CASE(SUITE("a codec reference: a name, or inline"))
{
	TranslationSettings s;
	s.Codecs["named"] = ParseJSON(R"({"Type": "CBOR", "Item": ["<INDEX>"]})");
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [{"Index": 1, "PayloadCodec": "named"}, {"Index": 2, "PayloadCodec": {"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"]}}]})");
	s.DefaultPayloadCodec = ParseJSON(R"({"Type": "CBOR", "Item": ["<INDEX>", "<INDEX>"]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);
	//the named codec for point 1
	CHECK(Hex(engine.Serialise(MakeAnalog(1, 1.0), "").Value) == "8101");
	//and the inline one for point 2: text, index, a float32
	CHECK(Hex(engine.Serialise(MakeAnalog(2, 1.0), "").Value) == "83" "66416e616c6f67" "02" "fa3f800000");
	//and the default for everything else
	CHECK(Hex(engine.Serialise(MakeAnalog(3, 1.0), "").Value) == "820303");
}

/*********************************************************************/
/*  Layered point maps: a shared base, and per-port overrides         */
/*********************************************************************/

namespace
{
//An arrangement for a deployment of many similar ports, cut down:
//	1. a base config that every port shares: a point map with the Device and Name of each kind of point.
//	   Analogs for each unit come in blocks: 1000.., 1100.., 1200.. (3 blocks here)
//	2. each port's ConfOverrides: adds its Site to every point that a site can have, and adds the Device
//	   for the blocks of the units that it has (just the first block here).
//	MustOverridePTMEntries then drops the points that weren't overridden: the blocks for units that the site doesn't have.
const char* LAYER_BASE = R"({
	"Binary": [
		{"Index": 10,  "Device": "SWITCH1", "Name": "Open"},
		{"Index": 900, "Device": "SWITCH2", "Name": "Fault"}
	],
	"Analog": [
		{"Range": {"Start": 1000, "Increment": 100, "Stop": 1200}, "Name": "Current"},
		{"Range": {"Start": 1001, "Increment": 100, "Stop": 1201}, "Name": "Voltage"},
		{"Index": 50, "Device": "SWITCH1", "Name": "Current"}
	]
})";
const char* LAYER_PORT_OVERRIDE = R"({
	"Binary": [ {"Range": {"Start": 0, "Stop": 999}, "Site": "SITE1"} ],
	"Analog": [
		{"Range": {"Start": 0, "Stop": 999}, "Site": "SITE1"},
		{"Range": {"Start": 1000, "Stop": 1099}, "Site": "SITE1", "Device": "UNIT1"}
	]
})";

//a template that makes an id from the point's fields, and a datetime format
TranslationSettings LayeredSettings()
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({
		"DateTimeOptions" : {"Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ"},
		"Codecs" : { "telemetry" : { "Type" : "Template",
			"Template" : "{\"Id\":\"<POINT:Site>.<POINT:Device>.<POINT:Name>\",\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"Quality\":<QUALITY_NUMBER>,\"Time\":\"<TIME_TEXT>\"}",
			"Fields" : [ {"$Alias" : "QUALITY_NUMBER", "$Field" : "<QUALITY>", "$As" : "Integer"}, {"$Alias" : "TIME_TEXT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"} ] } },
		"DefaultPayloadCodec" : "telemetry"
	})"), s);
	s.DefaultChannel = "telemetry";
	return s;
}
}

TEST_CASE(SUITE("layered point map"))
{
	PointTranslationMap ptm;
	AddPTMLayer(ptm, LAYER_BASE);
	//2 binaries; and analogs: 3 + 3 in blocks, and the one at 50
	REQUIRE(ptm.size() == 9);
	CHECK(ptm.at({"",1100,EventType::Analog}).ExtraFields.at("Name") == "Current");
	CHECK(ptm.at({"",1201,EventType::Analog}).ExtraFields.at("Name") == "Voltage");
	//(an Increment gives only every nth index)
	CHECK(ptm.count({"",1150,EventType::Analog}) == 0);

	AddPTMLayer(ptm, LAYER_PORT_OVERRIDE);
	//the override doesn't create points: ranges only touch what exists
	REQUIRE(ptm.size() == 9);

	const auto& open = ptm.at({"",10,EventType::Binary});
	CHECK(open.override);
	CHECK(open.ExtraFields.size() == 3);
	CHECK(open.ExtraFields.at("Site") == "SITE1");
	CHECK(open.ExtraFields.at("Device") == "SWITCH1");
	CHECK(open.ExtraFields.at("Name") == "Open");

	//the later layer adds fields to the earlier ones' (and replaces the ones that it has)
	const auto& block1 = ptm.at({"",1001,EventType::Analog});
	CHECK(block1.override);
	CHECK(block1.ExtraFields.at("Device") == "UNIT1");
	CHECK(block1.ExtraFields.at("Name") == "Voltage");
	CHECK(block1.ExtraFields.at("Site") == "SITE1");

	//block 2 wasn't overridden
	const auto& block2 = ptm.at({"",1100,EventType::Analog});
	CHECK_FALSE(block2.override);
	CHECK(block2.ExtraFields.count("Site") == 0);
	CHECK(block2.ExtraFields.count("Device") == 0);

	//MustOverridePTMEntries
	auto kept = KeepOverridden(ptm);
	CHECK(kept.size() == 5);
	for(const auto& index : {1000,1001})
		CHECK(kept.count({"",index,EventType::Analog}) == 1);
	for(const auto& index : {1100,1101,1200,1201})
		CHECK(kept.count({"",index,EventType::Analog}) == 0);
}

TEST_CASE(SUITE("layered point map producer output"))
{
	PointTranslationMap ptm;
	AddPTMLayer(ptm, LAYER_BASE);
	AddPTMLayer(ptm, LAYER_PORT_OVERRIDE);
	TestEngine engine(LayeredSettings(), KeepOverridden(ptm), TranslationEngine::Direction::Forward);

	//The datetime format ends in a literal Z after the milliseconds: the same output as the 1.12 options
	//	"DateTimeIsUTC" : true, "DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ" gave
	auto msg = engine.Serialise(MakeBinary(10, true), "Sender");
	CHECK(msg.Channel == "telemetry");
	CHECK(msg.Key.empty()); //no key
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH1.Open","Index":10,"Value":1,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	msg = engine.Serialise(MakeBinary(900, false), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH2.Fault","Index":900,"Value":0,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//analog values have 6 decimal places
	msg = engine.Serialise(MakeAnalog(50, 230.5), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH1.Current","Index":50,"Value":230.500000,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//points in a block have the Device of the unit
	msg = engine.Serialise(MakeAnalog(1001, -3.25), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.UNIT1.Voltage","Index":1001,"Value":-3.250000,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//BlockUnknownPoints is a KafkaPort option that uses IsMapped()
	CHECK(engine.IsMapped(MakeBinary(10, true), "Sender"));
	CHECK(engine.IsMapped(MakeAnalog(1000, 1), "Sender"));
	CHECK_FALSE(engine.IsMapped(MakeAnalog(1100, 1), "Sender")); //a unit that the site doesn't have
	CHECK_FALSE(engine.IsMapped(MakeBinary(11, true), "Sender"));
	CHECK_FALSE(engine.IsMapped(MakeAnalog(10, 1), "Sender")); //the same index, but a different type

	//Known behaviour: without BlockUnknownPoints, an unmapped event is still serialised, with the placeholders left in
	msg = engine.Serialise(MakeAnalog(1100, 1), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"<POINT:Site>.<POINT:Device>.<POINT:Name>","Index":1100,"Value":1.000000,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");
}

/*********************************************************************/
/*  ExampleConfig/Kafka-Route-By-Id                                   */
/*********************************************************************/

TEST_CASE(SUITE("Route-By-Id: points with the same type and index split by Source"))
{
	TranslationSettings s;
	s.DefaultChannel = "battery-setpoints";
	s.PointTranslationSource = SourceLookupMethod::SourcePort;
	s.Codecs["c"] = TemplateCodec(R"({"Id":"<POINT:Id>","Val":<PAYLOAD>})");
	s.DefaultPayloadCodec = "c";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [
		{"Index": 0, "Source": "ES00000001", "Id": "ES00000001.BatterySetPoint"},
		{"Index": 0, "Source": "ES00000002", "Id": "ES00000002.BatterySetPoint"}
	]})");
	REQUIRE(ptm.size() == 2);
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	//a consumer: null key, topic battery-setpoints
	for(const auto& [id, value] : {std::pair<std::string,int>{"ES00000001", 101}, {"ES00000002", 102}
	    })
	{
		INFO(id);
		const std::string msg = "{\"Id\":\""+id+".BatterySetPoint\",\"Val\":"+std::to_string(value)+"}";
		bool matched = false;
		auto event = engine.Deserialise("battery-setpoints", nullptr, 0, RawBytes(msg), msg.size(), &matched);
		CHECK(matched);
		REQUIRE(event);
		CHECK(event->GetEventType() == EventType::Analog);
		CHECK(event->GetIndex() == 0);
		CHECK(event->GetSourcePort() == id); //so a connection can route on EventSourceRestriction
		CHECK(event->GetPayload<EventType::Analog>() == value);
	}

	//an id that isn't in the point map: there's a deserialiser, but no point, so no event
	const std::string unknown = R"({"Id":"ES00000003.BatterySetPoint","Val":1})";
	bool matched = false;
	auto event = engine.Deserialise("battery-setpoints", nullptr, 0, RawBytes(unknown), unknown.size(), &matched);
	CHECK(matched);
	CHECK_FALSE(event);

	//another topic has no deserialiser
	const std::string known = R"({"Id":"ES00000001.BatterySetPoint","Val":1})";
	event = engine.Deserialise("other-topic", nullptr, 0, RawBytes(known), known.size(), &matched);
	CHECK_FALSE(matched);
	CHECK_FALSE(event);

	//producing: the SourcePort of the event is part of the point's identity
	auto msg = engine.Serialise(MakeAnalog(0, 101, "ES00000002"), "Whatever");
	CHECK(msg.Channel == "battery-setpoints");
	CHECK(Str(msg.Value) == R"({"Id":"ES00000002.BatterySetPoint","Val":101.000000})");
}

TEST_CASE(SUITE("Route-By-Id: a consumer for each id ignores the other's messages"))
{
	//As in opendatacon.sender.conf: no PointTranslationSource, and each consumer only has its own point
	TranslationSettings s;
	s.DefaultChannel = "battery-setpoints";
	s.Codecs["c"] = TemplateCodec(R"({"Id":"<POINT:Id>","Val":<PAYLOAD>})");
	s.DefaultPayloadCodec = "c";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [ {"Index": 0, "Id": "ES00000001.BatterySetPoint"} ]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);

	const std::string mine = R"({"Id":"ES00000001.BatterySetPoint","Val":101})";
	auto event = engine.Deserialise("battery-setpoints", nullptr, 0, RawBytes(mine), mine.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetPayload<EventType::Analog>() == 101.0);

	const std::string theirs = R"({"Id":"ES00000002.BatterySetPoint","Val":102})";
	CHECK_FALSE(engine.Deserialise("battery-setpoints", nullptr, 0, RawBytes(theirs), theirs.size()));
}

/*********************************************************************/
/*  The examples in the guide                                        */
/*********************************************************************/

TEST_CASE(SUITE("guide: a consumer of controls from another system's schema"))
{
	TranslationSettings s;
	s.DefaultChannel = "external-commands";
	ParseTranslationSettings(ParseJSON(R"({
		"Codecs" : { "commands" : {
			"Type" : "JSON",
			"Item" : {
				"tag" : "<POINT:Tag>",
				"device" : "<POINT:Device>",
				"point" : "<POINT:Name>",
				"command" : { "$Ref" : "command" },
				"seconds" : { "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 },
				"setpoint" : "<PAYLOAD:Value>"
			},
			"Fragments" : { "command" : {
				"$Field" : "<PAYLOAD:Code>", "$As" : "Map",
				"Map" : { "LATCH_ON" : "CLOSE", "CLOSE_PULSE_ON" : "CLOSE", "LATCH_OFF" : "OPEN", "PULSE_ON" : "PULSE", "TRIP_PULSE_ON" : "TRIP" },
				"MapRead" : { "CLOSE" : "LATCH_ON", "OPEN" : "LATCH_OFF", "PULSE" : "PULSE_ON", "TRIP" : "TRIP_PULSE_ON" }
			} },
			"PointIdentities" : [ ["Tag"], ["Device", "Name"] ]
		} },
		"DefaultPayloadCodec" : "commands"
	})"), s);
	auto ptm = ParsePTM(R"({
		"ControlRelayOutputBlock" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "Breaker", "Tag" : "BRK-01", "OnTimeMs" : 1000 } ],
		"AnalogOutputDouble64" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "PowerLimit", "Tag" : "PL-01" } ]
	})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Reverse);
	auto get = [&](const std::string& msg){ return engine.Deserialise("external-commands", nullptr, 0, RawBytes(msg), msg.size()); };

	//no tag: found by the device and the name. The on time is the point's field, and the rest the type's default
	auto event = get(R"({"device":"RTU1","point":"Breaker","command":"PULSE"})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::ControlRelayOutputBlock);
	auto crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.functionCode == ControlCode::PULSE_ON);
	CHECK(crob.count == 1);
	CHECK(crob.onTimeMS == 1000);
	CHECK(crob.offTimeMS == 100);
	CHECK(crob.status == CommandStatus::SUCCESS);

	//a tag, and the time in the message
	event = get(R"({"tag":"BRK-01","command":"CLOSE","seconds":2})");
	REQUIRE(event);
	crob = event->GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(crob.functionCode == ControlCode::LATCH_ON);
	CHECK(crob.onTimeMS == 2000);

	//a setpoint
	event = get(R"({"device":"RTU1","point":"PowerLimit","setpoint":5.5})");
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::AnalogOutputDouble64);
	CHECK(event->GetPayload<EventType::AnalogOutputDouble64>() == AOD(5.5, CommandStatus::SUCCESS));
	CHECK(event->GetQuality() == QualityFlags::ONLINE);

	//a command that isn't in the map is an error, and so is a point that isn't there
	CHECK_FALSE(get(R"({"device":"RTU1","point":"Breaker","command":"TOGGLE"})"));
	CHECK_FALSE(get(R"({"device":"RTU9","point":"Breaker","command":"OPEN"})"));
}

TEST_CASE(SUITE("guide: a producer of telemetry and controls"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({
		"DateTimeOptions" : { "Zone" : "UTC", "Format" : "%FT%TZ" },
		"Codecs" : {
			"telemetry" : {
				"Type" : "JSON", "RequiredParams" : ["Site"],
				"Envelope" : { "Site" : "<PARAM:Site>", "Count" : "<ITEMCOUNT>", "Points" : "<ITEMS>" },
				"Item" : {
					"Id" : "<POINT:Device>.<POINT:Name>", "Type" : "<EVENTTYPE>", "TypeId" : "<EVENTTYPE_ID>", "Time" : "<TIMESTAMP>", "EpochMs" : "<EPOCH_MS>",
					"Online" : "<QUALITY:ONLINE>", "Quality" : { "$Field" : "<QUALITY>", "$As" : "Integer" },
					"Unit" : { "$Field" : "<POINT:Unit>", "$IfAbsent" : "Null" }, "Value" : { "$Ref" : "value" }
				},
				"Fragments" : { "value" : { "$Switch" : "<EVENTTYPE>", "$Cases" : {
					"Binary" : { "$Field" : "<PAYLOAD>", "$As" : "Number" },
					"AnalogOutputDouble64" : { "Setpoint" : "<PAYLOAD:Value>", "Status" : "<PAYLOAD:Status>" } }, "$Default" : "<PAYLOAD>" } },
				"Fields" : [
					{ "$Field" : "<TIMESTAMP>", "$As" : "DateTime" },
					{ "$Alias" : "EPOCH_MS", "$Field" : "<TIMESTAMP>", "$As" : "Integer" },
					{ "$Alias" : "EVENTTYPE_ID", "$Field" : "<EVENTTYPE>", "$As" : "Integer" }
				]
			},
			"controls" : { "Type" : "CBOR", "OnRangeError" : "Error",
				"Item" : [ "<POINT:Device>", "<POINT:Name>",
					{ "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "LATCH_ON" : "CLOSE", "LATCH_OFF" : "OPEN", "PULSE_ON" : "PULSE" } },
					{ "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 }, "<TIMESTAMP>" ] },
			"point-key" : { "Type" : "Template", "Template" : "<PARAM:Site>/<POINT:Device>/<POINT:Name>", "RequiredParams" : ["Site"] }
		},
		"DefaultPayloadCodec" : { "Codec" : "telemetry", "Params" : { "Site" : "SITE1" } },
		"DefaultKeyCodec" : { "Codec" : "point-key", "Params" : { "Site" : "SITE1" } }
	})"), s);
	s.DefaultChannel = "site-telemetry";
	auto ptm = ParsePTM(R"({
		"Binary" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "BreakerClosed" } ],
		"Analog" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "Voltage", "Unit" : "kV" }, { "Index" : 1, "Device" : "RTU1", "Name" : "Frequency" } ],
		"AnalogOutputDouble64" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "PowerLimit", "Unit" : "MW" } ],
		"ControlRelayOutputBlock" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "Breaker", "Topic" : "site-controls", "PayloadCodec" : "controls" } ]
	})", [](const std::string& m, const Json::Value& e, PointTranslationEntry& pte){ if(m=="Topic"){pte.Channel=e[m].asString(); return true;} return false; });
	TestEngine engine(s, ptm, TranslationEngine::Direction::Forward);

	auto msg = engine.Serialise(MakeAnalog(0, 11.02), "");
	CHECK(msg.Channel == "site-telemetry");
	CHECK(Str(msg.Key) == "SITE1/RTU1/Voltage");
	auto json = ParseJSON(Str(msg.Value));
	CHECK(json["Site"].asString() == "SITE1");
	CHECK(json["Count"].asInt() == 1);
	REQUIRE(json["Points"].size() == 1);
	auto item = json["Points"][0];
	CHECK(item["Id"].asString() == "RTU1.Voltage");
	CHECK(item["Type"].asString() == "Analog");
	CHECK(item["TypeId"].asInt() == 3);
	CHECK(item["Time"].asString() == "2023-11-14T22:13:20.123Z");
	CHECK(item["EpochMs"].asUInt64() == TS);
	CHECK(item["Online"].asBool());
	CHECK(item["Quality"].asInt() == 1);
	CHECK(item["Unit"].asString() == "kV");
	CHECK(item["Value"].asDouble() == 11.02);

	//a point without a unit: null
	json = ParseJSON(Str(engine.Serialise(MakeAnalog(1, 50.01), "").Value));
	CHECK(json["Points"][0]["Unit"].isNull());
	CHECK(json["Points"][0].isMember("Unit"));
	//a binary is a number
	json = ParseJSON(Str(engine.Serialise(MakeBinary(0, true), "").Value));
	CHECK(json["Points"][0]["Value"].asInt() == 1);
	CHECK(json["Points"][0]["TypeId"].asInt() == 1);
	//a setpoint is its value and status
	auto ao = std::make_shared<EventInfo>(EventType::AnalogOutputDouble64, 0, "SrcPort", QualityFlags::ONLINE, TS);
	ao->SetPayload<EventType::AnalogOutputDouble64>(AOD(5.5, CommandStatus::SUCCESS));
	json = ParseJSON(Str(engine.Serialise(ao, "").Value));
	CHECK(json["Points"][0]["Value"]["Setpoint"].asDouble() == 5.5);
	CHECK(json["Points"][0]["Value"]["Status"].asString() == "SUCCESS");
	CHECK(json["Points"][0]["TypeId"].asInt() == 20);

	//a control: a compact CBOR array, to its own topic
	msg = engine.Serialise(MakeCROB(0, ControlCode::PULSE_ON, 1, 1000), "");
	CHECK(msg.Channel == "site-controls");
	CHECK(Str(msg.Key) == "SITE1/RTU1/Breaker");
	//85 64 "RTU1" 67 "Breaker" 65 "PULSE" f9 3c00 (1.0 s) 1b 0000018bcfe5687b
	CHECK(Hex(msg.Value) == "85" "6452545531" "67" "427265616b6572" "6550554c5345" "fa3f800000" "1b0000018bcfe5687b");
	//a code that's not in the map: the control isn't sent
	CHECK_THROWS(engine.Serialise(MakeCROB(0, ControlCode::TRIP_PULSE_ON, 1, 1000), ""));
}

/*********************************************************************/
/*  ExampleConfig/Sim-Kafka-JSON                                      */
/*********************************************************************/

TEST_CASE(SUITE("Sim-Kafka-JSON: the default CBOR both ways, with a point map"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({"DefaultPayloadCodec": "builtin:default-cbor"})"), s);
	s.DefaultChannel = "opendatacon";
	auto ptm = ParsePTM(R"({"Binary": [{"Index": 0}, {"Index": 1}, {"Index": 5}, {"Index": 6}], "Analog": [{"Range": {"Start": 0, "Stop": 3}}]})");
	TestEngine producer(s, ptm, TranslationEngine::Direction::Forward);
	TestEngine consumer(s, ptm, TranslationEngine::Direction::Reverse);

	for(auto event : {MakeBinary(5, true), MakeAnalog(2, 12.5)})
	{
		auto msg = producer.Serialise(event, "Sim");
		CHECK(msg.Channel == "opendatacon");
		bool matched = false;
		auto got = consumer.Deserialise(msg.Channel, msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), &matched);
		CHECK(matched);
		CheckSameEvent(got, event);
	}
}
