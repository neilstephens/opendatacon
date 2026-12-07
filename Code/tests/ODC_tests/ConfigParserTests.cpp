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
 * ConfigParserTests.cpp
 *
 *  Created on: 19/09/2020
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "TestODCHelpers.h"
#include <opendatacon/ConfigParser.h>
#include <json/json.h>
#include <catch.hpp>
#include <fstream>
#include <sstream>

using namespace odc;

#define SUITE(name) "ConfigParserTestSuite - " name

class TestConfigParser: public ConfigParser
{
public:
	TestConfigParser(const std::string& aConfFilename, const Json::Value& aConfOverrides = Json::Value()):
		ConfigParser(aConfFilename, aConfOverrides)
	{}
	void Go()
	{
		ProcessFile();
	}
	void ProcessElements(const Json::Value &JSONRoot) final
	{
		auto members = JSONRoot.getMemberNames();
		for(auto member : members)
		{
			FinalConfig[member] = JSONRoot[member];
		}
	}
	Json::Value FinalConfig;
};

const char* parent_file1_s =
	R"001(
{
	"One" : "Parent1",
	"Two" : "Parent1"
}
)001";

const char* parent_file2_s =
	R"001(
{
	"Two" : "Parent2",
	"Three" : "Parent2"
}
)001";

const char* config_file_s =
	R"001(
{
	"Inherits" : ["Inher1.test","Inher2.test"],
	"Three" : "Own",
	"Four" : "Own"
}
)001";

const char* overrides_s =
	R"001(
{
	"Four" : "Override",
	"Five" : "Override"
}
)001";

Json::Value PrepInputs()
{
	std::ofstream fconf("Conf.test");
	REQUIRE_FALSE(fconf.fail());
	fconf << config_file_s;
	fconf.close();

	std::ofstream finher1("Inher1.test");
	REQUIRE_FALSE(finher1.fail());
	finher1 << parent_file1_s;
	finher1.close();

	std::ofstream finher2("Inher2.test");
	REQUIRE_FALSE(finher2.fail());
	finher2 << parent_file2_s;
	finher2.close();

	Json::Value overrides;
	std::stringstream(overrides_s) >> overrides;
	return overrides;
}

//A file for the overrides to inherit, for the tests of Inherits in ConfOverrides
const char* parent_file3_s =
	R"001(
{
	"One" : "Parent3",
	"Four" : "Parent3",
	"Six" : "Parent3"
}
)001";

void PrepInher3()
{
	std::ofstream finher3("Inher3.test");
	REQUIRE_FALSE(finher3.fail());
	finher3 << parent_file3_s;
	finher3.close();
}

void RemoveInputs()
{
	std::remove("Conf.test");
	std::remove("Inher1.test");
	std::remove("Inher2.test");
	std::remove("Inher3.test");
}

TEST_CASE(SUITE("Elements"))
{
	TestSetup();

	PrepInputs();
	TestConfigParser test_parser("Inher1.test");
	test_parser.Go();

	Json::Value expected;
	std::stringstream(R"001(
				{
					  "One" : "Parent1",
					  "Two" : "Parent1"
				}
				)001") >> expected;

	REQUIRE(test_parser.FinalConfig == expected);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Inherits"))
{
	TestSetup();

	PrepInputs();
	TestConfigParser test_parser("Conf.test");
	test_parser.Go();

	Json::Value expected;
	std::stringstream(R"001(
				{
					  "Inherits" :
					  [
						    "Inher1.test",
						    "Inher2.test"
					  ],
					  "One" : "Parent1",
					  "Two" : "Parent2",
					  "Three" : "Own",
					  "Four" : "Own"
				}
				)001") >> expected;

	REQUIRE(test_parser.FinalConfig == expected);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Overrides"))
{
	TestSetup();

	auto overrides = PrepInputs();
	TestConfigParser test_parser("Conf.test", overrides);
	test_parser.Go();

	Json::Value expected;
	std::stringstream(R"001(
				{
					  "Inherits" :
					  [
						    "Inher1.test",
						    "Inher2.test"
					  ],
					  "One" : "Parent1",
					  "Two" : "Parent2",
					  "Three" : "Own",
					  "Four" : "Override",
					  "Five" : "Override"
				}
				)001") >> expected;

	REQUIRE(test_parser.FinalConfig == expected);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Inherits in the overrides"))
{
	TestSetup();

	auto overrides = PrepInputs();
	PrepInher3();
	overrides["Inherits"].append("Inher3.test");
	TestConfigParser test_parser("Conf.test", overrides);
	test_parser.Go();

	//The overrides' Inherits are applied after the config file (and what it inherits), but before the overrides' own elements.
	Json::Value expected;
	std::stringstream(R"001(
				{
					  "Inherits" : [ "Inher3.test" ],
					  "One" : "Parent3",
					  "Two" : "Parent2",
					  "Three" : "Own",
					  "Four" : "Override",
					  "Five" : "Override",
					  "Six" : "Parent3"
				}
				)001") >> expected;

	REQUIRE(test_parser.FinalConfig == expected);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Inherits in the overrides, with no config file"))
{
	TestSetup();

	PrepInputs();
	PrepInher3();
	Json::Value overrides;
	std::stringstream(R"001(
				{
					  "Inherits" : [ "Inher1.test", "Inher3.test" ],
					  "Five" : "Override"
				}
				)001") >> overrides;
	TestConfigParser test_parser("",overrides);
	test_parser.Go();

	Json::Value expected;
	std::stringstream(R"001(
				{
					  "Inherits" : [ "Inher1.test", "Inher3.test" ],
					  "One" : "Parent3",
					  "Two" : "Parent1",
					  "Four" : "Parent3",
					  "Five" : "Override",
					  "Six" : "Parent3"
				}
				)001") >> expected;

	REQUIRE(test_parser.FinalConfig == expected);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Inherits in the overrides can inherit too"))
{
	TestSetup();

	PrepInputs();
	//Inher4 inherits Inher1, so that's applied first
	std::ofstream finher4("Inher4.test");
	REQUIRE_FALSE(finher4.fail());
	finher4 << R"001({ "Inherits" : ["Inher1.test"], "Two" : "Parent4" })001";
	finher4.close();

	Json::Value overrides;
	std::stringstream(R"001({ "Inherits" : [ "Inher4.test" ] })001") >> overrides;
	TestConfigParser test_parser("",overrides);
	test_parser.Go();

	REQUIRE(test_parser.FinalConfig["One"] == "Parent1");
	REQUIRE(test_parser.FinalConfig["Two"] == "Parent4");

	RemoveInputs();
	std::remove("Inher4.test");
	TestTearDown();
}

TEST_CASE(SUITE("Inherits loops"))
{
	TestSetup();

	const auto write = [](const std::string& name, const std::string& content)
				 {
					 std::ofstream f(name);
					 REQUIRE_FALSE(f.fail());
					 f << content;
				 };
	write("Loop_a.test",R"001({ "Inherits" : ["Loop_b.test"] })001");
	write("Loop_b.test",R"001({ "Inherits" : ["Loop_c.test"] })001");
	write("Loop_c.test",R"001({ "Inherits" : ["Loop_a.test"] })001");
	write("Loop_self.test",R"001({ "Inherits" : ["Loop_self.test"] })001");

	SECTION("indirect loop in a config file")
	{
		TestConfigParser test_parser("Loop_a.test");
		CHECK_THROWS_WITH(test_parser.Go(), Catch::Matchers::Contains("Inherits loop: Loop_a.test -> Loop_b.test -> Loop_c.test -> Loop_a.test"));
	}
	SECTION("file inheriting itself")
	{
		TestConfigParser test_parser("Loop_self.test");
		CHECK_THROWS_WITH(test_parser.Go(), Catch::Matchers::Contains("Inherits loop"));
	}
	SECTION("loop through the overrides")
	{
		Json::Value overrides;
		std::stringstream(R"001({ "Inherits" : ["Loop_b.test"] })001") >> overrides;
		TestConfigParser test_parser("",overrides);
		CHECK_THROWS_WITH(test_parser.Go(), Catch::Matchers::Contains("Inherits loop"));
	}
	SECTION("GetConfiguration")
	{
		Json::Value overrides;
		std::stringstream(R"001({ "Inherits" : ["Loop_b.test"] })001") >> overrides;
		TestConfigParser test_parser("Loop_a.test",overrides);
		CHECK_THROWS_WITH(test_parser.GetConfiguration(), Catch::Matchers::Contains("Inherits loop"));
	}
	SECTION("a file inherited twice (not a loop)")
	{
		write("Diamond_d.test",R"001({ "Shared" : "D" })001");
		write("Diamond_b.test",R"001({ "Inherits" : ["Diamond_d.test"] })001");
		write("Diamond_c.test",R"001({ "Inherits" : ["Diamond_d.test"] })001");
		write("Diamond_a.test",R"001({ "Inherits" : ["Diamond_b.test","Diamond_c.test"] })001");
		TestConfigParser test_parser("Diamond_a.test");
		CHECK_NOTHROW(test_parser.Go());
		CHECK(test_parser.FinalConfig["Shared"] == "D");
		CHECK_NOTHROW(test_parser.GetConfiguration());
		for(const auto& name : {"Diamond_a.test","Diamond_b.test","Diamond_c.test","Diamond_d.test"})
			std::remove(name);
	}

	for(const auto& name : {"Loop_a.test","Loop_b.test","Loop_c.test","Loop_self.test"})
		std::remove(name);
	TestTearDown();
}

TEST_CASE(SUITE("Cache"))
{
	TestSetup();

	auto overrides = PrepInputs();
	TestConfigParser test_parser("Conf.test", overrides);
	test_parser.Go();

	RemoveInputs();

	//this will only work if the cache works, because the files a gone now
	TestConfigParser test_parser2("Conf.test", overrides);
	test_parser2.Go();

	REQUIRE(test_parser.FinalConfig == test_parser2.FinalConfig);

	TestTearDown();
}

TEST_CASE(SUITE("Get with inherits in the overrides"))
{
	TestSetup();

	auto overrides = PrepInputs();
	PrepInher3();
	overrides["Inherits"].append("Inher3.test");
	TestConfigParser test_parser("Conf.test", overrides);
	test_parser.Go();

	//the files that the overrides inherit are included too, like the ones that the config file inherits
	const auto got = test_parser.GetConfiguration();
	REQUIRE(got.isMember("Conf.test"));
	REQUIRE(got.isMember("Inher1.test"));
	REQUIRE(got.isMember("Inher2.test"));
	REQUIRE(got.isMember("Inher3.test"));
	REQUIRE(got.isMember("ConfOverrides"));
	CHECK(got["Inher3.test"]["Six"] == "Parent3");
	CHECK(got["ConfOverrides"]["Inherits"][0] == "Inher3.test");
	CHECK(got.getMemberNames().size() == 5);

	RemoveInputs();
	TestTearDown();
}

TEST_CASE(SUITE("Get"))
{
	TestSetup();

	auto overrides = PrepInputs();
	TestConfigParser test_parser("Conf.test", overrides);
	test_parser.Go();

	Json::Value expected;
	std::stringstream(R"001(
	{
		  "Conf.test" :
		  {
			    "Four" : "Own",
			    "Inherits" :
			    [
					"Inher1.test",
					"Inher2.test"
			    ],
			    "Three" : "Own"
		  },
		  "ConfOverrides" :
		  {
			    "Five" : "Override",
			    "Four" : "Override"
		  },
		  "Inher1.test" :
		  {
			    "One" : "Parent1",
			    "Two" : "Parent1"
		  },
		  "Inher2.test" :
		  {
			    "Three" : "Parent2",
			    "Two" : "Parent2"
		  }
	})001") >> expected;

	auto got = test_parser.GetConfiguration();
	REQUIRE(got == expected);

	RemoveInputs();
	TestTearDown();
}
