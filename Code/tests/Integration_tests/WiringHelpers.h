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
 * WiringHelpers.h
 *
 *  Author: Neil Stephens
 */

// What the tests that run a whole opendatacon on a config of Null, Recording and other ports share: building the config, and running and looking into it.
#ifndef WIRINGHELPERS_H
#define WIRINGHELPERS_H

#include "IntegrationTests.h"
#include "RecordingPort/RecordingPort.h"
#include <catch.hpp>
#include <opendatacon/IOHandler.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>

namespace wiring
{
using namespace odc;

inline RecordingPort& Rec(const std::string& name)
{
	auto pPort = static_cast<DataPort*>(IOHandler::GetIOHandlers().at(name));
	INFO("Port '" << name << "' isn't a RecordingPort: is the RecordingPort plugin installed?");
	REQUIRE(pPort->GetCurrentState()["RecordingPort"].asBool());
	return *static_cast<RecordingPort*>(pPort);
}

template<typename Pred>
bool WaitFor(Pred pred, std::chrono::milliseconds timeout = std::chrono::seconds(15))
{
	const auto deadline = std::chrono::steady_clock::now()+timeout;
	while(!pred())
	{
		if(std::chrono::steady_clock::now() > deadline)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return true;
}

//Config building

inline Json::Value Strings(std::initializer_list<std::string> values)
{
	Json::Value array(Json::arrayValue);
	for(const auto& v : values)
		array.append(v);
	return array;
}

inline Json::Value Port(const std::string& name, const std::string& type, int version = 0)
{
	Json::Value port;
	port["Name"] = name;
	port["Type"] = type;
	port["ConfFilename"] = "";
	port["ConfOverrides"]["Version"] = version;
	return port;
}

inline Json::Value Connection(const std::string& port1, const std::string& port2, const Json::Value& restriction = Json::nullValue)
{
	Json::Value connection;
	connection["Name"] = port1+"to"+port2;
	connection["Port1"] = port1;
	connection["Port2"] = port2;
	if(!restriction.isNull())
		connection["EventSourceRestriction"] = restriction;
	return connection;
}

inline Json::Value IndexOffset(const std::string& sender, int offset)
{
	Json::Value transform;
	transform["Type"] = "IndexOffset";
	transform["Sender"] = sender;
	transform["Parameters"]["Offset"] = offset;
	return transform;
}

inline Json::Value Connector(const std::string& name, std::initializer_list<Json::Value> connections, std::initializer_list<Json::Value> transforms = {})
{
	Json::Value connector;
	connector["Name"] = name;
	connector["ConfFilename"] = "";
	auto& conf = connector["ConfOverrides"];
	conf["Connections"] = Json::Value(Json::arrayValue);
	for(const auto& connection : connections)
		conf["Connections"].append(connection);
	if(transforms.size())
	{
		conf["Transforms"] = Json::Value(Json::arrayValue);
		for(const auto& transform : transforms)
			conf["Transforms"].append(transform);
	}
	return connector;
}

inline Json::Value MainConf(const std::vector<Json::Value>& ports, const std::vector<Json::Value>& connectors)
{
	Json::Value conf;
	conf["LogName"] = "WiringTest_Log";
	conf["LogFileSizekB"] = 50000;
	conf["NumLogFiles"] = 1;
	conf["LogLevel"] = "info";
	conf["ConsoleLevel"] = "info";
	conf["Plugins"][0]["Name"] = "ConsoleUI-1";
	conf["Plugins"][0]["Type"] = "ConsoleUI";
	conf["Plugins"][0]["Library"] = "ConsoleUI";
	conf["Plugins"][0]["ConfFilename"] = "";
	conf["Plugins"][0]["ConfOverrides"] = Json::Value(Json::objectValue);
	conf["Ports"] = Json::Value(Json::arrayValue);
	for(const auto& port : ports)
		conf["Ports"].append(port);
	conf["Connectors"] = Json::Value(Json::arrayValue);
	for(const auto& connector : connectors)
		conf["Connectors"].append(connector);
	return conf;
}

inline std::set<std::string> Names(const Json::Value& conf)
{
	std::set<std::string> names;
	for(const auto& port : conf["Ports"])
		names.insert(port["Name"].asString());
	for(const auto& connector : conf["Connectors"])
		names.insert(connector["Name"].asString());
	return names;
}

inline std::set<std::string> RecordingNames(const Json::Value& conf)
{
	std::set<std::string> names;
	for(const auto& port : conf["Ports"])
		if(port["Type"].asString() == "Recording")
			names.insert(port["Name"].asString());
	return names;
}

//Running

class ConfFiles
{
public:
	//config files are cached by name, so every one gets a name of its own
	std::string Write(const Json::Value& conf)
	{
		static int count = 0;
		const auto name = "wiring_test_"+std::to_string(count++)+".conf";
		std::ofstream(name) << conf.toStyledString();
		files.push_back(name);
		return name;
	}
	//a file the main config refers to
	std::string WriteNamed(const std::string& name, const Json::Value& conf)
	{
		static int count = 0;
		const auto unique = "wiring_"+std::to_string(count++)+"_"+name;
		std::ofstream(unique) << conf.toStyledString();
		files.push_back(unique);
		return unique;
	}
	//change the content of a file the config refers to
	void Rewrite(const std::string& name, const Json::Value& conf)
	{
		std::ofstream(name) << conf.toStyledString();
	}
	~ConfFiles()
	{
		for(const auto& file : files)
			std::remove(file.c_str());
	}
private:
	std::vector<std::string> files;
};

class Datacon
{
public:
	explicit Datacon(const std::string& config_filename):
		handles(StartupDatacon(config_filename))
	{}
	~Datacon()
	{
		ShutdownDatacon(handles);
	}
	DataConcentrator& DC() { return *std::get<0>(handles); }
private:
	DataconHandles handles;
};

inline bool AllEnabled(const Json::Value& conf)
{
	for(const auto& name : Names(conf))
		if(!IOHandler::GetIOHandlers().at(name)->Enabled())
			return false;
	return true;
}
}

#endif // WIRINGHELPERS_H
