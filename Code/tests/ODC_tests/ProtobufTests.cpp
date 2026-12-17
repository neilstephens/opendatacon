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
 * ProtobufTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * ProtobufTests.cpp
 *
 *  Tests for the Protobuf codec. The expected bytes were made by Google's Python protobuf (see generate.sh), not by the code under test.
 */

#include "../TranslationTestHelpers.h"
#include "protobuf/fixtures.h"
#include <catch.hpp>

using namespace odc;
using namespace odctest;

#define SUITE(name) "ProtobufTestSuite - " name

namespace
{
const std::string DIR = ODC_PROTOBUF_TEST_DIR;

std::string Bytes_(const unsigned char* data, size_t size)
{
	return std::string(reinterpret_cast<const char*>(data), size);
}
#define FIXTURE(name) Bytes_(name ## _bytes, sizeof(name ## _bytes))

Json::Value Codec(const std::string& body, const std::string& message = "acme.telemetry.v1.Reading")
{
	return ParseJSON(R"({"Type": "Protobuf", "DescriptorSet": ")" + DIR + R"(/telemetry.desc", "Message": ")" + message + R"(", )" + body + "}");
}

//The reading that generate.sh makes
const char* READING_ITEM = R"("Item": {
	"point": {"site": "<POINT:Site>", "name": "<POINT:Name>"},
	"time": "<TIMESTAMP>",
	"quality": "<QUALITY>",
	"seq": "<DYN:seq>",
	"analog_value": "<PAYLOAD>",
	"tags": ["a", "bc"],
	"delta": -3,
	"mode": "AUTO",
	"raw": {"$Field": "<POINT:Raw>", "$As": "Bytes"},
	"count": -7
})";

std::vector<uint8_t> FromHex(const std::string& hex)
{
	std::vector<uint8_t> out;
	for(size_t i = 0; i + 1 < hex.size(); i += 2)
		out.push_back(static_cast<uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
	return out;
}
}

TEST_CASE(SUITE("A reading is the bytes that Google's library makes"))
{
	SerialiserHarness ser(Codec(READING_ITEM).toStyledString());
	const auto bytes = ser.Serialise(MakeAnalog(3, 230.5), "", {
		{"Site", "S1"}, {"Name", "Voltage"}, {"Raw", "ab"}
	}, {
		{"seq", Value(int64_t(5))}
	});
	CHECK(Hex(std::vector<uint8_t>(bytes.begin(), bytes.end())) == Hex(std::vector<uint8_t>(reading_bytes, reading_bytes + sizeof(reading_bytes))));
}

TEST_CASE(SUITE("A message is read, with the point found from its fields"))
{
	TranslationSettings s;
	s.Codecs["pb"] = Codec(std::string(READING_ITEM) + R"(, "PointIdentities": [["Site", "Name"]])");
	s.DefaultPayloadCodec = "pb";
	s.DefaultChannel = "c";
	auto ptm = ParsePTM(R"({"Analog": [{"Index": 3, "Site": "S1", "Name": "Voltage", "Raw": "ab"}]})");
	TestEngine engine(s, ptm, TranslationEngine::Direction::Both);

	const auto message = FIXTURE(reading);
	bool matched = false;
	auto event = engine.Deserialise("c", nullptr, 0, RawBytes(message), message.size(), &matched);
	INFO((engine.Errors.empty() ? std::string("no error") : engine.Errors.front()));
	REQUIRE(event);
	CHECK(matched);
	CHECK(event->GetIndex() == 3);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
	CHECK(event->GetTimestamp() == TS);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);

	//and back to the same bytes
	auto out = engine.Serialise(MakeAnalog(3, 230.5), "", "", {
		{"seq", Value(int64_t(5))}
	});
	CHECK(Str(out.Value) == message);
}

TEST_CASE(SUITE("Presence: an optional field that isn't set isn't written, and one that is set to zero is"))
{
	SerialiserHarness ser(Codec(R"("Item": {"seq": "<DYN:seq>", "quality": "<QUALITY>"})").toStyledString());
	//quality 1 = field 3 (0x18 0x01); no seq
	CHECK(Hex(ser.SerialiseBytes(MakeAnalog(1, 1))) == "1801");
	//seq 0 is written (0x20 0x00): it has presence
	CHECK(Hex(ser.SerialiseBytes(MakeAnalog(1, 1), "", {}, {
		{"seq", Value(int64_t(0))}
	})) == "18012000");
}

TEST_CASE(SUITE("A batch: an envelope with the events as its repeated field"))
{
	SerialiserHarness ser(Codec(R"("Envelope": {"batch_id": "<DYN:id>", "readings": "<ITEMS>"},
		"Item": {"quality": "<QUALITY>", "seq": "<DYN:seq>", "analog_value": "<PAYLOAD>"})",
		"acme.telemetry.v1.Batch").toStyledString());
	std::vector<SerialiseContext> items;
	items.push_back(ser.Context(MakeAnalog(1, 1.5)));
	items.push_back(ser.Context(MakeAnalog(2, 2.5), "", {}, {
		{"seq", Value(int64_t(0))}
	}));
	ser.Out.clear();
	ser.FeedBatch(items, {
		{"id", Value(int64_t(9))}
	});
	REQUIRE(ser.Out.size() == 1);
	CHECK(Hex(ser.Out[0].Payload) == Hex(std::vector<uint8_t>(batch_bytes, batch_bytes + sizeof(batch_bytes))));
}

TEST_CASE(SUITE("Framing"))
{
	const std::string layout = R"("Item": {"quality": "<QUALITY>"})";
	//the Confluent header: magic byte, the schema id (big endian) and the message indexes ([0] is a single byte)
	{
		SerialiserHarness ser(Codec(layout + R"(, "Framing": {"Type": "ConfluentSchemaRegistry", "SchemaId": 42})").toStyledString());
		CHECK(Hex(ser.SerialiseBytes(MakeAnalog(1, 1))) == "00" "0000002a" "00" "1801");
	}
	{
		SerialiserHarness ser(Codec(layout + R"(, "Framing": {"Type": "ConfluentSchemaRegistry", "SchemaId": 258, "MessageIndexes": [1, 2]})").toStyledString());
		//the count (2) and the indexes, zigzag varints: 04 02 04
		CHECK(Hex(ser.SerialiseBytes(MakeAnalog(1, 1))) == "00" "00000102" "04" "02" "04" "1801");
	}
	{
		SerialiserHarness ser(Codec(layout + R"(, "Framing": {"Type": "LengthPrefix"})").toStyledString());
		CHECK(Hex(ser.SerialiseBytes(MakeAnalog(1, 1))) == "02" "1801");
	}
	CHECK_THROWS_WITH(SerialiserHarness(Codec(layout + R"(, "Framing": {"Type": "ConfluentSchemaRegistry"})").toStyledString()), Catch::Contains("SchemaId"));
	CHECK_THROWS_WITH(SerialiserHarness(Codec(layout + R"(, "Framing": {"Type": "Other"})").toStyledString()), Catch::Contains("Other"));
}

TEST_CASE(SUITE("Reading a framed message checks the header"))
{
	DeserialiserHarness des(Codec(R"("Item": {"quality": "<QUALITY>", "analog_value": "<PAYLOAD>"}, "Framing": {"Type": "ConfluentSchemaRegistry", "SchemaId": 42})").toStyledString());
	KeyContext key;
	PointIdentity id;
	id.Type = EventType::Analog;
	id.Index = 1;
	key.Hint = id;
	CHECK_NOTHROW(des.Deserialise(FromHex("00" "0000002a" "00" "1801" "29" "000000000000f83f"), key));
	CHECK_THROWS_WITH(des.Deserialise(FromHex("01" "0000002a" "00" "1801"), key), Catch::Contains("magic"));
	CHECK_THROWS_WITH(des.Deserialise(FromHex("00" "00000007" "00" "1801"), key), Catch::Contains("schema id"));
	CHECK_THROWS_WITH(des.Deserialise(FromHex("00" "0000002a" "02" "02" "1801"), key), Catch::Contains("indexes"));
	CHECK_THROWS(des.Deserialise(FromHex("00" "0000"), key));
}

TEST_CASE(SUITE("Config errors are found when the codec is made"))
{
	auto make = [](const std::string& body, const std::string& message = "acme.telemetry.v1.Reading"){ return SerialiserHarness(Codec(body, message).toStyledString()); };
	CHECK_THROWS_WITH(make(R"("Item": {"nope": "<INDEX>"})"), Catch::Contains("no field 'nope'"));
	CHECK_THROWS_WITH(make(R"("Item": {"point": {"colour": "<INDEX>"}})"), Catch::Contains("Point has no field 'colour'"));
	CHECK_THROWS_WITH(make(R"("Item": {"quality": {"x": 1}})"), Catch::Contains("not a message field"));
	CHECK_THROWS_WITH(make(R"("Item": {"point": ["a"]})"), Catch::Contains("isn't a repeated field"));
	CHECK_THROWS_WITH(make(R"("Item": {"quality": "<QUALITY>"})", "acme.telemetry.v1.Nothing"), Catch::Contains("no message called"));
	CHECK_THROWS_WITH(make(R"("Fragments": {})"), Catch::Contains("Item"));
	CHECK_THROWS_WITH(SerialiserHarness(R"({"Type": "Protobuf", "Message": "x", "Item": {}})"), Catch::Contains("DescriptorSet"));
	CHECK_THROWS_WITH(SerialiserHarness(R"({"Type": "Protobuf", "DescriptorSet": "/no/such/file.desc", "Message": "x", "Item": {}})"), Catch::Contains("Can't read"));
	CHECK_THROWS_WITH(SerialiserHarness(R"({"Type": "Protobuf", "DescriptorSet": ")" + DIR + R"(/telemetry.proto", "Message": "x", "Item": {}})"), Catch::Contains("descriptor"));
	//a field in a fragment, a case or a default is checked too
	CHECK_THROWS_WITH(make(R"("Item": {"point": {"$Ref": "p"}}, "Fragments": {"p": {"zzz": 1}})"), Catch::Contains("zzz"));
	CHECK_THROWS_WITH(make(R"("Item": {"$Switch": "<EVENTTYPE>", "$Cases": {"Analog": {"bad": 1}}})"), Catch::Contains("bad"));
}

TEST_CASE(SUITE("A value that doesn't fit the field is an error for that event"))
{
	SerialiserHarness ser(Codec(R"("Item": {"count": "<INDEX>", "quality": "<INDEX>"})").toStyledString());
	CHECK(Hex(ser.SerialiseBytes(MakeAnalog(3, 1))) == "1803" "6003");
	CHECK_THROWS_WITH(ser.Serialise(MakeAnalog(3000000000ULL, 1)), Catch::Contains("32 bit"));
	//an enum by name, and a name that isn't one
	SerialiserHarness modes(Codec(R"("Item": {"mode": "<POINT:Mode>"})").toStyledString());
	CHECK(Hex(modes.SerialiseBytes(MakeAnalog(1, 1), "", {
		{"Mode", "MANUAL"}
	})) == "5002");
	CHECK_THROWS_WITH(modes.Serialise(MakeAnalog(1, 1), "", {
		{"Mode", "FAST"}
	}), Catch::Contains("FAST"));
}

TEST_CASE(SUITE("A message that isn't protobuf is an error"))
{
	DeserialiserHarness des(Codec(R"("Item": {"quality": "<QUALITY>"})").toStyledString());
	CHECK_THROWS(des.Deserialise(FromHex("ffffff"), KeyContext()));
}

/*********************************************************************/
/*  Sparkplug B: the built-in codecs                                  */
/*********************************************************************/

namespace
{
TranslationSettings SparkplugSettings()
{
	TranslationSettings s;
	ParseTranslationSettings(ParseJSON(R"({
		"DefaultPayloadCodec": "builtin:sparkplug_b",
		"DefaultKeyCodec": {"Codec": "builtin:sparkplug_b-topic", "Params": {"Group": "Plant1", "Node": "odc-01"}}
	})"), s);
	s.DefaultChannel = "spBv1.0";
	return s;
}
const char* SPB_POINTS = R"({"Analog": [{"Index": 0, "Device": "RTU7", "Name": "Pump/Speed", "Alias": "10", "DataType": "Double", "DataTypeId": "10"}]})";
}

TEST_CASE(SUITE("Sparkplug B: birth and data messages for a point"))
{
	TestEngine engine(SparkplugSettings(), ParsePTM(SPB_POINTS), TranslationEngine::Direction::Forward);
	REQUIRE(engine.Engine->PayloadVariants({"", 0, EventType::Analog}) == std::set<std::string>{"birth", "data", "death", "nbirth", "ncmd"});
	const auto contains = [](const std::vector<uint8_t>& message, const unsigned char* part, size_t size)
				    {
					    return std::search(message.begin(), message.end(), part, part + size) != message.end();
				    };

	auto birth = engine.Serialise(MakeAnalog(0, 230.5), "", "birth", {
		{"seq", Value(int64_t(0))}
	});
	CHECK(Str(birth.Key) == "spBv1.0/Plant1/DBIRTH/odc-01/RTU7");
	CHECK(birth.Variant == "birth");
	CHECK(contains(birth.Value, spb_birth_metric_bytes, sizeof(spb_birth_metric_bytes)));

	auto data = engine.Serialise(MakeAnalog(0, 230.5), "", "data", {
		{"seq", Value(int64_t(1))}
	});
	CHECK(Str(data.Key) == "spBv1.0/Plant1/DDATA/odc-01/RTU7");
	CHECK(contains(data.Value, spb_data_metric_bytes, sizeof(spb_data_metric_bytes)));
	CHECK(data.Value.size() < birth.Value.size());
}

TEST_CASE(SUITE("Sparkplug B: a data message from another implementation is read, with the point found by its alias"))
{
	//a consumer doesn't know the topics in advance (devices come and go), so the default deserialiser finds the point by its alias
	auto settings = SparkplugSettings();
	settings.ClashDetection = KeyClashDetection::Dynamic;
	TestEngine engine(settings, ParsePTM(SPB_POINTS), TranslationEngine::Direction::Reverse);
	const auto message = FIXTURE(spb_ndata);
	bool matched = false;
	auto event = engine.Deserialise("spBv1.0", reinterpret_cast<const uint8_t*>("spBv1.0/Plant1/DDATA/odc-01/RTU7"), 32, RawBytes(message), message.size(), &matched);
	INFO((engine.Errors.empty() ? std::string("no error") : engine.Errors.front()));
	REQUIRE(event);
	CHECK(event->GetEventType() == EventType::Analog);
	CHECK(event->GetIndex() == 0);
	CHECK(event->GetPayload<EventType::Analog>() == 230.5);
	CHECK(event->GetTimestamp() == TS);
	CHECK(event->GetQuality() == QualityFlags::ONLINE);
}

TEST_CASE(SUITE("Sparkplug B: an Int32 is its bits, in the unsigned field"))
{
	auto s = SparkplugSettings();
	TestEngine engine(s, ParsePTM(R"({"Counter": [{"Index": 5, "Device": "RTU7", "Name": "Count", "DataType": "Int32", "DataTypeId": "3"}]})"), TranslationEngine::Direction::Forward);
	auto event = std::make_shared<EventInfo>(EventType::Counter, 5, "SrcPort", QualityFlags::ONLINE, TS);
	event->SetPayload<EventType::Counter>(uint32_t(42));
	auto birth = engine.Serialise(event, "", "birth", {
		{"seq", Value(int64_t(0))}
	});
	//the metric has "name" 'Count', datatype 3 and int_value 42 (field 10 = 0x50)
	const std::string text = Str(birth.Value);
	CHECK(text.find("Count") != std::string::npos);
	CHECK(text.find(std::string("\x50\x2a", 2)) != std::string::npos);
}

TEST_CASE(SUITE("Sparkplug B: the node's messages have no events, only an envelope, and are made from any point's event"))
{
	auto settings = SparkplugSettings();
	settings.ClashDetection = KeyClashDetection::Dynamic;
	TestEngine engine(settings, ParsePTM(SPB_POINTS), TranslationEngine::Direction::Both);

	struct Node { const char* Variant; const char* Topic; DynamicFields Dyn; const char* Metric; };
	const std::vector<Node> nodes =
	{
		{"nbirth", "spBv1.0/Plant1/NBIRTH/odc-01", {
			 {"seq", Value(int64_t(0))}, {"bdSeq", Value(int64_t(7))}
		 }, "Node Control/Rebirth"},
		{"death", "spBv1.0/Plant1/NDEATH/odc-01", {
			 {"bdSeq", Value(int64_t(7))}
		 }, "bdSeq"},
		{"ncmd", "spBv1.0/Plant1/NCMD/odc-01", {
			 {"rebirth", Value(true)}
		 }, "Node Control/Rebirth"},
	};
	for(const auto& node : nodes)
	{
		INFO(node.Variant);
		auto message = engine.Serialise(MakeAnalog(0, 1.0), "", node.Variant, node.Dyn);
		CHECK(Str(message.Key) == node.Topic);
		CHECK(Str(message.Value).find(node.Metric) != std::string::npos);

		//read with the variant: no events, the values of the envelope
		engine.Events.clear();
		engine.Errors.clear();
		DoneWaiter waiter;
		REQUIRE(engine.Engine->FeedPayload(message.Channel, message.Key.data(), message.Key.size(), message.Value.data(), message.Value.size(), node.Variant, nullptr, waiter.Callback()));
		waiter.Wait();
		INFO((engine.Errors.empty() ? std::string("no error") : engine.Errors.front()));
		REQUIRE(engine.Events.size() == 1);
		CHECK(engine.Events[0].Items.empty());
		CHECK(engine.Events[0].Envelope.size() == node.Dyn.size());
		for(const auto& dyn : node.Dyn)
		{
			const std::string& name = dyn.first;
			auto found = std::find_if(engine.Events[0].Envelope.begin(), engine.Events[0].Envelope.end(), [&](const auto& d){ return d.first == name; });
			REQUIRE(found != engine.Events[0].Envelope.end());
			CHECK(ValueToText(found->second, ConvContext{}) == ValueToText(dyn.second, ConvContext{})); //(an unsigned field gives an unsigned value)
		}
	}
}

TEST_CASE(SUITE("Sparkplug B: bdSeq is an Int64 (datatype 4), as the specification has it"))
{
	auto settings = SparkplugSettings();
	settings.ClashDetection = KeyClashDetection::Dynamic;
	TestEngine engine(settings, ParsePTM(SPB_POINTS), TranslationEngine::Direction::Both);
	for(const char* variant : {"death", "nbirth"})
	{
		INFO(variant);
		auto message = engine.Serialise(MakeAnalog(0, 1.0), "", variant, {
			{"seq", Value(int64_t(0))}, {"bdSeq", Value(int64_t(7))}
		});
		//the datatype (field 4) is 4, then the long_value (field 11) is 7
		CHECK(Str(message.Value).find(std::string("bdSeq") + std::string("\x20\x04\x58\x07", 4)) != std::string::npos);
	}
}

TEST_CASE(SUITE("A fragment that refers to itself is an error, not a crash"))
{
	CHECK_THROWS_WITH(SerialiserHarness(Codec(R"("Fragments": {"a": {"$Ref": "a"}}, "Item": {"point": {"$Ref": "a"}})").toStyledString()),
		Catch::Contains("refers to itself"));
}

TEST_CASE(SUITE("Bad framing and descriptor sets are errors"))
{
	CHECK_THROWS(SerialiserHarness(Codec(R"("Item": {"quality": "<QUALITY>"}, "Framing": {"Type": "ConfluentSchemaRegistry", "SchemaId": 1, "MessageIndexes": []})").toStyledString()));
	//a descriptor set that stops part way through a field
	const auto path = DIR + "/truncated.desc";
	{
		std::ifstream in(DIR + "/telemetry.desc", std::ios::binary);
		std::string bytes((std::istreambuf_iterator<char>(in)), {});
		std::ofstream(path, std::ios::binary) << bytes.substr(0, bytes.size() / 2);
	}
	CHECK_THROWS(SerialiserHarness(R"({"Type": "Protobuf", "DescriptorSet": ")" + path + R"(", "Message": "acme.telemetry.v1.Reading", "Item": {"quality": "<QUALITY>"}})"));
	std::remove(path.c_str());
}
