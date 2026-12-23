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
 * ReloadTests.cpp
 *
 *  Author: Neil Stephens
 *
 * Tests of the DataConcentrator's detection of changed config on reload.
 * Null ports are used: they read their config files but ignore the contents.
 */

#include "../../opendatacon/DataConcentrator.h"
#include <opendatacon/Translation.h>
#include <opendatacon/spdlog.h>
#include <catch.hpp>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#define SUITE(name) "ReloadTestSuite - " name

class TestHook
{
public:
	static const DataPort* GetDataconPort(std::shared_ptr<DataConcentrator> DC, const std::string& Name)
	{
		auto smart = std::static_pointer_cast<DataPort>(DC->DataPorts.at(Name));
		return smart.get();
	}
	static std::shared_ptr<DataConnector> GetDataconConnector(std::shared_ptr<DataConcentrator> DC, const std::string& Name)
	{
		return std::static_pointer_cast<DataConnector>(DC->DataConnectors.at(Name));
	}
	static std::set<std::string> GetLogSinkNames(std::shared_ptr<DataConcentrator> DC)
	{
		std::set<std::string> names;
		for(const auto& [name,sink] : DC->LogSinks)
			names.insert(name);
		return names;
	}
	static std::weak_ptr<DataPort> GetDataconPortWeak(std::shared_ptr<DataConcentrator> DC, const std::string& Name)
	{
		return std::static_pointer_cast<DataPort>(DC->DataPorts.at(Name));
	}
};

namespace
{

void WriteTestFile(const std::string& filename, const std::string& content)
{
	std::ofstream fout(filename);
	REQUIRE_FALSE(fout.fail());
	fout << content;
	fout.close();
}

//windows platforms need time to close files before they're read
void WaitForFiles()
{
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

//Whether a thing (a port or connector) was replaced by a reload. The old one is destroyed before the new one is made,
//	so a replacement can land at the same address: it's replaced if the old one is gone, or the name is somewhere else
template <typename T>
struct Watch
{
	std::weak_ptr<T> Weak;
	const T* Address;
};

bool WaitFor(const std::function<bool()>& condition)
{
	for(int i = 0; i < 50 && !condition(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	return condition();
}

struct Datacon
{
	std::shared_ptr<DataConcentrator> TheDataConcentrator;
	std::shared_ptr<std::thread> RunThread;
};

Datacon StartupDatacon(const std::string& config_filename)
{
	INFO("Constructing TheDataConcentrator");
	auto TheDataConcentrator = std::make_shared<DataConcentrator>(config_filename);
	REQUIRE(TheDataConcentrator);
	INFO("Building TheDataConcentrator");
	TheDataConcentrator->Build();
	INFO("Running TheDataConcentrator");
	auto run_thread = std::make_shared<std::thread>([=](){TheDataConcentrator->Run();});
	return {TheDataConcentrator,run_thread};
}

void ShutdownDatacon(Datacon& datacon)
{
	datacon.TheDataConcentrator->Shutdown();

	//give some time for clean shutdown
	for(unsigned int i = 0; !datacon.TheDataConcentrator->isShutDown() && i < 150; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	//time for async log write
	std::this_thread::sleep_for(std::chrono::milliseconds(100));

	CHECK(datacon.TheDataConcentrator->isShutDown());
	if(datacon.TheDataConcentrator->isShutDown())
		datacon.RunThread->join();
	else
		datacon.RunThread->detach();

	datacon.TheDataConcentrator.reset();
	odc::spdlog_flush_all();
	odc::spdlog_drop_all();
	odc::spdlog_shutdown();
}

}

TEST_CASE(SUITE("Files inherited by ConfOverrides"))
{
	const std::vector<std::string> test_files =
	{
		"reload_inherit.conf", "reload_inherit_a.conf", "reload_inherit_nested.conf", "reload_inherit_leaf.conf", "reload_inherit_unchanged.conf"
	};

	WriteTestFile("reload_inherit.conf", R"001(
{
	"LogName" : "reload_inherit_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [],
	"Ports" :
	[
		{ "Name" : "InheritsChanged",   "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_inherit_a.conf"] } },
		{ "Name" : "InheritsNested",    "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_inherit_nested.conf"] } },
		{ "Name" : "InheritsUnchanged", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_inherit_unchanged.conf"] } }
	],
	"Connectors" : []
}
)001");
	//(what's in the inherited files doesn't matter to a Null port, only that it changes)
	const auto content = [](const size_t version)
				   {
					   return R"001({ "Version" : )001"+std::to_string(version)+" }";
				   };
	WriteTestFile("reload_inherit_a.conf", content(1));
	WriteTestFile("reload_inherit_unchanged.conf", content(1));
	//one file inherits another, and it's the second one that will change
	WriteTestFile("reload_inherit_nested.conf", R"001({ "Inherits" : ["reload_inherit_leaf.conf"] })001");
	WriteTestFile("reload_inherit_leaf.conf", content(1));

	WaitForFiles();
	auto datacon = StartupDatacon("reload_inherit.conf");
	auto& TheDataConcentrator = datacon.TheDataConcentrator;

	auto Watching = [&](const std::string& name)
			    {
				    return Watch<DataPort>{TestHook::GetDataconPortWeak(TheDataConcentrator,name), TestHook::GetDataconPort(TheDataConcentrator,name)};
			    };
	auto Replaced = [&](const std::string& name, const Watch<DataPort>& watch)
			    {
				    return watch.Weak.expired() || TestHook::GetDataconPort(TheDataConcentrator,name) != watch.Address;
			    };
	auto WaitForReplaced = [&](const std::string& name, const Watch<DataPort>& watch)
				     {
					     return WaitFor([&]{ return Replaced(name,watch); });
				     };

	//let it get going
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	const auto changed = Watching("InheritsChanged");
	const auto nested = Watching("InheritsNested");
	const auto unchanged = Watching("InheritsUnchanged");

	INFO("ReloadConfig: nothing changed");
	CHECK(TheDataConcentrator->ReloadConfig());
	CHECK_FALSE(Replaced("InheritsChanged",changed));
	CHECK_FALSE(Replaced("InheritsNested",nested));
	CHECK_FALSE(Replaced("InheritsUnchanged",unchanged));

	//change the content of two of the inherited files (not the main config, and not the names of the files)
	WriteTestFile("reload_inherit_a.conf", content(2));
	WriteTestFile("reload_inherit_leaf.conf", content(2));

	WaitForFiles();
	INFO("ReloadConfig: changed content of inherited files");
	CHECK(TheDataConcentrator->ReloadConfig("reload_inherit.conf",0));
	CHECK(WaitForReplaced("InheritsChanged",changed));
	CHECK(WaitForReplaced("InheritsNested",nested));
	CHECK_FALSE(Replaced("InheritsUnchanged",unchanged));

	ShutdownDatacon(datacon);

	for(const auto& filename : test_files)
		std::remove(filename.c_str());
	std::remove("reload_inherit_test.log");
}

//Every kind of change that makes reload replace a port (or not), in one reload from one main config to another.
//Ports that should be left alone are included, to check that nothing is replaced unnecessarily.
TEST_CASE(SUITE("Change detection"))
{
	const std::vector<std::string> test_files =
	{
		"reload_detect_1.conf", "reload_detect_2.conf", "reload_detect_file.conf", "reload_detect_inheriting.conf",
		"reload_detect_leaf.conf", "reload_detect_old_name.conf", "reload_detect_new_name.conf", "reload_detect_same_name.conf",
		"reload_detect_ov_old.conf", "reload_detect_ov_new.conf", "reload_detect_ov_same.conf"
	};
	const auto main_conf = [](const std::string& ports)
				     {
					     return R"001(
{
	"LogName" : "reload_detect_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [],
	"Ports" :
	[
)001"+ports+R"001(
	],
	"Connectors" : []
}
)001";
				     };

	//the first config
	WriteTestFile("reload_detect_1.conf", main_conf(R"001(
		{ "Name" : "Same",              "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "TypeChanged",       "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "LibraryChanged",    "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "OverridesChanged",  "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Setting" : 1 } },
		{ "Name" : "FileContent",       "Type" : "Null", "ConfFilename" : "reload_detect_file.conf", "ConfOverrides" : {} },
		{ "Name" : "FileInheritedContent", "Type" : "Null", "ConfFilename" : "reload_detect_inheriting.conf", "ConfOverrides" : {} },
		{ "Name" : "FileNameChanged",   "Type" : "Null", "ConfFilename" : "reload_detect_old_name.conf", "ConfOverrides" : {} },
		{ "Name" : "FileNameChangedSameContent", "Type" : "Null", "ConfFilename" : "reload_detect_old_name.conf", "ConfOverrides" : {} },
		{ "Name" : "InheritsRenamed",   "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_old.conf"] } },
		{ "Name" : "InheritsRenamedSameContent", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_old.conf"] } },
		{ "Name" : "InheritsCountChanged", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_old.conf"] } },
		{ "Name" : "Deleted",           "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} }
	)001"));
	//the second config: the same ports, except for the changes, one deleted, and one created
	WriteTestFile("reload_detect_2.conf", main_conf(R"001(
		{ "Name" : "Same",              "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "TypeChanged",       "Type" : "OtherNull", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "LibraryChanged",    "Type" : "Null", "Library" : "OtherLib", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "OverridesChanged",  "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Setting" : 2 } },
		{ "Name" : "FileContent",       "Type" : "Null", "ConfFilename" : "reload_detect_file.conf", "ConfOverrides" : {} },
		{ "Name" : "FileInheritedContent", "Type" : "Null", "ConfFilename" : "reload_detect_inheriting.conf", "ConfOverrides" : {} },
		{ "Name" : "FileNameChanged",   "Type" : "Null", "ConfFilename" : "reload_detect_new_name.conf", "ConfOverrides" : {} },
		{ "Name" : "FileNameChangedSameContent", "Type" : "Null", "ConfFilename" : "reload_detect_same_name.conf", "ConfOverrides" : {} },
		{ "Name" : "InheritsRenamed",   "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_new.conf"] } },
		{ "Name" : "InheritsRenamedSameContent", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_same.conf"] } },
		{ "Name" : "InheritsCountChanged", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_detect_ov_old.conf", "reload_detect_ov_old.conf"] } },
		{ "Name" : "Created",           "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} }
	)001"));
	//(what's in the files doesn't matter to a Null port, only whether it changes)
	WriteTestFile("reload_detect_file.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_detect_inheriting.conf", R"001({ "Inherits" : ["reload_detect_leaf.conf"] })001");
	WriteTestFile("reload_detect_leaf.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_detect_old_name.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_detect_ov_old.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_detect_ov_new.conf", R"001({ "Version" : 3 })001");
	WriteTestFile("reload_detect_ov_same.conf", R"001({ "Version" : 1 })001");

	WaitForFiles();
	auto datacon = StartupDatacon("reload_detect_1.conf");
	auto& TheDataConcentrator = datacon.TheDataConcentrator;
	std::this_thread::sleep_for(std::chrono::milliseconds(500));

	const auto Exists = [&](const std::string& name)
				  {
					  try
					  {
						  TestHook::GetDataconPort(TheDataConcentrator,name);
						  return true;
					  }
					  catch(const std::exception&)
					  {
						  return false;
					  }
				  };
	const auto Replaced = [&](const std::string& name, const Watch<DataPort>& watch)
				    {
					    return Exists(name) && (watch.Weak.expired() || TestHook::GetDataconPort(TheDataConcentrator,name) != watch.Address);
				    };
	const std::vector<std::string> replaced_names = {"TypeChanged", "LibraryChanged", "OverridesChanged", "FileContent", "FileInheritedContent", "FileNameChanged", "InheritsRenamed", "InheritsCountChanged"};
	const std::vector<std::string> kept_names = {"Same", "FileNameChangedSameContent", "InheritsRenamedSameContent"};
	std::map<std::string,Watch<DataPort>> watches;
	for(const auto& names : {replaced_names, kept_names, std::vector<std::string>{"Deleted"}
	    })
		for(const auto& name : names)
			watches[name] = Watch<DataPort>{TestHook::GetDataconPortWeak(TheDataConcentrator,name), TestHook::GetDataconPort(TheDataConcentrator,name)}
	;
	CHECK_FALSE(Exists("Created"));

	//change the content of the files (the names of the files in the configs are the same)
	WriteTestFile("reload_detect_file.conf", R"001({ "Version" : 2 })001");
	WriteTestFile("reload_detect_leaf.conf", R"001({ "Version" : 2 })001");
	//a different name for the file: with different content for FileNameChanged, and the same content for FileNameChangedSameContent
	//(only the content of the files is compared, not their names)
	WriteTestFile("reload_detect_new_name.conf", R"001({ "Version" : 3 })001");
	WriteTestFile("reload_detect_same_name.conf", R"001({ "Version" : 1 })001");

	WaitForFiles();
	INFO("ReloadConfig: changing the main config");
	CHECK(TheDataConcentrator->ReloadConfig("reload_detect_2.conf",0));

	for(const auto& name : replaced_names)
	{
		INFO("Expecting replaced: " << name);
		CHECK(WaitFor([&](){return Replaced(name,watches[name]);}));
	}
	CHECK(WaitFor([&](){return Exists("Created");}));
	CHECK(WaitFor([&](){return !Exists("Deleted");}));
	for(const auto& name : kept_names)
	{
		INFO("Expecting untouched: " << name);
		CHECK(Exists(name));
		CHECK_FALSE(Replaced(name,watches[name]));
	}

	ShutdownDatacon(datacon);

	for(const auto& filename : test_files)
		std::remove(filename.c_str());
	std::remove("reload_detect_test.log");
}

//The same detection for Connectors. A Connector isn't replaced when a Port it connects is replaced: it's given the new Port's address.
TEST_CASE(SUITE("Change detection - Connectors"))
{
	const std::vector<std::string> test_files =
	{
		"reload_conn_1.conf", "reload_conn_2.conf", "reload_conn_file.conf", "reload_conn_inheriting.conf", "reload_conn_leaf.conf",
		"reload_conn_ov_old.conf", "reload_conn_ov_new.conf", "reload_conn_ov_same.conf"
	};
	const auto main_conf = [](const std::string& ports, const std::string& connectors)
				     {
					     return R"001(
{
	"LogName" : "reload_conn_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [],
	"Ports" :
	[
)001"+ports+R"001(
	],
	"Connectors" :
	[
)001"+connectors+R"001(
	]
}
)001";
				     };
	const auto connection = [](const std::string& name)
					{
						return R"001({ "Connections" : [{ "Name" : ")001"+name+R"001(", "Port1" : "PortB", "Port2" : "PortC" }] })001";
					};
	const auto connector = [&](const std::string& name, const std::string& conf_filename, const std::string& overrides)
				     {
					     return R"001({ "Name" : ")001"+name+R"001(", "ConfFilename" : ")001"+conf_filename+R"001(", "ConfOverrides" : )001"+overrides+" }";
				     };
	const auto join = [](const std::vector<std::string>& items)
				{
					std::string joined;
					for(const auto& item : items)
						joined += (joined.empty() ? "" : ",\n")+item;
					return joined;
				};
	const auto ports = [](const std::string& port_a_setting)
				 {
					 return R"001(
		{ "Name" : "PortA", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Setting" : )001"+port_a_setting+R"001( } },
		{ "Name" : "PortB", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "PortC", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} })001";
				 };
	const auto inherits = [&](const std::string& filename)
				    {
					    return R"001({ "Connections" : [{ "Name" : "Link", "Port1" : "PortB", "Port2" : "PortC" }], "Inherits" : [")001"+filename+R"001("] })001";
				    };

	WriteTestFile("reload_conn_1.conf", main_conf(ports("1"), join(
	{
		connector("Same", "", connection("Link")),
		connector("PortReplaced", "", R"001({ "Connections" : [{ "Name" : "Link", "Port1" : "PortA", "Port2" : "PortB" }] })001"),
		connector("OverridesChanged", "", connection("Link1")),
		connector("FileContent", "reload_conn_file.conf", connection("Link")),
		connector("FileInheritedContent", "reload_conn_inheriting.conf", connection("Link")),
		connector("InheritsContent", "", inherits("reload_conn_ov_old.conf")),
		connector("InheritsRenamed", "", inherits("reload_conn_ov_old.conf")),
		connector("InheritsRenamedSameContent", "", inherits("reload_conn_ov_old.conf")),
		connector("Deleted", "", connection("Link"))
	})));
	WriteTestFile("reload_conn_2.conf", main_conf(ports("2"), join(
	{
		connector("Same", "", connection("Link")),
		connector("PortReplaced", "", R"001({ "Connections" : [{ "Name" : "Link", "Port1" : "PortA", "Port2" : "PortB" }] })001"),
		connector("OverridesChanged", "", connection("Link2")),
		connector("FileContent", "reload_conn_file.conf", connection("Link")),
		connector("FileInheritedContent", "reload_conn_inheriting.conf", connection("Link")),
		connector("InheritsContent", "", inherits("reload_conn_ov_old.conf")),
		connector("InheritsRenamed", "", inherits("reload_conn_ov_new.conf")),
		connector("InheritsRenamedSameContent", "", inherits("reload_conn_ov_same.conf")),
		connector("Created", "", connection("Link"))
	})));
	WriteTestFile("reload_conn_file.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_conn_inheriting.conf", R"001({ "Inherits" : ["reload_conn_leaf.conf"] })001");
	WriteTestFile("reload_conn_leaf.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_conn_ov_old.conf", R"001({ "Version" : 1 })001");
	WriteTestFile("reload_conn_ov_new.conf", R"001({ "Version" : 3 })001");
	WriteTestFile("reload_conn_ov_same.conf", R"001({ "Version" : 1 })001");

	WaitForFiles();
	auto datacon = StartupDatacon("reload_conn_1.conf");
	auto& TheDataConcentrator = datacon.TheDataConcentrator;
	std::this_thread::sleep_for(std::chrono::milliseconds(500));

	const auto Exists = [&](const std::string& name)
				  {
					  try
					  {
						  TestHook::GetDataconConnector(TheDataConcentrator,name);
						  return true;
					  }
					  catch(const std::exception&)
					  {
						  return false;
					  }
				  };
	const auto Replaced = [&](const std::string& name, const Watch<DataConnector>& watch)
				    {
					    return Exists(name) && (watch.Weak.expired() || TestHook::GetDataconConnector(TheDataConcentrator,name).get() != watch.Address);
				    };
	const std::vector<std::string> replaced_names = {"OverridesChanged", "FileContent", "FileInheritedContent", "InheritsContent", "InheritsRenamed"};
	const std::vector<std::string> kept_names = {"Same", "PortReplaced", "InheritsRenamedSameContent"};
	std::map<std::string,Watch<DataConnector>> watches;
	for(const auto& names : {replaced_names, kept_names, std::vector<std::string>{"Deleted"}
	    })
		for(const auto& name : names)
		{
			const auto pConn = TestHook::GetDataconConnector(TheDataConcentrator,name);
			watches[name] = Watch<DataConnector>{pConn, pConn.get()};
		}
	CHECK_FALSE(Exists("Created"));

	WriteTestFile("reload_conn_file.conf", R"001({ "Version" : 2 })001");
	WriteTestFile("reload_conn_leaf.conf", R"001({ "Version" : 2 })001");
	WriteTestFile("reload_conn_ov_old.conf", R"001({ "Version" : 2 })001");

	WaitForFiles();
	INFO("ReloadConfig: changing the main config");
	CHECK(TheDataConcentrator->ReloadConfig("reload_conn_2.conf",0));

	for(const auto& name : replaced_names)
	{
		INFO("Expecting replaced: " << name);
		CHECK(WaitFor([&](){return Replaced(name,watches[name]);}));
	}
	CHECK(WaitFor([&](){return Exists("Created");}));
	CHECK(WaitFor([&](){return !Exists("Deleted");}));
	for(const auto& name : kept_names)
	{
		INFO("Expecting untouched: " << name);
		CHECK(Exists(name));
		CHECK_FALSE(Replaced(name,watches[name]));
	}

	ShutdownDatacon(datacon);

	for(const auto& filename : test_files)
		std::remove(filename.c_str());
	std::remove("reload_conn_test.log");
}

//A loop of inherited files must neither hang nor crash reload, whether it was already there or the reload introduces it.
TEST_CASE(SUITE("Inherits loops"))
{
	const std::vector<std::string> test_files =
	{
		"reload_loop.conf", "reload_loop_a.conf", "reload_loop_b.conf", "reload_loop_new.conf"
	};
	WriteTestFile("reload_loop.conf", R"001(
{
	"LogName" : "reload_loop_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [],
	"Ports" :
	[
		{ "Name" : "LoopUnchanged",  "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_loop_a.conf"] } },
		{ "Name" : "LoopIntroduced", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : { "Inherits" : ["reload_loop_new.conf"] } }
	],
	"Connectors" : []
}
)001");
	WriteTestFile("reload_loop_a.conf", R"001({ "Inherits" : ["reload_loop_b.conf"] })001");
	WriteTestFile("reload_loop_b.conf", R"001({ "Inherits" : ["reload_loop_a.conf"] })001");
	WriteTestFile("reload_loop_new.conf", R"001({ "Version" : 1 })001");
	WaitForFiles();

	auto datacon = StartupDatacon("reload_loop.conf");
	auto& TheDataConcentrator = datacon.TheDataConcentrator;
	std::this_thread::sleep_for(std::chrono::milliseconds(500));

	const auto Watching = [&](const std::string& name)
				    {
					    return Watch<DataPort>{TestHook::GetDataconPortWeak(TheDataConcentrator,name), TestHook::GetDataconPort(TheDataConcentrator,name)};
				    };
	const auto Replaced = [&](const std::string& name, const Watch<DataPort>& watch)
				    {
					    return watch.Weak.expired() || TestHook::GetDataconPort(TheDataConcentrator,name) != watch.Address;
				    };
	const auto unchanged = Watching("LoopUnchanged");
	const auto introduced = Watching("LoopIntroduced");

	WriteTestFile("reload_loop_new.conf", R"001({ "Inherits" : ["reload_loop_a.conf"] })001");
	WaitForFiles();

	INFO("ReloadConfig: introducing a loop");
	CHECK(TheDataConcentrator->ReloadConfig("reload_loop.conf",0));
	CHECK(WaitFor([&]{ return Replaced("LoopIntroduced",introduced); }));
	CHECK_FALSE(Replaced("LoopUnchanged",unchanged));

	ShutdownDatacon(datacon);

	for(const auto& filename : test_files)
		std::remove(filename.c_str());
	std::remove("reload_loop_test.log");
}

//Plugins that aren't UIs: what a library is, is decided by what it exports
TEST_CASE(SUITE("Plugins - log sinks, translation and a library that is none of those"))
{
	const auto main_conf = [](const std::string& plugins, const std::string& more = "")
				     {
					     return R"001(
{
	"LogName" : "reload_plugins_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
)001"+more+R"001(
	"Plugins" : [
)001"+plugins+R"001(
	],
	"Ports" : [ { "Name" : "Port", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} } ],
	"Connectors" : []
}
)001";
				     };
	const std::string tcp_sink = R"001({ "Name" : "tcplog", "Type" : "TCPLogging", "ConfFilename" : "",
		"ConfOverrides" : { "IP" : "127.0.0.1", "Port" : "21097", "TCPClientServer" : "SERVER", "LogLevel" : "info" } })001";
	//(libODC is a library, but it's not a plugin of any kind)
	const std::string not_a_plugin = R"001({ "Name" : "notaplugin", "Type" : "ODC", "ConfFilename" : "" })001";
	const std::string syslog_sink = R"001({ "Name" : "syslog2", "Type" : "SyslogLogging", "ConfFilename" : "", "ConfOverrides" : { "Host" : "127.0.0.1" } })001";

	//the old log config is an error, and doesn't make a sink
	WriteTestFile("reload_plugins_1.conf", main_conf(tcp_sink+",\n"+syslog_sink+",\n"+not_a_plugin, R"001("TCPLog" : { "IP" : "127.0.0.1", "Port" : "21098", "TCPClientServer" : "SERVER" },)001"));
	WriteTestFile("reload_plugins_2.conf", main_conf(syslog_sink));
	WaitForFiles();

	auto datacon = StartupDatacon("reload_plugins_1.conf");
	auto& TheDataConcentrator = datacon.TheDataConcentrator;
	auto sinks = TestHook::GetLogSinkNames(TheDataConcentrator);
	CHECK(sinks.count("tcplog") == 1);
	CHECK(sinks.count("syslog2") == 1);
	CHECK(sinks.count("tcp") == 0);
	CHECK(sinks.count("notaplugin") == 0);

	//a removed plugin's sink goes, and the other stays
	CHECK(TheDataConcentrator->ReloadConfig("reload_plugins_2.conf",0));
	sinks = TestHook::GetLogSinkNames(TheDataConcentrator);
	CHECK(sinks.count("tcplog") == 0);
	CHECK(sinks.count("syslog2") == 1);

	ShutdownDatacon(datacon);
	for(const auto& filename : {"reload_plugins_1.conf", "reload_plugins_2.conf", "reload_plugins_test.log"})
		std::remove(filename);
}

//A C API library (the CTestModule, which records its calls to a file) loaded as a connector's transform
TEST_CASE(SUITE("A C API library is a connector's transform"))
{
	std::remove("reload_c_record.txt");
	WriteTestFile("reload_c.conf", R"001(
{
	"LogName" : "reload_c_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [],
	"Ports" :
	[
		{ "Name" : "PortA", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} },
		{ "Name" : "PortB", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} }
	],
	"Connectors" :
	[
		{ "Name" : "Conn", "ConfFilename" : "", "ConfOverrides" :
			{
				"Connections" : [{ "Name" : "Link", "Port1" : "PortA", "Port2" : "PortB" }],
				"Transforms" : [{ "Type" : "CTestTransform", "Library" : "CTestModule", "Sender" : "PortA", "Parameters" : { "Record" : "reload_c_record.txt" } }]
			}
		}
	]
}
)001");
	WaitForFiles();

	const auto read_record = []
					 {
						 std::ifstream fin("reload_c_record.txt");
						 std::stringstream ss;
						 ss << fin.rdbuf();
						 return ss.str();
					 };
	auto datacon = StartupDatacon("reload_c.conf");
	//the host calls from enable() are made once the timer (which is a host call too) fires
	CHECK(WaitFor([&]{return read_record().find("transform_timer 0") != std::string::npos;}));
	ShutdownDatacon(datacon);

	const auto record = read_record();
	INFO(record);
	//the create call gets (type, name), the host's config and timers work, and what's created is destroyed
	CHECK(record.find("transform_create CTestTransform ") != std::string::npos);
	CHECK(record.find("transform_enable config\n") != std::string::npos);
	CHECK(record.find("transform_disable\n") != std::string::npos);
	CHECK(record.find("transform_destroy\n") != std::string::npos);

	for(const auto& filename : {"reload_c.conf", "reload_c_test.log", "reload_c_record.txt"})
		std::remove(filename);
}

#ifdef ODC_LUA_CODECS
TEST_CASE(SUITE("Plugins - a translation plugin adds codec types before the ports are made"))
{
	WriteTestFile("reload_codecs.conf", R"001(
{
	"LogName" : "reload_codecs_test.log",
	"LogFileSizekB" : 1000,
	"NumLogFiles" : 1,
	"LogLevel" : "debug",
	"ConsoleLevel" : "warning",
	"Plugins" : [ { "Name" : "Lua", "Type" : "LuaCodecs", "ConfFilename" : "" } ],
	"Ports" : [ { "Name" : "Producer", "Type" : "Null", "ConfFilename" : "", "ConfOverrides" : {} } ],
	"Connectors" : []
}
)001");
	WaitForFiles();
	CHECK_FALSE(odc::TranslationFactory::IsRegistered("Lua"));
	auto datacon = StartupDatacon("reload_codecs.conf");
	CHECK(odc::TranslationFactory::IsRegistered("Lua"));
	ShutdownDatacon(datacon);
	std::remove("reload_codecs.conf");
	std::remove("reload_codecs_test.log");
}
#endif
