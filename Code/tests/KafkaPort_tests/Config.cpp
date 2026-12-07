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
 *  Tests of the translation config of the ports. They don't need a Kafka cluster,
 *  because they only construct and Build() the ports
 */
#include "Helpers.h"
#include "../PortLoader.h"
#include <catch.hpp>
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

//Make a port, and Build() it. Returns whether Build() succeeded
//	If file_conf isn't empty, it's written to a file that the port reads before applying conf_str as its overrides
//	(like a shared base config with per-port ConfOverrides)
bool TryBuild(const std::string& PortType, const std::string& conf_str, const std::string& file_conf = "")
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("KafkaPort"));
	REQUIRE(portlib);

	std::filesystem::path conf_file;
	if(!file_conf.empty())
	{
		static int file_count = 0;
		conf_file = std::filesystem::temp_directory_path() / ("odc_kafka_config_test_"+std::to_string(++file_count)+".conf");
		std::ofstream(conf_file) << file_conf;
	}

	bool built = false;
	{
		newptr newPort = GetPortCreator(portlib, PortType);
		REQUIRE(newPort);
		delptr deletePort = GetPortDestroyer(portlib, PortType);
		REQUIRE(deletePort);

		std::shared_ptr<DataPort> PUT(newPort("PortUnderTest", conf_file.string(), ParseConf(conf_str)), deletePort);
		try
		{
			PUT->Build();
			built = true;
		}
		catch(const std::exception&)
		{}
	}
	if(!conf_file.empty())
		std::filesystem::remove(conf_file);
	TestTearDown();
	UnLoadModule(portlib);
	return built;
}
}

TEST_CASE(SUITE("Existing style config builds"))
{
	const std::string conf = R"({
		"DefaultTopic": "mytopic",
		"DefaultKey": "mykey",
		"DefaultTemplate": "<INDEX>,<EVENTTYPE>,<PAYLOAD>",
		"DefaultCBORStructure": "[\"EVENTTYPE_RAW\",\"INDEX\",\"PAYLOAD\"]",
		"OctetStringFormat": "Hex",
		"DateTimeFormat": "%Y-%m-%d",
		"DateTimeIsUTC": true,
		"PointTranslationSource": "SenderName",
		"BlockUnknownPoints": true,
		"PointTranslationMap": {
			"Analog": [
				{"Index": 1, "Topic": "other", "Key": "k1", "Template": "x<PAYLOAD>", "Description": "a point"},
				{"Range": {"Start": 5, "Stop": 9}, "Source": "Snd", "CBORStructure": ["INDEX","PAYLOAD"]}
			]
		}
	})";
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));
}

TEST_CASE(SUITE("No config builds"))
{
	CHECK(TryBuild("KafkaProducer", "{}"));
	CHECK(TryBuild("KafkaConsumer", "{}"));
}

TEST_CASE(SUITE("Key templates"))
{
	const std::string conf = R"({
		"TranslationMethod": "Template",
		"DefaultTemplate": "<PAYLOAD>",
		"KeyTranslationMethod": "Template",
		"DefaultKeyTemplate": "site/<EVENTTYPE>/<INDEX>",
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 20}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));

	const std::string cbor_conf = R"({
		"KeyTranslationMethod": "CBOR",
		"DefaultKeyCBORStructure": "[\"EVENTTYPE_RAW\",\"INDEX\"]",
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 20}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", cbor_conf));
	CHECK(TryBuild("KafkaConsumer", cbor_conf));
}

TEST_CASE(SUITE("Non-static keys need DYNAMIC"))
{
	std::string conf = R"({
		"KeyTranslationMethod": "Template",
		"DefaultKeyTemplate": "site/<INDEX>/<TIMESTAMP>",
		"KeyClashDetection": "WARN",
		"PointTranslationMap": { "Analog": [ {"Index": 1} ] }
	})";
	CHECK_FALSE(TryBuild("KafkaProducer", conf));
	CHECK_FALSE(TryBuild("KafkaConsumer", conf));
	conf.replace(conf.find("WARN"), 4, "STRICT");
	CHECK_FALSE(TryBuild("KafkaProducer", conf));
	conf.replace(conf.find("STRICT"), 6, "DYNAMIC");
	CHECK(TryBuild("KafkaProducer", conf));
	CHECK(TryBuild("KafkaConsumer", conf));
}

TEST_CASE(SUITE("Key clashes"))
{
	std::string conf = R"({
		"DefaultKey": "shared",
		"KeyClashDetection": "WARN",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "Template": "different <PAYLOAD>"} ] }
	})";
	CHECK(TryBuild("KafkaConsumer", conf));
	//the producer doesn't care
	CHECK(TryBuild("KafkaProducer", conf));
	conf.replace(conf.find("WARN"), 4, "STRICT");
	CHECK_FALSE(TryBuild("KafkaConsumer", conf));
	CHECK(TryBuild("KafkaProducer", conf));
}

//The point translation map can be layered: a shared file and the port's ConfOverrides.
//	A later layer only updates the points that are already in the map, unless OverridesCreateNewPTMEntries,
//	and MustOverridePTMEntries drops the points that no later layer updated.
//	Whether a point is in the map is seen here through a key clash: a consumer with KeyClashDetection STRICT
//	won't build if two points share a topic and key but have different templates.
TEST_CASE(SUITE("Point map layers: MustOverridePTMEntries and OverridesCreateNewPTMEntries"))
{
	//point 1 uses the default template, point 2 has its own: they clash
	const std::string file = R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "Template": "different <PAYLOAD>"} ] }
	})";
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", file));

	//The override only updates point 1
	std::string update_point1 = R"({ "PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] } })";
	//so point 2 is still there, and they still clash
	CHECK_FALSE(TryBuild("KafkaConsumer", update_point1, file));
	//unless point 2 is dropped because it wasn't overridden
	CHECK(TryBuild("KafkaConsumer", R"({ "MustOverridePTMEntries": true, "PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] } })", file));
	//(and it's the same if the option is in the file)
	CHECK(TryBuild("KafkaConsumer", update_point1, R"({
		"MustOverridePTMEntries": true,
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "Template": "different <PAYLOAD>"} ] }
	})"));

	//A file with just point 1. An override layer adds point 3 with a template that clashes with point 1's
	const std::string file1 = R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1} ] }
	})";
	const auto add_point3 = [](const std::string& options)
					{
						return "{"+options+R"("PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 3, "Template": "other <PAYLOAD>"} ] } })";
					};
	//An override of a point that isn't in the map doesn't create it, so there's nothing to clash with
	CHECK(TryBuild("KafkaConsumer", add_point3(""), file1));
	//but with OverridesCreateNewPTMEntries it's created, so it does clash
	CHECK_FALSE(TryBuild("KafkaConsumer", add_point3(R"("OverridesCreateNewPTMEntries": true,)"), file1));
	//Existing behaviour (the same in 1.11.0): a point that was created by an override isn't marked as overridden,
	//	so MustOverridePTMEntries drops it, and there's no clash again. (Point 1 was overridden, so it stays.)
	CHECK(TryBuild("KafkaConsumer", add_point3(R"("OverridesCreateNewPTMEntries": true, "MustOverridePTMEntries": true,)"), file1));
}

//Files that a config file Inherits are applied as layers too: first, in order, before the file that inherits them
TEST_CASE(SUITE("Point map layers through Inherits"))
{
	const auto base_file = std::filesystem::temp_directory_path() / "odc_kafka_config_test_inherited.conf";
	std::ofstream(base_file) << R"({
		"KeyClashDetection": "STRICT",
		"PointTranslationMap": { "Analog": [ {"Index": 1}, {"Index": 2, "Template": "different <PAYLOAD>"} ] }
	})";
	const std::string inherits = "\"Inherits\": [\""+base_file.generic_string()+"\"]";
	const std::string update_point1 = R"("PointTranslationMap": { "Analog": [ {"Index": 1, "Colour": "red"} ] })";

	//points 1 and 2 are both there, and clash
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", "{"+inherits+"}"));
	//the inheriting file updates point 1 only, so point 2 is still there
	CHECK_FALSE(TryBuild("KafkaConsumer", "{}", "{"+inherits+", "+update_point1+"}"));
	//and with MustOverridePTMEntries point 2 is dropped, because nothing after the inherited file updated it
	CHECK(TryBuild("KafkaConsumer", "{}", "{"+inherits+", \"MustOverridePTMEntries\": true, "+update_point1+"}"));
	//and so is the ConfOverrides
	CHECK(TryBuild("KafkaConsumer", "{\"MustOverridePTMEntries\": true, "+update_point1+"}", "{"+inherits+"}"));

	//A port that is configured only by its ConfOverrides can inherit too: the file is applied before the overrides' own members
	CHECK_FALSE(TryBuild("KafkaConsumer", "{"+inherits+"}"));
	CHECK_FALSE(TryBuild("KafkaConsumer", "{"+inherits+", "+update_point1+"}"));
	CHECK(TryBuild("KafkaConsumer", "{"+inherits+", \"MustOverridePTMEntries\": true, "+update_point1+"}"));

	std::filesystem::remove(base_file);
}

TEST_CASE(SUITE("Lua translation"))
{
	//The Lua translation is loaded when needed from the LuaWrappers library, which is optional
	const bool lua_available = odc::TranslationFactory::IsAvailable(odc::EventTranslationMethod::Lua);
	if(!lua_available)
		WARN("The LuaWrappers library isn't available, so Lua translation is expected to fail");

	const std::string conf = R"({
		"TranslationMethod": "Lua",
		"DefaultLua": "function serialise(event) return 'x' end function deserialise(payload) return nil end",
		"KeyTranslationMethod": "Lua",
		"DefaultKeyLua": "function key(event) return 'k'..event.Index end",
		"PointTranslationMap": { "Analog": [ {"Range": {"Start": 0, "Stop": 5}} ] }
	})";
	CHECK(TryBuild("KafkaProducer", conf) == lua_available);
	CHECK(TryBuild("KafkaConsumer", conf) == lua_available);

	//no code
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"TranslationMethod": "Lua"})"));
	//a missing function
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"TranslationMethod": "Lua", "DefaultLua": "function deserialise() end"})"));
	//(a consumer only builds deserialisers for the points it has)
	CHECK(TryBuild("KafkaConsumer", R"({"TranslationMethod": "Lua", "DefaultLua": "function deserialise() end", "PointTranslationMap": {"Analog": [{"Index": 1}]}})") == lua_available);
	//bad syntax
	CHECK_FALSE(TryBuild("KafkaProducer", R"({"TranslationMethod": "Lua", "DefaultLua": "function ("})"));
}
