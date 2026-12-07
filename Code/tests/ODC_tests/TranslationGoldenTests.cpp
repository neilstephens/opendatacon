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
 *  Regression ("golden") tests that pin the byte-exact behaviour of the translation engine for the
 *  configurations that are in use, as documented in Docs/TranslationConfig.md.
 *
 *  They're here so that changes to the (de)serialisation internals (see Design/PayloadSerialisation/Plan.md)
 *  can be shown to be deliberate. If one of these fails after a change, either the change is a regression,
 *  or the config reference needs to be updated too.
 *
 *  Expected values were worked out independently of the code under test (eg. the CBOR bytes and the
 *  datetime/base64 text were produced with Python), not copied from its output.
 *  Where a test pins behaviour that is a known limitation, a comment says so.
 *
 *  The CBOR cases (and the legacy %e datetime ones) pin behaviour that is going to be changed on purpose,
 *  not preserved: CBOR isn't used anywhere yet, and the translation datetime options move to the chrono style
 *  (see Design/PayloadSerialisation/Plan.md, D15 and D16). Those tests get replaced with the new codec.
 */

#include <opendatacon/TranslationEngine.h>
#include <opendatacon/TemplateTranslation.h>
#include <opendatacon/CBORTranslation.h>
#include <catch.hpp>
#include <sstream>
#include <string>

using namespace odc;

#define SUITE(name) "TranslationGoldenTestSuite - " name

namespace
{
//2023-11-14T22:13:20.123Z
constexpr msSinceEpoch_t TS = 1700000000123ULL;

std::shared_ptr<EventInfo> MakeAnalog(size_t index, double value, const std::string& source = "SrcPort")
{
	auto event = std::make_shared<EventInfo>(EventType::Analog, index, source, QualityFlags::ONLINE, TS);
	event->SetPayload<EventType::Analog>(std::move(value));
	return event;
}

std::shared_ptr<EventInfo> MakeBinary(size_t index, bool value, const std::string& source = "SrcPort")
{
	auto event = std::make_shared<EventInfo>(EventType::Binary, index, source, QualityFlags::ONLINE, TS);
	event->SetPayload<EventType::Binary>(std::move(value));
	return event;
}

std::shared_ptr<EventInfo> MakeOctets(size_t index, const std::string& bytes)
{
	auto event = std::make_shared<EventInfo>(EventType::OctetString, index, "SrcPort", QualityFlags::ONLINE, TS);
	event->SetPayload<EventType::OctetString>(OctetStringBuffer(std::string(bytes)));
	return event;
}

std::string Str(const std::vector<uint8_t>& v)
{
	return std::string(v.begin(), v.end());
}

std::string Hex(const std::vector<uint8_t>& v)
{
	static const char* digits = "0123456789abcdef";
	std::string s;
	for(auto b : v)
	{
		s.push_back(digits[b >> 4]);
		s.push_back(digits[b & 0xF]);
	}
	return s;
}

Json::Value ParseJSON(const std::string& str)
{
	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(str);
	REQUIRE(Json::parseFromStream(builder, ss, &root, &errs));
	return root;
}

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

auto Bytes(const std::string& s)
{
	return reinterpret_cast<const uint8_t*>(s.data());
}
}

/*********************************************************************/
/*  Built-in defaults                                                */
/*********************************************************************/

TEST_CASE(SUITE("default template output"))
{
	TranslationSettings s;
	s.Config.DateTimeIsUTC = true;
	auto engine = TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward);

	//There's no point map entry, so the default point is used: default channel, empty literal key
	auto msg = engine->Serialise(MakeAnalog(7, 230.5), "Sender");
	CHECK(msg.Channel == "");
	CHECK(msg.Key.empty());
	CHECK_FALSE(msg.Deferred);

	//Analog payloads use std::to_string(double): always 6 decimal places.
	//<POINT:Name> isn't a field of this point, so the placeholder is left as it is.
	CHECK(Str(msg.Value) ==
		"\n{\n"
		"\t\"EventType\": \"Analog\",\n"
		"\t\"NumericEventType\": 3,\n"
		"\t\"Index\": 7,\n"
		"\t\"Description\": \"<POINT:Name>\",\n"
		"\t\"Timestamp\": 1700000000123,\n"
		"\t\"DateTime\": \"2023-11-14 22:13:20.123\",\n"
		"\t\"Quality\": \"|ONLINE|\",\n"
		"\t\"NumericQuality\": 1,\n"
		"\t\"Payload\": 230.500000,\n"
		"\t\"SourcePort\": \"SrcPort\",\n"
		"\t\"SenderName\": \"Sender\"\n"
		"}\n");

	//Binary payloads are 1 or 0 (std::to_string(bool)), not true/false
	auto bin = Str(engine->Serialise(MakeBinary(3, false), "Sender").Value);
	CHECK(bin.find("\t\"NumericEventType\": 1,\n") != std::string::npos);
	CHECK(bin.find("\t\"Payload\": 0,\n") != std::string::npos);
	bin = Str(engine->Serialise(MakeBinary(3, true), "Sender").Value);
	CHECK(bin.find("\t\"Payload\": 1,\n") != std::string::npos);
}

TEST_CASE(SUITE("default CBOR output"))
{
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::CBOR;
	auto engine = TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward);

	//The default structure is ["TIMESTAMP","EVENTTYPE_RAW","SOURCEPORT","INDEX","QUALITY_RAW","PAYLOAD"]
	//	9f                           array, indefinite length (ends with ff)
	//	1b 0000018bcfe5687b          uint64 1700000000123
	//	03                           3 (Analog)
	//	67 537263506f7274            "SrcPort"
	//	07                           7 (index)
	//	01                           1 (ONLINE)
	//	fa 43668000                  230.5 as a float32
	//	ff
	auto msg = engine->Serialise(MakeAnalog(7, 230.5), "Sender");
	CHECK(Hex(msg.Value) == "9f1b0000018bcfe5687b0367537263506f72740701fa43668000ff");

	//A double is written as a float32 when that's exact (230.5 and 1.0 are), and as a float64 when it isn't (0.1 isn't)
	CHECK(Hex(engine->Serialise(MakeAnalog(7, 1.0), "Sender").Value) == "9f1b0000018bcfe5687b0367537263506f72740701fa3f800000ff");
	CHECK(Hex(engine->Serialise(MakeAnalog(7, 0.1), "Sender").Value) == "9f1b0000018bcfe5687b0367537263506f72740701fb3fb999999999999aff");
}

TEST_CASE(SUITE("default CBOR round trip through the engine"))
{
	TranslationSettings s;
	s.TranslationMethod = EventTranslationMethod::CBOR;
	s.ClashDetection = KeyClashDetection::Dynamic; //so the default deserialiser handles messages that aren't from a mapped point
	auto engine = TranslationEngine::Create(s, {}, TranslationEngine::Direction::Both);

	auto msg = engine->Serialise(MakeAnalog(7, 230.5), "Sender");
	bool matched = false;
	auto event = engine->Deserialise(msg.Channel, nullptr, 0, msg.Value.data(), msg.Value.size(), &matched);
	CHECK(matched);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 7);
	CHECK(event->GetSourcePort() == "SrcPort");
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	CHECK(event->GetTimestamp() == TS);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
}

TEST_CASE(SUITE("CBOR structure with maps and literals"))
{
	//	bf                       map, indefinite length (ends with ff)
	//	64 74797065              "type"             66 416e616c6f67  "Analog"
	//	62 6174                  "at"               1b 0000018bcfe5687b
	//	65 76616c7565            "value"            fa 43668000
	//	67 76657273696f6e        "version"          01
	//	66 736f75726365          "source"           63 6f6463  "odc"
	CBORSerialiser ser(R"({"type":"EVENTTYPE","at":"TIMESTAMP","value":"PAYLOAD","version":1,"source":"odc"})");
	CHECK(Hex(ser.Serialise(MakeAnalog(7, 230.5), "", {})) ==
		"bf" "6474797065" "66416e616c6f67" "626174" "1b0000018bcfe5687b" "6576616c7565" "fa43668000"
		"6776657273696f6e" "01" "66736f75726365" "63" "6f6463" "ff");
}

TEST_CASE(SUITE("missing <POINT:> fields are written as literal placeholder text"))
{
	//Template: the placeholder is left as it is
	TemplateSerialiser tmpl("id=<POINT:Site><POINT:Device>", TranslationConfig());
	CHECK(Str(tmpl.Serialise(MakeAnalog(1, 1), "", {
		{"Site","S1"}
	})) == "id=S1<POINT:Device>");

	//CBOR: the value is the text "POINT:<name>", in an indefinite length array: 9f, then text(10) 6a "POINT:Name", then ff
	CBORSerialiser cbor(R"(["POINT:Name"])");
	CHECK(Hex(cbor.Serialise(MakeAnalog(1, 1), "", {})) == "9f6a504f494e543a4e616d65ff");
	//and when the field is there: 9f, text(2) 62 "ab", ff
	CHECK(Hex(cbor.Serialise(MakeAnalog(1, 1), "", {
		{"Name","ab"}
	})) == "9f626162ff");
}

TEST_CASE(SUITE("template payload text for each kind of payload"))
{
	TemplateSerialiser ser("<PAYLOAD>", TranslationConfig());
	auto Text = [&](const std::shared_ptr<EventInfo>& event){ return Str(ser.Serialise(event, "", {})); };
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

	//Known limitation: some payloads have no text form
	auto dbb = Make(EventType::DoubleBitBinary);
	dbb->SetPayload<EventType::DoubleBitBinary>(DBB{true, false});
	CHECK(Text(dbb) == "<no_string_representation>");
	auto status = Make(EventType::BinaryCommandEvent);
	status->SetPayload<EventType::BinaryCommandEvent>(CommandStatus::SUCCESS);
	CHECK(Text(status) == "<no_string_representation>");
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
		s.DefaultTemplate = tmpl;
		auto engine = TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward);
		INFO(fmt);
		CHECK(Str(engine->Serialise(MakeOctets(1, octets), "").Value) == expected);
	}

	//The default format is Base64
	TranslationSettings s;
	s.DefaultTemplate = tmpl;
	auto engine = TranslationEngine::Create(s, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(engine->Serialise(MakeOctets(1, octets), "").Value) == R"({"Value":"3q2+7wE="})");

	//Known limitation: the default template has <PAYLOAD> unquoted, so an octet string makes invalid JSON
	TranslationSettings d;
	auto default_engine = TranslationEngine::Create(d, {}, TranslationEngine::Direction::Forward);
	CHECK(Str(default_engine->Serialise(MakeOctets(1, octets), "").Value).find("\t\"Payload\": 3q2+7wE=,\n") != std::string::npos);
}

TEST_CASE(SUITE("deserialisation: what's required and the defaults"))
{
	TranslationConfig config;
	const KeyContext no_key;

	//Template: the event type and index are needed, unless the key or the <POINT:> fields say which point it is
	TemplateDeserialiser no_index("<EVENTTYPE>:<PAYLOAD>", config);
	std::string msg = "Analog:1.5";
	CHECK_FALSE(no_index.Deserialise(Bytes(msg), msg.size(), no_key));
	TemplateDeserialiser no_type("<INDEX>:<PAYLOAD>", config);
	msg = "5:1.5";
	CHECK_FALSE(no_type.Deserialise(Bytes(msg), msg.size(), no_key));

	//the payload is optional, and everything else is defaulted: quality is ONLINE, the time is now, there's no source
	TemplateDeserialiser minimal("<EVENTTYPE>/<INDEX>", config);
	msg = "Analog/5";
	const auto before = msSinceEpoch();
	auto event = minimal.Deserialise(Bytes(msg), msg.size(), no_key);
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
	TemplateDeserialiser spaced("<EVENTTYPE> / <INDEX>;", config);
	for(const auto& text : {"Analog/5;", "Analog / 5;", "Analog   /\t5;"})
	{
		INFO(text);
		msg = text;
		CHECK(spaced.Deserialise(Bytes(msg), msg.size(), no_key));
	}
	msg = "Analog/5;junk";
	CHECK_FALSE(spaced.Deserialise(Bytes(msg), msg.size(), no_key));
	msg = "Analog / 5";
	CHECK_FALSE(minimal.Deserialise(Bytes(msg), msg.size(), no_key)); //"Analog " isn't an event type
	//Known quirk: a captured number is parsed leniently, so text after it is ignored if the placeholder is last
	msg = "Analog/5 and more";
	event = minimal.Deserialise(Bytes(msg), msg.size(), no_key);
	REQUIRE(event);
	CHECK(event->GetIndex() == 5);

	//CBOR: the structure has to match exactly, and the payload is needed
	auto ser = std::make_shared<const CBORSerialiser>(R"(["EVENTTYPE_RAW","INDEX","PAYLOAD"])", config);
	CBORDeserialiser cbor(ser, config);
	auto bytes = ser->Serialise(MakeAnalog(5, 1.5), "", {});
	event = cbor.Deserialise(bytes.data(), bytes.size(), no_key);
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 5);
	CHECK(event->GetPayload<EventType::Analog>() == 1.5);
	//no quality or time in the structure: the quality is ONLINE, and the timestamp is 0 (not now, unlike Template)
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
	CHECK(event->GetTimestamp() == 0);

	auto no_payload = std::make_shared<const CBORSerialiser>(R"(["EVENTTYPE_RAW","INDEX"])", config);
	CBORDeserialiser cbor_no_payload(no_payload, config);
	bytes = no_payload->Serialise(MakeAnalog(5, 1.5), "", {});
	CHECK_FALSE(cbor_no_payload.Deserialise(bytes.data(), bytes.size(), no_key));

	//literals in the structure have to match too
	auto literal = std::make_shared<const CBORSerialiser>(R"(["v1","EVENTTYPE_RAW","INDEX","PAYLOAD"])", config);
	CBORDeserialiser cbor_literal(literal, config);
	bytes = literal->Serialise(MakeAnalog(5, 1.5), "", {});
	CHECK(cbor_literal.Deserialise(bytes.data(), bytes.size(), no_key));
	bytes[3] = '2'; //"v1" -> "v2"
	CHECK_FALSE(cbor_literal.Deserialise(bytes.data(), bytes.size(), no_key));
}

TEST_CASE(SUITE("legacy datetime formats: %e can be anywhere to produce, but only last to consume"))
{
	const DateTimeOptions legacy{"UTC", "%Y-%m-%dT%H:%M:%S.%eZ", DateTimeFormatStyle::Legacy};
	CHECK(since_epoch_to_datetime(TS, legacy) == "2023-11-14T22:13:20.123Z");
	//a template that deserialises can't have anything after the milliseconds
	CHECK_THROWS(datetime_to_since_epoch("2023-11-14T22:13:20.123Z", legacy));

	const DateTimeOptions suffix{"UTC", "%Y-%m-%dT%H:%M:%S.%e", DateTimeFormatStyle::Legacy};
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123", suffix) == TS);
}

TEST_CASE(SUITE("the documented way to consume a datetime with a trailing Z"))
{
	//This is the example in TranslationConfig.md
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({
		"DateTimeIsUTC" : true,
		"DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%e",
		"RegexEscapeTemplates" : false,
		"DefaultTemplate" : "\\{\"Id\":\"<POINT:Id>\",\"Val\":<PAYLOAD>,\"TS\":\"<DATETIME>[0-9]{3}Z\"\\}"
	})"), s);
	s.DefaultChannel = "c";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [{"Index": 4, "Id": "ES1.SetPoint"}]})");
	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Reverse);

	const std::string msg = R"({"Id":"ES1.SetPoint","Val":12.5,"TS":"2023-11-14T22:13:20.123456Z"})";
	auto event = engine->Deserialise("c", nullptr, 0, Bytes(msg), msg.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 4);
	CHECK(event->GetPayload<EventType::Analog>() == 12.5);
	CHECK(event->GetTimestamp() == TS);
}

TEST_CASE(SUITE("CBOR structures: a string at port level, inline JSON for a point"))
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({"DefaultCBORStructure": "[\"INDEX\"]", "DefaultKeyCBORStructure": "[\"EVENTTYPE\"]"})"), s);
	CHECK_THROWS(ParseTranslationSettings(ParseJSON(R"({"DefaultCBORStructure": ["INDEX"]})"), s));

	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [{"Index": 1, "CBORStructure": ["EVENTTYPE_RAW","INDEX","PAYLOAD"]}]})");
	s.TranslationMethod = EventTranslationMethod::CBOR;
	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Forward);
	//the point's structure
	CHECK(Hex(engine->Serialise(MakeAnalog(1, 1.0), "").Value) == "9f0301fa3f800000ff");
	//and the default structure for everything else
	CHECK(Hex(engine->Serialise(MakeAnalog(2, 1.0), "").Value) == "9f02ff");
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
		"DateTimeIsUTC" : true,
		"DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ",
		"DefaultTemplate" : "{\"Id\":\"<POINT:Site>.<POINT:Device>.<POINT:Name>\",\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"Quality\":<QUALITY_RAW>,\"Time\":\"<DATETIME>\"}"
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
	auto engine = TranslationEngine::Create(LayeredSettings(), KeepOverridden(ptm), TranslationEngine::Direction::Forward);

	//The datetime format ends in a literal Z after the milliseconds
	auto msg = engine->Serialise(MakeBinary(10, true), "Sender");
	CHECK(msg.Channel == "telemetry");
	CHECK(msg.Key.empty()); //no key
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH1.Open","Index":10,"Value":1,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	msg = engine->Serialise(MakeBinary(900, false), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH2.Fault","Index":900,"Value":0,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//analog values have 6 decimal places
	msg = engine->Serialise(MakeAnalog(50, 230.5), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.SWITCH1.Current","Index":50,"Value":230.500000,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//points in a block have the Device of the unit
	msg = engine->Serialise(MakeAnalog(1001, -3.25), "Sender");
	CHECK(Str(msg.Value) == R"({"Id":"SITE1.UNIT1.Voltage","Index":1001,"Value":-3.250000,"Quality":1,"Time":"2023-11-14T22:13:20.123Z"})");

	//BlockUnknownPoints is a KafkaPort option that uses IsMapped()
	CHECK(engine->IsMapped(MakeBinary(10, true), "Sender"));
	CHECK(engine->IsMapped(MakeAnalog(1000, 1), "Sender"));
	CHECK_FALSE(engine->IsMapped(MakeAnalog(1100, 1), "Sender")); //a unit that the site doesn't have
	CHECK_FALSE(engine->IsMapped(MakeBinary(11, true), "Sender"));
	CHECK_FALSE(engine->IsMapped(MakeAnalog(10, 1), "Sender")); //the same index, but a different type

	//Known behaviour: without BlockUnknownPoints, an unmapped event is still serialised, with the placeholders left in
	msg = engine->Serialise(MakeAnalog(1100, 1), "Sender");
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
	s.DefaultTemplate = R"({"Id":"<POINT:Id>","Val":<PAYLOAD>})";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [
		{"Index": 0, "Source": "ES00000001", "Id": "ES00000001.BatterySetPoint"},
		{"Index": 0, "Source": "ES00000002", "Id": "ES00000002.BatterySetPoint"}
	]})");
	REQUIRE(ptm.size() == 2);
	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Both);

	//a consumer: null key, topic battery-setpoints
	for(const auto& [id, value] : {std::pair<std::string,int>{"ES00000001", 101}, {"ES00000002", 102}
	    })
	{
		INFO(id);
		const std::string msg = "{\"Id\":\""+id+".BatterySetPoint\",\"Val\":"+std::to_string(value)+"}";
		bool matched = false;
		auto event = engine->Deserialise("battery-setpoints", nullptr, 0, Bytes(msg), msg.size(), &matched);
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
	auto event = engine->Deserialise("battery-setpoints", nullptr, 0, Bytes(unknown), unknown.size(), &matched);
	CHECK(matched);
	CHECK_FALSE(event);

	//another topic has no deserialiser
	const std::string known = R"({"Id":"ES00000001.BatterySetPoint","Val":1})";
	event = engine->Deserialise("other-topic", nullptr, 0, Bytes(known), known.size(), &matched);
	CHECK_FALSE(matched);
	CHECK_FALSE(event);

	//producing: the SourcePort of the event is part of the point's identity
	auto msg = engine->Serialise(MakeAnalog(0, 101, "ES00000002"), "Whatever");
	CHECK(msg.Channel == "battery-setpoints");
	CHECK(Str(msg.Value) == R"({"Id":"ES00000002.BatterySetPoint","Val":101.000000})");
}

TEST_CASE(SUITE("Route-By-Id: a consumer for each id ignores the other's messages"))
{
	//As in opendatacon.sender.conf: no PointTranslationSource, and each consumer only has its own point
	TranslationSettings s;
	s.DefaultChannel = "battery-setpoints";
	s.DefaultTemplate = R"({"Id":"<POINT:Id>","Val":<PAYLOAD>})";
	PointTranslationMap ptm;
	AddPTMLayer(ptm, R"({"Analog": [ {"Index": 0, "Id": "ES00000001.BatterySetPoint"} ]})");
	auto engine = TranslationEngine::Create(s, ptm, TranslationEngine::Direction::Reverse);

	const std::string mine = R"({"Id":"ES00000001.BatterySetPoint","Val":101})";
	auto event = engine->Deserialise("battery-setpoints", nullptr, 0, Bytes(mine), mine.size());
	REQUIRE(event);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetPayload<EventType::Analog>() == 101.0);

	const std::string theirs = R"({"Id":"ES00000002.BatterySetPoint","Val":102})";
	CHECK_FALSE(engine->Deserialise("battery-setpoints", nullptr, 0, Bytes(theirs), theirs.size()));
}
