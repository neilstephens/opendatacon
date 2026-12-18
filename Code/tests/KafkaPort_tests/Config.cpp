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
 * Config.cpp
 *
 *  Author: Neil Stephens
 */
/*
 *  Tests of the translation config of the ports. They don't need a Kafka cluster,
 *  because they only construct and Build() the ports
 */
#include "Helpers.h"
#include "../PortLoader.h"
#include <catch.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <json/json.h>
#include <opendatacon/Translation.h>
#include <sstream>

#define SUITE(name) "KafkaPortConfigTestSuite - " name

namespace
{
Json::Value ParseConf(const std::string& str)
{
	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(str);
	REQUIRE(Json::parseFromStream(builder, ss, &root, &errs));
	return root;
}

//Files for the tests, in a directory of their own (so that tests running at the same time don't use each other's)
const std::filesystem::path& TempDir()
{
	struct Dir
	{
		std::filesystem::path Path = std::filesystem::temp_directory_path() / ("odc_kafka_config_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		Dir() { std::filesystem::create_directories(Path); }
		~Dir() { std::error_code ec; std::filesystem::remove_all(Path, ec); }
	};
	static const Dir dir;
	return dir.Path;
}

//Make a port, and Build() it. Returns whether Build() succeeded
//	If file_conf isn't empty, it's written to a file that the port reads before applying conf_str as its overrides
//	(like a shared base config with per-port ConfOverrides)
//	If it fails, error is what the failure has to say
bool TryBuild(const std::string& PortType, const std::string& conf_str, const std::string& file_conf = "", const std::string& error = "")
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("KafkaPort"));
	REQUIRE(portlib);

	std::filesystem::path conf_file;
	if(!file_conf.empty())
	{
		static int file_count = 0;
		conf_file = TempDir() / ("config_"+std::to_string(++file_count)+".conf");
		std::ofstream(conf_file) << file_conf;
	}

	bool built = false;
	{
		newptr newPort = GetPortCreator(portlib, PortType);
		REQUIRE(newPort);
		delptr deletePort = GetPortDestroyer(portlib, PortType);
		REQUIRE(deletePort);

		const auto conf = ParseConf(conf_str);
		std::shared_ptr<DataPort> PUT;
		try
		{
			//(a bad option fails the port's creation: the application makes a null port instead)
			PUT = std::shared_ptr<DataPort>(newPort("PortUnderTest", conf_file.string(), conf), deletePort);
			PUT->Build();
			built = true;
		}
		catch(const std::exception& e)
		{
			//(it has to fail for the reason that the test is about)
			INFO(e.what());
			if(!error.empty())
				CHECK(std::string(e.what()).find(error) != std::string::npos);
		}
	}
	if(!conf_file.empty())
		std::filesystem::remove(conf_file);
	TestTearDown();
	UnLoadModule(portlib);
	return built;
}
}

TEST_CASE(SUITE("A config with codecs builds"))
{
	const std::string conf = R"({
		"DefaultTopic": "mytopic",
		"Codecs": {
			"text": {"Type": "Template", "Template": "<INDEX>,<EVENTTYPE>,<PAYLOAD>"},
			"compact": {"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>", "<PAYLOAD>"], "Fields": [{"$Field": "<EVENTTYPE>", "$As": "Integer"}]},
			"structured": {"Type": "JSON", "Item": {"i": "<INDEX>", "v": "<PAYLOAD>"}}
		},
		"DefaultPayloadCodec": "text",
		"DefaultKeyCodec": {"Type": "Literal", "Value": "mykey"},
		"OctetStringFormat": "Hex",
		"DateTimeOptions": {"Zone": "UTC", "Format": "%Y-%m-%d"},
		"PointTranslationSource": "SenderName",
		"BlockUnknownPoints": true,
		"PointTranslationMap": {
			"Analog": [
				{"Index": 1, "Topic": "other", "KeyCodec": {"Type": "Literal", "Value": "k1"}, "PayloadCodec": "structured", "Description": "a point"},
				{"Range": {"Start": 5, "Stop": 9}, "Source": "Snd", "PayloadCodec": "compact"}
			]
		}
	})";
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));
}

TEST_CASE(SUITE("A consumer with enable.auto.commit builds: the port ignores it"))
{
	CHECK(TryBuild("KafkaConsumer", R"({"NativeKafkaProperties": {"enable.auto.commit": "true"}})"));
}

TEST_CASE(SUITE("A bad option stops the port, as a bad codec does"))
{
	for(const char* type : {"KafkaProducer", "KafkaConsumer"})
	{
		INFO(type);
		CHECK_FALSE(TryBuild(type, R"({"KeyClashDetection": "Sometimes"})", "", "Unknown KeyClashDetection"));
		CHECK_FALSE(TryBuild(type, R"({"PointTranslationSource": "Nowhere"})", "", "Unknown PointTranslationSource"));
		CHECK_FALSE(TryBuild(type, R"({"OctetStringFormat": "Octal"})", "", "Unknown OctetStringFormat"));
		CHECK_FALSE(TryBuild(type, R"({"OnRangeError": "Panic"})", "", "Unknown OnRangeError"));
		CHECK_FALSE(TryBuild(type, R"({"ServerType": "SOMETIMES"})", "", "Invalid KafkaPort ServerType"));
		CHECK_FALSE(TryBuild(type, R"({"MaxRecordsInFlight": 0})", "", "MaxRecordsInFlight has to be at least 1"));
		CHECK_FALSE(TryBuild(type, R"({"NativeKafkaProperties": {"x": [1]}})", "", "has to be a string, number or boolean"));
	}
}

TEST_CASE(SUITE("No config builds"))
{
	CHECK(TryBuild("KafkaProducer", "{}"));
	CHECK(TryBuild("KafkaConsumer", "{}"));
}

TEST_CASE(SUITE("Config errors stop the port building"))
{
	//a codec that doesn't exist, a type that doesn't exist, and a codec that's missing a parameter
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"DefaultPayloadCodec": "nothing"})", "", "no codec called 'nothing'"));
	CHECK_FALSE(TryBuild("KafkaConsumer", R"({"DefaultPayloadCodec": "nothing"})", "", "no codec called 'nothing'"));
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"DefaultPayloadCodec": {"Type": "Fax"}})", "", "no codec type 'Fax'"));
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"Codecs": {"c": {"Type": "Template", "Template": "<PARAM:Site>", "RequiredParams": ["Site"]}}, "DefaultPayloadCodec": "c"})", "", "'Site' is required"));
	CHECK(TryBuild("KafkaProducer", R"({"Codecs": {"c": {"Type": "Template", "Template": "<PARAM:Site>", "RequiredParams": ["Site"]}}, "DefaultPayloadCodec": {"Codec": "c", "Params": {"Site": "S1"}}})"));
	//a point with a codec that doesn't exist
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"PointTranslationMap": {"Analog": [{"Index": 1, "PayloadCodec": "nothing"}]}})", "", "no codec called 'nothing'"));
	//a bad layout
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"Codecs": {"c": {"Type": "JSON", "Item": {"a": {"$Bad": 1}}}}, "DefaultPayloadCodec": "c"})", "", "Unknown directive"));
}

TEST_CASE(SUITE("The retired options are ignored"))
{
	//with no compatibility mode, and no detection, a port with only the old options is the default port
	const std::string old = R"({
		"TranslationMethod": "Template", "DefaultTemplate": "x", "KeyTranslationMethod": "Template", "DefaultKeyTemplate": "<INDEX>",
		"DateTimeFormat": "%Y", "DateTimeIsUTC": true, "DefaultCBORStructure": "[\"INDEX\"]",
		"PointTranslationMap": {"Analog": [{"Index": 1, "Template": "y", "Key": "k"}]}
	})";
	CHECK(TryBuild("KafkaProducer", old));
	CHECK(TryBuild("KafkaConsumer", old));
}

TEST_CASE(SUITE("Key templates"))
{
	const std::string conf = R"({
		"Codecs": {
			"value": {"Type": "Template", "Template": "<PAYLOAD>"},
			"key": {"Type": "Template", "Template": "site/<EVENTTYPE>/<INDEX>"}
		},
		"DefaultPayloadCodec": "value",
		"DefaultKeyCodec": "key",
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 20}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));

	const std::string cbor_conf = R"({
		"DefaultKeyCodec": {"Type": "CBOR", "Item": ["<EVENTTYPE>", "<INDEX>"]},
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 20}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", cbor_conf));
	CHECK(TryBuild("KafkaConsumer", cbor_conf));
}

TEST_CASE(SUITE("Non-static keys need DYNAMIC"))
{
	std::string conf = R"({
		"DefaultKeyCodec": {"Type": "Template", "Template": "site/<INDEX>/<TIMESTAMP>"},
		"KeyClashDetection": "WARN",
		"PointTranslationMap": { "Analog": [ {"Index": 1} ] }
	})";
	CHECK_FALSE(TryBuild("KafkaProducer", conf, "", "isn't static"));
	CHECK_FALSE(TryBuild("KafkaConsumer", conf, "", "isn't static"));
	conf.replace(conf.find("WARN"), 4, "STRICT");
	CHECK_FALSE(TryBuild("KafkaProducer", conf, "", "isn't static"));
	conf.replace(conf.find("STRICT"), 6, "DYNAMIC");
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));
}

TEST_CASE(SUITE("Key clashes"))
{
	std::string conf = R"({
		"DefaultKeyCodec": {"Type": "Literal", "Value": "shared"},
		"KeyClashDetection": "WARN",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "PayloadCodec": {"Type": "Template", "Template": "different <PAYLOAD>"}} ] }
	})";
	CHECK(TryBuild("KafkaConsumer", conf));
	//the producer doesn't care
	CHECK(TryBuild("KafkaProducer", conf));
	conf.replace(conf.find("WARN"), 4, "STRICT");
	CHECK_FALSE(TryBuild("KafkaConsumer", conf, "", "different deserialisers"));
	CHECK(TryBuild("KafkaProducer", conf));
}

//The point translation map can be layered: a shared file and the port's ConfOverrides.
//	A later layer only updates the points that are already in the map, unless OverridesCreateNewPTMEntries,
//	and MustOverridePTMEntries drops the points that no later layer updated.
//	Whether a point is in the map is seen here through a key clash: a consumer with KeyClashDetection STRICT
//	won't build if two points share a topic and key but have different codecs.
TEST_CASE(SUITE("Point map layers: MustOverridePTMEntries and OverridesCreateNewPTMEntries"))
{
	const std::string different = R"({"Type": "Template", "Template": "different <PAYLOAD>"})";
	const std::string other = R"({"Type": "Template", "Template": "other <PAYLOAD>"})";
	//point 1 uses the default codec, point 2 has its own: they clash
	const std::string file = R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "PayloadCodec": )" + different + R"(} ] }
	})";
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", file, "different deserialisers"));

	//The override only updates point 1
	std::string update_point1 = R"({ "PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] } })";
	//so point 2 is still there, and they still clash
	CHECK_FALSE(TryBuild("KafkaConsumer", update_point1, file, "different deserialisers"));
	//unless point 2 is dropped because it wasn't overridden
	CHECK(TryBuild("KafkaConsumer", R"({ "MustOverridePTMEntries": true, "PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] } })", file));
	//(and it's the same if the option is in the file)
	CHECK(TryBuild("KafkaConsumer", update_point1, R"({
		"MustOverridePTMEntries": true,
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "PayloadCodec": )" + different + R"(} ] }
	})"));

	//A file with just point 1. An override layer adds point 3 with a codec that clashes with point 1's
	const std::string file1 = R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1} ] }
	})";
	const auto add_point3 = [&](const std::string& options)
					{
						return "{"+options+R"("PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 3, "PayloadCodec": )" + other + R"(} ] } })";
					};
	//An override of a point that isn't in the map doesn't create it, so there's nothing to clash with
	CHECK(TryBuild("KafkaConsumer", add_point3(""), file1));
	//but with OverridesCreateNewPTMEntries it's created, so it does clash
	CHECK_FALSE(TryBuild("KafkaConsumer", add_point3(R"("OverridesCreateNewPTMEntries": true,)"), file1, "different deserialisers"));
	//Existing behaviour (the same in 1.11.0): a point that was created by an override isn't marked as overridden,
	//	so MustOverridePTMEntries drops it, and there's no clash again. (Point 1 was overridden, so it stays.)
	CHECK(TryBuild("KafkaConsumer", add_point3(R"("OverridesCreateNewPTMEntries": true, "MustOverridePTMEntries": true,)"), file1));
}

//Files that a config file Inherits are applied as layers too: first, in order, before the file that inherits them
TEST_CASE(SUITE("Point map layers through Inherits"))
{
	const auto base_file = TempDir() / "inherited.conf";
	std::ofstream(base_file) << R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "PayloadCodec": {"Type": "Template", "Template": "different <PAYLOAD>"}} ] }
	})";
	const std::string inherits = "\"Inherits\": [\""+base_file.generic_string()+"\"]";
	const std::string update_point1 = R"("PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] })";

	//points 1 and 2 are both there, and clash
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", "{"+inherits+"}", "different deserialisers"));
	//the inheriting file updates point 1 only, so point 2 is still there
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", "{"+inherits+", "+update_point1+"}", "different deserialisers"));
	//and with MustOverridePTMEntries point 2 is dropped, because nothing after the inherited file updated it
	CHECK(TryBuild("KafkaConsumer", "{}", "{"+inherits+", \"MustOverridePTMEntries\": true, "+update_point1+"}"));
	//and so is the ConfOverrides
	CHECK(TryBuild("KafkaConsumer", "{\"MustOverridePTMEntries\": true, "+update_point1+"}", "{"+inherits+"}"));

	//A port that is configured only by its ConfOverrides can inherit too: the file is applied before the overrides' own members
	CHECK_FALSE(TryBuild("KafkaConsumer", "{"+inherits+"}", "", "different deserialisers"));
	CHECK_FALSE(TryBuild("KafkaConsumer", "{"+inherits+", "+update_point1+"}", "", "different deserialisers"));
	CHECK(TryBuild("KafkaConsumer", "{"+inherits+", \"MustOverridePTMEntries\": true, "+update_point1+"}"));

	std::filesystem::remove(base_file);
}

//The codecs are layered too, by name: a shared file defines them, and a port picks them (or replaces one)
TEST_CASE(SUITE("Codecs layer through Inherits"))
{
	const auto codecs_file = TempDir() / "codecs.conf";
	std::ofstream(codecs_file) << R"({
		"Codecs": {
			"telemetry": {"Type": "JSON", "RequiredParams": ["Site"], "Item": {"site": "<PARAM:Site>", "i": "<INDEX>", "v": "<PAYLOAD>"}},
			"key": {"Type": "Template", "Template": "<PARAM:Site>/<INDEX>", "RequiredParams": ["Site"]}
		}
	})";
	const std::string inherits = "\"Inherits\": [\""+codecs_file.generic_string()+"\"]";
	const std::string use = R"("DefaultPayloadCodec": {"Codec": "telemetry", "Params": {"Site": "S1"}}, "DefaultKeyCodec": {"Codec": "key", "Params": {"Site": "S1"}},)";
	const std::string points = R"("PointTranslationMap": {"Analog": [{"Index": 1}, {"Index": 2}]})";

	//the codecs are in the shared file, and the port (here its ConfOverrides) uses them
	CHECK(TryBuild("KafkaProducer", "{"+inherits+", "+use+points+"}"));
	CHECK(TryBuild("KafkaConsumer", "{"+inherits+", "+use+points+"}"));
	//a file and its overrides: the file inherits the codecs, and the overrides pick them
	CHECK(TryBuild("KafkaProducer", "{"+use+points+"}", "{"+inherits+"}"));
	//without the file, there are no such codecs
	CHECK_FALSE(TryBuild("KafkaProducer", "{"+use+points+"}", "", "no codec called 'telemetry'"));
	//a later layer replaces a codec of the same name, and only that one
	CHECK(TryBuild("KafkaProducer", R"({"Codecs": {"telemetry": {"Type": "Template", "Template": "<INDEX>"}}, )"+use+points+"}", "{"+inherits+"}"));
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"Codecs": {"key": {"Type": "Nonsense"}}, )"+use+points+"}", "{"+inherits+"}", "no codec type 'Nonsense'"));
	//a codec that needs a parameter that wasn't given
	CHECK_FALSE(TryBuild("KafkaProducer", "{\"DefaultPayloadCodec\": \"telemetry\"}", "{"+inherits+"}", "'Site' is required"));

	std::filesystem::remove(codecs_file);
}

TEST_CASE(SUITE("Lua translation"))
{
	//The Lua translation is loaded when needed from the LuaWrappers library, which is optional
	const bool lua_available = odc::TranslationFactory::IsAvailable("Lua");
	if(!lua_available)
		WARN("The LuaWrappers library isn't available, so Lua translation is expected to fail");

	const std::string conf = R"({
		"DefaultPayloadCodec": {"Type": "Lua", "Code": "function serialise(context) odc.emit_message{payload = 'x'} end function deserialise(payload) end"},
		"DefaultKeyCodec": {"Type": "Lua", "Code": "function serialise_key(context) return 'k'..context.event.Index end"},
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 5}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", conf) == lua_available);
	CHECK(TryBuild("KafkaConsumer", conf) == lua_available);

	//no code
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"DefaultPayloadCodec": {"Type": "Lua"}})", "", "needs Code or a File"));
	//a missing function
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"DefaultPayloadCodec": {"Type": "Lua", "Code": "function deserialise() end"}})", "", "'serialise' or 'serialise_batch' function"));
	//(a consumer only builds deserialisers for the points it has)
	CHECK(TryBuild("KafkaConsumer", R"({"DefaultPayloadCodec": {"Type": "Lua", "Code": "function deserialise() end"}, "PointTranslationMap": {"Analog": [{"Index": 1}]}})") == lua_available);
	//bad syntax
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"DefaultPayloadCodec": {"Type": "Lua", "Code": "function ("}})", "", "Failed to load Lua code"));
}
