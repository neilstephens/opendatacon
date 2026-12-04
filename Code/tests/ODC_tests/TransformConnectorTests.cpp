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
 * TransformConnectorTests.cpp
 *
 *  Created on: 2/7/2023
 *      Author: Neil Stephens
 */

#include "TestTransforms.h"
#include "TestODCHelpers.h"
#include "../../../opendatacon/DataConnector.h"
#include "../../opendatacon/DataConnectorCollection.h"
#include "../ThreadPool.h"
#include "TestPorts.h"
#include <catch.hpp>
#include <opendatacon/IOTypes.h>
#include <opendatacon/IUI.h>
#include <filesystem>
#include <fstream>

class DataConcentrator //because DataConcentrator is a freind class of DataConnector
{
public:
	DataConcentrator(DataConnector& Con)
	{
		Json::Value Tx1conf = Json::Value::nullSingleton();
		Json::Value Tx2conf; Tx2conf["Add"]=2;
		Json::Value Tx3conf; Tx3conf["Add"]=3;

		auto tx1 = std::make_shared<AddShiftTransform>("Tx1",Tx1conf);
		auto tx2 = std::make_shared<AddShiftTransform>("Tx2",Tx2conf);
		auto tx3 = std::make_shared<AddShiftTransform>("Tx3",Tx3conf);

		Con.SenderTransforms["P0"].push_back(tx1);
		Con.SenderTransforms["P0"].push_back(tx2);
		Con.SenderTransforms["P0"].push_back(tx3);

		//Transforms can be for multiple senders
		Con.SenderTransforms["P1"].push_back(tx1);
		Con.SenderTransforms["P1"].push_back(tx2);
		Con.SenderTransforms["P1"].push_back(tx3);
	}
};

using namespace odc;

class TransformTestUI: public IUI
{
public:
	void AddCommand(const std::string&, CmdFunc_t, const std::string&) override {}
	void Build() override {}
	void Enable() override {}
	void Disable() override {}
	Json::Value Run(const IUIResponder& responder, const std::string& command, const std::string& arguments)
	{
		std::stringstream args(arguments);
		return ExecuteCommand(&responder,command,args);
	}
};

TEST_CASE("TransformTests")
{
	TestSetup();

	auto ios = odc::asio_service::Get();
	auto work = ios->make_work();

	PublicPublishPort P0("P0","",Json::Value::nullSingleton());
	PublicPublishPort P1("P1","",Json::Value::nullSingleton());
	AnalogCheckPort P2("P2","",Json::Value::nullSingleton(),1230);
	AnalogCheckPort P3("P3","",Json::Value::nullSingleton(),1230);
	AnalogCheckPort P4("P4","",Json::Value::nullSingleton(),1230);
	AnalogCheckPort P5("P5","",Json::Value::nullSingleton(),1230);

	Json::Value ConnConf;
	ConnConf["Connections"][0]["Name"] = "P0toP2";
	ConnConf["Connections"][0]["Port1"] = "P0";
	ConnConf["Connections"][0]["Port2"] = "P2";
	ConnConf["Connections"][1]["Name"] = "P0toP3";
	ConnConf["Connections"][1]["Port1"] = "P0";
	ConnConf["Connections"][1]["Port2"] = "P3";
	ConnConf["Connections"][2]["Name"] = "P0toP4";
	ConnConf["Connections"][2]["Port1"] = "P0";
	ConnConf["Connections"][2]["Port2"] = "P4";
	ConnConf["Connections"][3]["Name"] = "P0toP5";
	ConnConf["Connections"][3]["Port1"] = "P0";
	ConnConf["Connections"][3]["Port2"] = "P5";

	ConnConf["Connections"][4]["Name"] = "P1toP2";
	ConnConf["Connections"][4]["Port1"] = "P1";
	ConnConf["Connections"][5]["Port2"] = "P2";
	ConnConf["Connections"][5]["Name"] = "P1toP3";
	ConnConf["Connections"][6]["Port1"] = "P1";
	ConnConf["Connections"][6]["Port2"] = "P3";
	ConnConf["Connections"][7]["Name"] = "P1toP4";
	ConnConf["Connections"][7]["Port1"] = "P1";
	ConnConf["Connections"][8]["Port2"] = "P4";
	ConnConf["Connections"][8]["Name"] = "P1toP5";
	ConnConf["Connections"][9]["Port1"] = "P1";
	ConnConf["Connections"][9]["Port2"] = "P5";

	DataConnector Conn("Conn","",ConnConf);
	Conn.Build();

	DataConcentrator DC(Conn);

	Conn.Enable();

	std::atomic_bool executed(false);
	CommandStatus cb_status;
	auto StatusCallback = std::make_shared<std::function<void (CommandStatus status)>>([&cb_status,&executed](CommandStatus status)
		{
			cb_status = status;
			executed = true;
		});

	auto event = std::make_shared<EventInfo>(EventType::Analog);
	event->SetPayload<EventType::Analog>(0);

	executed = false;
	P0.PublicPublishEvent(event,StatusCallback);
	while(!executed)
	{
		ios->run_one_for(std::chrono::milliseconds(10));
	}
	REQUIRE(cb_status == CommandStatus::SUCCESS);

	executed = false;
	P1.PublicPublishEvent(event,StatusCallback);
	while(!executed)
	{
		ios->run_one_for(std::chrono::milliseconds(10));
	}
	REQUIRE(cb_status == CommandStatus::SUCCESS);

	TestTearDown();
}

TEST_CASE("Connector transform UI queries")
{
	TestSetup();
	{
		ThreadPool pool(1);
		Json::Value config;
		config["Transforms"][0]["Type"] = "IndexOffset";
		config["Transforms"][0]["Name"] = "Shared";
		config["Transforms"][0]["Sender"][0] = "P0";
		config["Transforms"][0]["Sender"][1] = "P1";
		config["Transforms"][0]["Parameters"]["Offset"] = 2;
		config["Transforms"][1]["Type"] = "BlackHole";
		config["Transforms"][1]["Name"] = "Shared";
		config["Transforms"][1]["Sender"] = "P0";
		config["Transforms"][2]["Type"] = "BlackHole";
		config["Transforms"][2]["Sender"] = "P0";
		DataConnectorCollection connectors;
		connectors["ConA"] = std::make_shared<DataConnector>("ConA","",config);
		Json::Value other;
		other["Transforms"][0]["Type"] = "BlackHole";
		other["Transforms"][0]["Name"] = "Shared";
		other["Transforms"][0]["Sender"] = "P2";
		connectors["ConB"] = std::make_shared<DataConnector>("ConB","",other);

		ParamCollection args{
			{"Target","ConA"}
		};
		auto list = connectors.ExecuteCommand("TransformList",args);
		REQUIRE(list.size() == 3);
		CHECK(list[0]["Name"] == "Shared");
		CHECK(list[0]["Sender"].size() == 2);
		CHECK(list[2]["Name"] == "ConA Transform 2");
		TransformTestUI ui;
		CHECK(ui.Run(connectors,"TransformConfiguration","ConA #1")["ConA"]["Type"] == "BlackHole");
		CHECK(ui.Run(connectors,"TransformList","ConA")["ConA"].size() == 3);
		args["Transform"] = "Shared";
		CHECK(connectors.ExecuteCommand("TransformCurrentState",args)["RESULT"].asString().find("Ambiguous") != std::string::npos);
		CHECK(connectors.ExecuteCommand("TransformStatus",args)["RESULT"].asString().find("Ambiguous") != std::string::npos);
		args["TransformIndex"] = "0";
		auto conf = connectors.ExecuteCommand("TransformConfiguration",args);
		CHECK(conf["Index"].asUInt() == 0);
		CHECK(conf["Type"] == "IndexOffset");
		CHECK(conf["Parameters"]["Offset"] == 2);
		CHECK(connectors.ExecuteCommand("TransformCurrentState",args).isNull());
		CHECK(connectors.ExecuteCommand("TransformStatistics",args).isNull());
		CHECK(connectors.ExecuteCommand("TransformStatus",args).isNull());
		CHECK(connectors["ConA"]->GetTransforms()[0].transform->ExecuteCommand("Status",{}).isNull());
		args.erase("TransformIndex");
		args.erase("Transform");
		args["0"] = "#1";
		CHECK(connectors.ExecuteCommand("TransformConfiguration",args)["Type"] == "BlackHole");
		args.erase("0");
		args["Target"] = "ConB";
		args["Transform"] = "Shared";
		CHECK(connectors.ExecuteCommand("TransformConfiguration",args)["Sender"] == "P2");
		args["Transform"] = "missing";
		CHECK(connectors.ExecuteCommand("TransformCurrentState",args)["RESULT"] == "Bad parameter: transform not found");
		CHECK(connectors.ExecuteCommand("TransformStatus",args)["RESULT"] == "Bad parameter: transform not found");
		args["Target"] = "missing";
		CHECK(connectors.ExecuteCommand("TransformList",args)["RESULT"] == "Bad parameter: connector not found");
	}
	TestTearDown();
}

#ifdef TEST_LUA_TRANSFORM
TEST_CASE("Lua transform state through connector UI")
{
	TestSetup();
	{
		ThreadPool pool(1);
		const auto file = std::filesystem::temp_directory_path() /
		                  ("odc_tx_ui_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".lua");
		struct FileGuard { std::filesystem::path path; ~FileGuard() { std::error_code ec; std::filesystem::remove(path,ec); } } guard{file};
		std::ofstream(file) << R"lua(
local count = 0
function GetCurrentState()
  return { count = count }
end
function GetStatistics()
  return { events = count }
end
function GetStatus()
  return { active = true, count = count }
end
function Event(event, allow)
  count = 42
  allow(event)
end
)lua";
		Json::Value config;
		config["Transforms"][0]["Type"] = "Lua";
		config["Transforms"][0]["Name"] = "Script";
		config["Transforms"][0]["Sender"] = "P0";
		config["Transforms"][0]["Parameters"]["LuaFile"] = file.string();
		DataConnectorCollection connectors;
		connectors["Con"] = std::make_shared<DataConnector>("Con","",config);
		REQUIRE(connectors["Con"]->GetTransforms().size() == 1);
		TransformTestUI ui;
		CHECK(ui.Run(connectors,"TransformCurrentState","Con Script")["Con"]["count"].asInt() == 0);
		CHECK(ui.Run(connectors,"TransformStatistics","Con Script")["Con"]["events"].asInt() == 0);
		CHECK(ui.Run(connectors,"TransformStatus","Con Script")["Con"]["active"].asBool());
		CHECK(ui.Run(connectors,"TransformStatus","Con #0")["Con"]["count"].asInt() == 0);
		std::atomic_bool completed{false};
		auto event = std::make_shared<EventInfo>(EventType::Analog);
		event->SetPayload<EventType::Analog>(1.0);
		auto allow = std::make_shared<std::function<void(std::shared_ptr<EventInfo>)>>([&](auto){ completed = true; });
		connectors["Con"]->GetTransforms()[0].transform->Event(event,allow);
		const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
		while(!completed && std::chrono::steady_clock::now() < deadline)
			std::this_thread::yield();
		REQUIRE(completed);
		CHECK(ui.Run(connectors,"TransformCurrentState","Con Script")["Con"]["count"].asInt() == 42);
		CHECK(ui.Run(connectors,"TransformStatistics","Con Script")["Con"]["events"].asInt() == 42);
		CHECK(ui.Run(connectors,"TransformStatus","Con Script")["Con"]["count"].asInt() == 42);
		// Replacing a connector cannot leave a stale transform UI entry.
		connectors["Con"].reset();
		connectors["Con"] = std::make_shared<DataConnector>("Con","",Json::Value());
		CHECK(ui.Run(connectors,"TransformList","Con")["Con"].empty());
		CHECK(ui.Run(connectors,"TransformCurrentState","Con Script")["Con"]["RESULT"] == "Bad parameter: transform not found");
	}
	TestTearDown();
}
#endif
