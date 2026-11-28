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
 *  Created on: 07/02/2023
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */
#include "Helpers.h"
#include "../PortLoader.h"
#include "../ThreadPool.h"
#include <catch.hpp>
#include <opendatacon/asio.h>
#include <thread>
#include <sstream>

inline Json::Value ParseJSON(const std::string& text)
{
	Json::Value result;
	Json::CharReaderBuilder builder;
	std::string errors;
	std::istringstream input(text);
	REQUIRE(Json::parseFromStream(builder,input,&result,&errors));
	return result;
}

#define SUITE(name) "FileTransferPortBasicsTestSuite - " name

TEST_CASE(SUITE("Filename datetime options parsing"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("FileTransferPort"));
	REQUIRE(portlib);

	{
		newptr newPort = GetPortCreator(portlib, "FileTransfer");
		delptr deletePort = GetPortDestroyer(portlib, "FileTransfer");
		auto conf = GetConfigJSON(false);
		conf["Filename"]["Date"] = ParseJSON(R"({
			"Token": "<DATE>",
			"DateTimeOptions": {
				"Zone": "Australia/Sydney",
				"Format": "%FT%T%Ez",
				"Style": "chrono",
				"Ambiguous": "reject"
			}
		})");

		std::shared_ptr<DataPort> PUT(newPort("PortUnderTest", "", conf), deletePort);
		PUT->Build();
	}

	UnLoadModule(portlib);
	TestTearDown();
}

TEST_CASE(SUITE("ConstructBuildEnableDisableDestroy"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("FileTransferPort"));
	REQUIRE(portlib);

	//Go through the typical life cycle of a port, albeit short
	{
		newptr newPort = GetPortCreator(portlib, "FileTransfer");
		REQUIRE(newPort);
		delptr deletePort = GetPortDestroyer(portlib, "FileTransfer");
		REQUIRE(deletePort);

		auto conf = GetConfigJSON(false);
		std::shared_ptr<DataPort> PUT(newPort("PortUnderTest", "", conf), deletePort);

		PUT->Build();

		ThreadPool thread_pool(1);

		PUT->Enable();
		PUT->Disable();
	}

	TestTearDown();
	UnLoadModule(portlib);
}

TEST_CASE(SUITE("ConstructBuildEnableDestroy"))
{
	TestSetup();
	auto portlib = LoadModule(GetLibFileName("FileTransferPort"));
	REQUIRE(portlib);

	//Test the destruction of an enabled port (happens in case of exception)
	{
		newptr newPort = GetPortCreator(portlib, "FileTransfer");
		REQUIRE(newPort);
		delptr deletePort = GetPortDestroyer(portlib, "FileTransfer");
		REQUIRE(deletePort);

		auto conf = GetConfigJSON(false);
		std::shared_ptr<DataPort> PUT(newPort("PortUnderTest", "", conf), deletePort);

		PUT->Build();

		ThreadPool thread_pool(1);

		PUT->Enable();
		PUT.reset();
	}

	TestTearDown();
	UnLoadModule(portlib);
}
