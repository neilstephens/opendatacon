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
 * DataConcentrator.cpp
 *
 *  Created on: 15/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "DataConcentrator.h"
#include "NullPort.h"
#include "CAPI/C_Port.h"
#include "CAPI/C_Translation.h"
#include "CAPI/C_UI.h"
#include "CAPI/C_Transform.h"
#include <opendatacon/IOTypesJSON.h>
#include <opendatacon/asio.h>
#include <opendatacon/asio_syslog_spdlog_sink.h>
#include <opendatacon/filter_spdlog_sink.h>
#include <opendatacon/spdlog.h>
#include <opendatacon/util.h>
#include <opendatacon/version.h>
#include <spdlog/async.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/fmt/ostr.h>
#include <thread>
#include <set>

size_t DataConcentrator::reload_disable_delay_s = 5;

using filter_file_sink = odc::filter_spdlog_sink_mt<spdlog::sinks::rotating_file_sink_mt>;
using filter_console_sink = odc::filter_spdlog_sink_mt<spdlog::sinks::stdout_color_sink_mt>;
using filter_syslog_sink = odc::filter_spdlog_sink_mt<odc::asio_syslog_spdlog_sink_mt>;
using filter_tcp_sink = odc::filter_spdlog_sink_mt<spdlog::sinks::ostream_sink_mt>;

// Apply an spdlog pattern formatter to a sink. No-op when fmt is empty (preserves spdlog default).
inline std::pair<bool,std::string> ApplySinkFormat(const spdlog::sink_ptr& sink, const std::string& fmt, const bool use_utc = false)
{
	auto time_type = use_utc ? spdlog::pattern_time_type::utc : spdlog::pattern_time_type::local;
	try
	{
		if(fmt.empty())
			sink->set_formatter(std::make_unique<spdlog::pattern_formatter>(time_type));
		else
			sink->set_formatter(std::make_unique<spdlog::pattern_formatter>(fmt,time_type));
	}
	catch(const spdlog::spdlog_ex& ex)
	{
		return {false,"Invalid log format pattern: "+fmt+". Error: "+std::string(ex.what())};
	}
	return {true,""};
}

// Parse an optional UTC/LOCAL time-zone token from a stream.
// Returns true for UTC, false for LOCAL/absent (default = local time).
// Leaves the stream position unchanged if the next token is neither UTC nor LOCAL.
inline bool extract_UTC_LOCAL(std::stringstream& ss)
{
	std::string utc_local;
	auto pos = ss.tellg();
	if(ss >> utc_local)
	{
		if(utc_local == "UTC") return true;
		if(utc_local != "LOCAL") ss.seekg(pos); // unknown token — put it back for the next consumer
	}
	return false;
}

/*
   Whenever needed we will ask for all the Sinks present,
   I don't like this personally, but due to the limitations with spdlogs,
   we need to create sinks only once can't add on the fly.
 */
inline std::vector<spdlog::sink_ptr> GetAllSinks(const std::unordered_map<std::string, spdlog::sink_ptr>& sinks)
{
	std::vector<spdlog::sink_ptr> sink_vec;
	for (auto it = sinks.begin(); it != sinks.end(); ++it)
		sink_vec.push_back(it->second);
	return sink_vec;
}

inline void AddLogger(const std::string& name, const std::unordered_map<std::string, spdlog::sink_ptr>& sinks)
{
	const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(sinks);
	auto lowest_lvl = spdlog::level::off;
	for(const auto& s : sink_vec)
		lowest_lvl = s->level() < lowest_lvl ? s->level() : lowest_lvl;
	auto pLogger = std::make_shared<spdlog::async_logger>(name, sink_vec.begin(), sink_vec.end(),
		odc::spdlog_thread_pool(), spdlog::async_overflow_policy::overrun_oldest);
	pLogger->set_level(lowest_lvl);
	odc::spdlog_register_logger(pLogger);
}

//Drop and reload all the loggers
//This may cause some log messages to be lost...
inline void ReloadLogSinks(const std::unordered_map<std::string, spdlog::sink_ptr>& sinks, size_t flush_period_s)
{
	std::vector<std::string> lognames;
	odc::spdlog_apply_all([&lognames](std::shared_ptr<spdlog::logger> log)
		{
			lognames.push_back(log->name());
		});
	odc::spdlog_flush_all();
	odc::spdlog_drop_all();
	for(const auto& name : lognames)
		AddLogger(name, sinks);

	if(flush_period_s > 0)
		odc::spdlog_flush_every(std::chrono::seconds(flush_period_s));

	BumpLogRefreshSequenceNum();
}

DataConcentrator::DataConcentrator(const std::string& FileName):
	ConfigParser(FileName),
	pIOS(odc::asio_service::Get()),
	ios_working(pIOS->make_work()),
	shutting_down(false),
	shut_down(false)
{
	// Enable loading of libraries
	InitLibaryLoading();

	//Parse the configs and create all user interfaces, ports and connections
	ProcessFile();

	if(Interfaces.empty() && DataPorts.empty() && DataConnectors.empty())
		throw std::runtime_error("No objects to manage");

	RefreshIUIResponders();

	for(auto& interface : Interfaces)
		PrepInterface(interface.second);
}

void DataConcentrator::RefreshIUIResponders()
{
	RespondersMasterCopy.clear();
	RespondersMasterCopy["DataPorts"] = &DataPorts;
	RespondersMasterCopy["DataConnectors"] = &DataConnectors;
	RespondersMasterCopy["Plugins"] = &Interfaces;
	for(auto& port : DataPorts)
	{
		auto ResponderPair = port.second->GetUIResponder();
		//if it's a different, valid responder pair, store it
		if(ResponderPair.second && RespondersMasterCopy.count(ResponderPair.first) == 0)
			RespondersMasterCopy.insert(ResponderPair);
	}
	for(auto& plugin : Interfaces)
	{
		auto ResponderPair = plugin.second->GetUIResponder();
		//if it's a different, valid responder pair, store it
		if(ResponderPair.second && RespondersMasterCopy.count(ResponderPair.first) == 0)
			RespondersMasterCopy.insert(ResponderPair);
	}
}

void DataConcentrator::PrepInterface(std::shared_ptr<IUI> interface)
{
	interface->AddCommand("shutdown",[this](std::stringstream& ss) -> Json::Value
		{
			std::thread([this](){this->Shutdown();}).detach();
			return IUIResponder::GenerateResult("Success");
		}
		,"Shutdown opendatacon");
	interface->AddCommand("reload_config",[this](std::stringstream& ss) -> Json::Value
		{
			std::string filename;
			if(!extract_delimited_string("\"'`",ss,filename))
				filename = "";
			size_t reload_delay;
			bool delay = false;
			if(ss >> reload_delay)
				delay = true;

			std::thread([this,filename,delay,reload_delay]()
				{
					if(delay)
						this->ReloadConfig(filename,reload_delay);
					else
						this->ReloadConfig(filename);
				}).detach();
			return IUIResponder::GenerateResult("Initiated");
		}
		,"Reload config file(s). Detects changed or new Ports, Connectors and log levels. Usage: reload_config [<optional_filename> <optional_delay_override>]");
	interface->AddCommand("version",[this] (std::stringstream& ss) -> Json::Value
		{
			std::istringstream ss_submodules(odc::submodules_version_string());
			Json::CharReaderBuilder JSONReader;
			Json::Value json_submodules;
			Json::parseFromStream(JSONReader,ss_submodules, &json_submodules, nullptr);

			Json::Value res;
			res["Release"] = odc::version_string();
			res["Submodules"] = json_submodules;
			res["Running config"] = odc::GetConfigVersion();
			auto& modules = res["CAPIModules"] = Json::Value(Json::objectValue);
			for(const auto& port : DataPorts)
				if(auto cPort = dynamic_cast<odc::C_Port*>(port.second.get()))
					cPort->AddModuleVersion(modules);
			for(const auto& ui : Interfaces)
				if(auto cUI = dynamic_cast<odc::C_UI*>(ui.second.get()))
					cUI->AddModuleVersion(modules);
			for(const auto& connector : DataConnectors)
				for(const auto& sender : connector.second->SenderTransforms)
					for(const auto& transform : sender.second)
						if(auto cTransform = dynamic_cast<odc::C_Transform*>(transform.get()))
							cTransform->AddModuleVersion(modules);

			return res;

		},"Print version information");
	interface->AddCommand("set_loglevel",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->SetLogLevel(ss);
		},"Set the threshold for logging");
	interface->AddCommand("set_logformat",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->SetLogFormat(ss);
		},"Set the spdlog pattern formatter string for a log sink. Usage: set_logformat <sinkname> <pattern> [UTC|LOCAL]");
	interface->AddCommand("whitelist_logfilter",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->SetLogFilter(ss,true);
		},"Set a regex filter to whitelist log messages. These act as exceptions to the blacklist filters (ie. whitelist is higher precedence)");
	interface->AddCommand("blacklist_logfilter",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->SetLogFilter(ss,false);
		},"Set a regex filter to blacklist log messages. Useful for supressing annoying log messages when you're interested in messages at the same or lower level");
	interface->AddCommand("remove_logfilter",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->RemoveLogFilter(ss);
		},"Remove a regex filter from a log sink.");
	interface->AddCommand("ls_logfilters",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->ListLogFilters();
		},"List log sink filters");
	interface->AddCommand("flush_logs",[] (std::stringstream& ss) -> Json::Value
		{
			odc::spdlog_flush_all();
			return IUIResponder::GenerateResult("Success");
		},"Flush all registered loggers and sinks");
	interface->AddCommand("add_logsink",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->AddLogSink(ss);
		},"Add a log sink. WARNING: May cause missed log messages momentarily");
	interface->AddCommand("del_logsink",[this] (std::stringstream& ss) -> Json::Value
		{
			return this->DeleteLogSink(ss);
		},"Delete a log sink. WARNING: May cause missed log messages momentarily");
	interface->AddCommand("ls_logsink",[this] (std::stringstream& ss) -> Json::Value
		{
			Json::Value res;
			this->ListLogSinks(res);
			return res;
		},"List the names of all the log sinks");
	interface->AddCommand("spoof_event",[this] (std::stringstream& ss) -> Json::Value
		{
			return SpoofEvent(ss);
		},"Usage: spoof_event <sender IOHandler> <receiver IOHandler> <EventInfo JSON>. "
		R"(Example EventInfo: {"EventType":"ControlRelayOutputBlock","Index":1234,"SourcePort":"Fake","Payload":{"ControlCode":"LATCH_OFF"}} )"
		R"(Another: '{"EventType":"Analog","Index":34,"Timestamp":"2050-12-12 01:02:33.444","Payload":666}' )"
		R"(And Another: {"EventType":"Analog","Index":1,"QualityFlags":"COMM_LOST|LOCAL_FORCED"} ...Etc)");

	interface->SetResponders(RespondersMasterCopy);
}

DataConcentrator::~DataConcentrator()
{}

inline void DataConcentrator::ListLogSinks(Json::Value& out)
{
	out["Sinks"] = Json::Value(Json::arrayValue);
	Json::ArrayIndex n = 0;
	for (auto it = LogSinks.begin(); it != LogSinks.end(); ++it)
		out["Sinks"][n++] = it->first;
}
inline void DataConcentrator::ListLogLevels(Json::Value& out)
{
	out["Levels"] = Json::Value(Json::arrayValue);
	Json::ArrayIndex n = 0;
	for(uint8_t i = 0; i < 7; i++)
		out["Levels"][n++] = spdlog::level::level_string_views[i].data();
}


Json::Value DataConcentrator::SetLogLevel(std::stringstream& ss)
{
	Json::Value result;
	std::string sinkname;
	std::string level_str;
	if(ss>>sinkname && ss>>level_str)
	{
		bool valid_name = false;
		for(const auto& sink : LogSinks)
			if(sink.first == sinkname)
				valid_name = true;

		bool fail = false;

		if (!valid_name)
		{
			fail = true;
			result = IUIResponder::GenerateResult("Log sink not found.");
			ListLogSinks(result);
		}
		auto new_level = spdlog::level::from_str(level_str);
		if(new_level == spdlog::level::off && level_str != "off")
		{
			fail = true;
			result = IUIResponder::GenerateResult("Invalid log level.");
			ListLogLevels(result);
		}

		if(!fail)
		{
			LogSinks[sinkname]->set_level(new_level);

			//now set all the logger levels to the lowest sink level
			for(auto& [sname,sink] : LogSinks)
				if(new_level > sink->level())
					new_level = sink->level();
			odc::spdlog_apply_all([new_level](std::shared_ptr<spdlog::logger> log)
				{
					log->set_level(new_level);
				});
			BumpLogRefreshSequenceNum();

			result = IUIResponder::GenerateResult("Success");
		}
	}
	else
	{
		result = IUIResponder::GenerateResult("Usage: set_loglevel <sinkname> <level>");
		ListLogSinks(result);
		ListLogLevels(result);
	}
	return result;
}

Json::Value DataConcentrator::SetLogFormat(std::stringstream& ss)
{
	Json::Value result;
	std::string sinkname;
	std::string fmt;
	// Pattern strings contain spaces so use the same delimited extraction as regex filters.
	if(ss >> sinkname && extract_delimited_string("\"'`/", ss, fmt))
	{
		bool valid_name = false;
		for(const auto& sink : LogSinks)
			if(sink.first == sinkname)
				valid_name = true;

		if(!valid_name)
		{
			result = IUIResponder::GenerateResult("Log sink not found.");
			ListLogSinks(result);
		}
		else
		{
			bool use_utc = extract_UTC_LOCAL(ss);
			auto [success,err_str] = ApplySinkFormat(LogSinks[sinkname], fmt, use_utc);
			result = success ? IUIResponder::GenerateResult("Success") : IUIResponder::GenerateResult(err_str);
		}
	}
	else
	{
		result = IUIResponder::GenerateResult("Usage: set_logformat <sinkname> <pattern> [UTC|LOCAL]");
		ListLogSinks(result);
	}
	return result;
}

Json::Value DataConcentrator::SetLogFilter(std::stringstream& ss, bool isWhite)
{
	Json::Value result;
	std::string sinkname;
	std::string regx_str;
	if(ss>>sinkname && extract_delimited_string("\"'`/",ss,regx_str))
	{
		bool valid_name = false;
		for(const auto& sink : LogSinks)
			if(sink.first == sinkname)
				valid_name = true;

		bool fail = false;

		if (!valid_name)
		{
			fail = true;
			result = IUIResponder::GenerateResult("Log sink not found.");
			ListLogSinks(result);
		}
		else
		{
			auto filter_sink = std::dynamic_pointer_cast<odc::filter_sink>(LogSinks[sinkname]);
			if(!filter_sink)
			{
				fail = true;
				result = IUIResponder::GenerateResult("Chosen log sink doesn't support native filters");
			}
			else
			{
				try
				{
					filter_sink->AddFilter(regx_str,isWhite);
				}
				catch (const std::exception& e)
				{
					fail = true;
					result = IUIResponder::GenerateResult(e.what());
				}
			}
		}

		if(!fail)
			result = IUIResponder::GenerateResult("Success");
	}
	else
	{
		result = IUIResponder::GenerateResult("Usage: <white|black>list_logfilter <sinkname> <regex>");
		ListLogSinks(result);
	}
	return result;
}

Json::Value DataConcentrator::RemoveLogFilter(std::stringstream& ss)
{
	Json::Value result;
	std::string sinkname;
	std::string regx_str;
	if(ss>>sinkname && extract_delimited_string("\"'`/",ss,regx_str))
	{
		bool valid_name = false;
		for(const auto& sink : LogSinks)
			if(sink.first == sinkname)
				valid_name = true;

		bool fail = false;

		if (!valid_name)
		{
			fail = true;
			result = IUIResponder::GenerateResult("Log sink not found.");
			ListLogSinks(result);
		}
		else
		{
			auto filter_sink = std::dynamic_pointer_cast<odc::filter_sink>(LogSinks[sinkname]);
			if(!filter_sink)
			{
				fail = true;
				result = IUIResponder::GenerateResult("Chosen log sink doesn't support native filters");
			}
			else if(filter_sink->RemoveFilter(regx_str) == 0)
			{
				fail = true;
				result = IUIResponder::GenerateResult("Zero filters removed.");
			}
		}

		if(!fail)
			result = IUIResponder::GenerateResult("Success");
	}
	else
	{
		result = IUIResponder::GenerateResult("Usage: <white|black>list_logfilter <sinkname> <regex>");
		ListLogSinks(result);
	}
	return result;
}

Json::Value DataConcentrator::ListLogFilters()
{
	auto result = Json::Value(Json::objectValue);
	for(const auto& [sinkName,pSink] : LogSinks)
	{
		result[sinkName] = Json::Value(Json::objectValue);
		auto pFilterSink = std::dynamic_pointer_cast<odc::filter_sink>(pSink);
		if(pFilterSink)
		{
			for(const auto white : {true,false})
				for(const auto& filt : pFilterSink->GetFilters(white))
					result[sinkName][white ? "WhiteList" : "BlackList"].append(filt);
		}
	}
	return result;
}

inline std::shared_ptr<spdlog::sinks::sink> MakeLuaLogSink(const std::string& Name, const std::string& LuaFile, const Json::Value& Config)
{
	std::string libfilename(GetLibFileName("LuaLogSink"));
	auto LuaLogLib = LoadModule(libfilename);
	if(!LuaLogLib)
		throw std::runtime_error("Failed to load Lua library.");

	auto new_lua_sink = reinterpret_cast<spdlog::sinks::sink*(*)(const std::string& Name, const std::string& LuaFile, const Json::Value& Config)>(LoadSymbol(LuaLogLib, "new_LuaLogSink"));
	auto del_lua_sink = reinterpret_cast<void (*)(spdlog::sinks::sink* pLuaLogSink)>(LoadSymbol(LuaLogLib, "delete_LuaLogSink"));

	auto cleanup = [=](spdlog::sinks::sink* pLuaSink)
			   {
				   del_lua_sink(pLuaSink);
				   UnLoadModule(LuaLogLib);
			   };

	return std::shared_ptr<spdlog::sinks::sink>(new_lua_sink(Name, LuaFile, Config),[=](spdlog::sinks::sink* pLuaLogSink){cleanup(pLuaLogSink);});
}

Json::Value DataConcentrator::AddLogSink(std::stringstream& ss, bool doReload)
{
	std::string sinkname;
	std::string sinklevel;
	std::string sinktype;

	if(ss>>sinkname && ss>>sinklevel && ss>>sinktype)
	{
		if(LogSinks.find(sinkname) == LogSinks.end())
		{
			std::stringstream level_params;
			level_params << sinkname << " " << sinklevel;

			if(sinktype == "SYSLOG")
			{
				std::string host;
				if(ss>>host)
				{
					std::string port = "514";
					std::string local_host = "-";
					std::string app = "opendatacon";
					std::string category = "-";

					if(ss>>port)
						if(ss>>local_host)
							if(ss>>app)
								ss>>category;

					auto syslog_sink = std::make_shared<filter_syslog_sink>(
						*pIOS,host,port,1,local_host,app,category);
					syslog_sink->set_level(spdlog::level::off);

					std::string fmt;
					if(extract_delimited_string("\"'`/",ss,fmt))
					{
						bool use_utc = extract_UTC_LOCAL(ss);
						auto [success,err_str] = ApplySinkFormat(syslog_sink, fmt, use_utc);
						if(!success)
							return IUIResponder::GenerateResult(err_str);
					}

					LogSinks[sinkname] = syslog_sink;
				}
				else
				{
					return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> SYSLOG <host> [ <port> [ <localhost> [ <appname> [ <category> [ <format_pattern> [ UTC|LOCAL ]]]]]]");
				}
			}
			else if(sinktype == "TCP")
			{
				std::string host;
				std::string tcp_port;
				std::string client_server;
				if (ss >> host && ss >> tcp_port && ss >> client_server)
				{
					TCPbufs[sinkname].Init(pIOS, client_server == "CLIENT" ? false : true, host, tcp_port);
					pTCPostreams[sinkname] = std::make_unique<std::ostream>(&TCPbufs[sinkname]);

					if(pTCPostreams[sinkname])
					{
						auto tcp = std::make_shared<filter_tcp_sink>(*pTCPostreams[sinkname], true);
						tcp->set_level(spdlog::level::off);

						std::string fmt;
						if(extract_delimited_string("\"'`/",ss,fmt))
						{
							bool use_utc = extract_UTC_LOCAL(ss);
							auto [success,err_str] = ApplySinkFormat(tcp, fmt, use_utc);
							if(!success)
								return IUIResponder::GenerateResult(err_str);
						}

						LogSinks[sinkname] = tcp;
					}
				}
				else
				{
					return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> TCP <host> <port> <CLIENT|SERVER> [ <format_pattern> [ UTC|LOCAL ]]");
				}
			}
			else if(sinktype == "FILE")
			{
				std::string filename;
				if(extract_delimited_string("\"'`",ss,filename))
				{
					size_t filesize_kb, filenum = 2;
					if(ss>>filesize_kb)
					{
						if(!ss>>filenum)
							filenum = 2;
					}
					else
						filesize_kb = 5*1024;

					auto file_sink = std::make_shared<filter_file_sink>(filename,filesize_kb*1024,filenum);

					file_sink->set_level(spdlog::level::off);

					std::string fmt;
					if(extract_delimited_string("\"'`/",ss,fmt))
					{
						bool use_utc = extract_UTC_LOCAL(ss);
						auto [success,err_str] = ApplySinkFormat(file_sink, fmt, use_utc);
						if(!success)
							return IUIResponder::GenerateResult(err_str);
					}

					LogSinks[sinkname] = file_sink;
				}
				else
				{
					return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> FILE <base_filename> [ <filesize_kb:default=5*1024> [ <num_files_to_rotate:default=2> [ <format_pattern> [ UTC|LOCAL ]]]]");
				}
			}
			else if(sinktype == "LUA")
			{
				std::string filename;
				if(extract_delimited_string("\"'`",ss,filename))
				{
					try
					{
						auto lualog_sink = MakeLuaLogSink(sinkname, filename, Json::Value(Json::objectValue));
						lualog_sink->set_level(spdlog::level::off);
						LogSinks[sinkname] = lualog_sink;
					}
					catch(const std::exception& e)
					{
						return IUIResponder::GenerateResult("Failed to create Lua log sink: "+std::string(e.what()));
					}
				}
				else
				{
					return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> LUA <script_filename>");
				}
			}
			else
			{
				return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> <TCP|FILE|SYSLOG|LUA> ...");
			}
			SetLogLevel(level_params);
		}
		else
		{
			auto res = IUIResponder::GenerateResult("Error: ["+sinkname+"] Log sink name already taken.");
			ListLogSinks(res);
			return res;
		}
	}
	else
	{
		return IUIResponder::GenerateResult("Usage: add_logsink <sinkname> <level> <TCP|FILE|SYSLOG|LUA> ...");
	}

	if(doReload)
		ReloadLogSinks(LogSinks,log_flush_period);

	return IUIResponder::GenerateResult("Success");
}

Json::Value DataConcentrator::DeleteLogSink(std::stringstream& ss)
{
	std::string sinkname;
	if(ss>>sinkname)
	{
		if(LogSinks.find(sinkname) != LogSinks.end())
		{
			LogSinks.erase(sinkname);
		}
		else
		{
			auto res = IUIResponder::GenerateResult("Log sink name doesn't exist.");
			ListLogSinks(res);
			return res;
		}
	}
	else
	{
		return IUIResponder::GenerateResult("Usage: del_logsink <sinkname>");
	}

	ReloadLogSinks(LogSinks,log_flush_period);
	return IUIResponder::GenerateResult("Success");
}

std::pair<spdlog::level::level_enum,spdlog::level::level_enum> DataConcentrator::ConfigureLogSinks(const Json::Value& JSONRoot)
{
	//delete old ones in case this is a re-load
	for(const auto& sinkname : ConfigLogSinkNames)
		LogSinks.erase(sinkname);

	//reload now to release holds on underlying objects for TCP sinks
	ReloadLogSinks(LogSinks);
	//now remove underlying TCP objects
	for(const auto& sinkname : ConfigLogSinkNames)
	{
		auto tcp_buf_it = TCPbufs.find(sinkname);
		if(tcp_buf_it != TCPbufs.end())
			tcp_buf_it->second.DeInit();
		pTCPostreams.erase(sinkname);
		TCPbufs.erase(sinkname);
	}
	ConfigLogSinkNames.clear();

	//setup log sinks
	auto log_size_kb = JSONRoot.isMember("LogFileSizekB") ? JSONRoot["LogFileSizekB"].asUInt() : 5*1024;
	auto log_num = JSONRoot.isMember("NumLogFiles") ? JSONRoot["NumLogFiles"].asUInt() : 5;
	auto log_name = JSONRoot.isMember("LogName") ? JSONRoot["LogName"].asString() : "opendatacon_log";

	//TODO: document these config options
	auto log_level_name = JSONRoot.isMember("LogLevel") ? JSONRoot["LogLevel"].asString() : "info";
	auto console_level_name = JSONRoot.isMember("ConsoleLevel") ? JSONRoot["ConsoleLevel"].asString() : "err";
	auto log_format = JSONRoot.isMember("LogFormat") ? JSONRoot["LogFormat"].asString() : "";
	auto console_format = JSONRoot.isMember("ConsoleFormat") ? JSONRoot["ConsoleFormat"].asString() : "";
	auto log_utc = JSONRoot.isMember("LogUTC") ? JSONRoot["LogUTC"].asBool() : false;
	auto console_utc = JSONRoot.isMember("ConsoleUTC") ? JSONRoot["ConsoleUTC"].asBool() : false;

	//these return level::off if no match
	auto log_level = spdlog::level::from_str(log_level_name);
	auto console_level = spdlog::level::from_str(console_level_name);

	//save any error messages in a vector and log them after some sinks are set up
	std::vector<std::string> saved_errors;

	//check for no match and set defaults
	if(log_level == spdlog::level::off && log_level_name != "off")
	{
		saved_errors.push_back("Invalid LogLevel in config: "+log_level_name+". Defaulting to 'info'");
		log_level = spdlog::level::info;
	}
	if(console_level == spdlog::level::off && console_level_name != "off")
	{
		saved_errors.push_back("Invalid ConsoleLevel in config: "+console_level_name+". Defaulting to 'err'");
		console_level = spdlog::level::err;
	}

	auto file = std::make_shared<filter_file_sink>(log_name, log_size_kb*1024, log_num);
	auto console = std::make_shared<filter_console_sink>();

	file->set_level(log_level);
	console->set_level(console_level);

	auto [success,err_str] = ApplySinkFormat(file, log_format, log_utc);
	if(!success)
		saved_errors.push_back("LogFormat: "+err_str);
	auto [s,e] = ApplySinkFormat(console, console_format, console_utc);
	if(!s)
		saved_errors.push_back("ConsoleFormat: "+e);

	LogSinks["file"] = file;
	LogSinks["console"] = console;
	ConfigLogSinkNames.push_back("file");
	ConfigLogSinkNames.push_back("console");

	if(!saved_errors.empty())
	{
		const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
		auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));
		for(const auto& err : saved_errors)
			temp_logger->error(err);
	}

	//TODO: document these config options
	if(JSONRoot.isMember("SyslogLog"))
	{
		const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
		auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));

		auto SyslogJSON = JSONRoot["SyslogLog"];
		if(!SyslogJSON.isMember("Host"))
		{
			temp_logger->error("Invalid SyslogLog config: need at least 'Host': \n'{}\n' : ignoring", SyslogJSON.toStyledString());
		}
		else
		{
			auto host = SyslogJSON["Host"].asString();
			auto port = SyslogJSON.isMember("Port") ? SyslogJSON["Port"].asString() : "514";
			auto local_host = SyslogJSON.isMember("LocalHost") ? SyslogJSON["LocalHost"].asString() : "-";
			auto app = SyslogJSON.isMember("AppName") ? SyslogJSON["AppName"].asString() : "opendatacon";
			auto category = SyslogJSON.isMember("MsgCategory") ? SyslogJSON["MsgCategory"].asString() : "-";
			auto syslog_level_name = SyslogJSON.isMember("LogLevel") ? SyslogJSON["LogLevel"].asString() : "";
			auto syslog_format = SyslogJSON.isMember("Format") ? SyslogJSON["Format"].asString() : "";
			auto syslog_utc = SyslogJSON.isMember("UTC") ? SyslogJSON["UTC"].asBool() : false;

			auto syslog_level = spdlog::level::from_str(syslog_level_name);
			//check for no match and set defaults
			if(syslog_level == spdlog::level::off && syslog_level_name != "off")
				syslog_level = log_level;

			auto syslog_sink = std::make_shared<filter_syslog_sink>(
				*pIOS,host,port,1,local_host,app,category);
			syslog_sink->set_level(syslog_level);
			auto [success,err_str] = ApplySinkFormat(syslog_sink, syslog_format, syslog_utc);
			if(!success)
				temp_logger->error("SyslogLog Format: {}",err_str);
			LogSinks["syslog"] = syslog_sink;
			ConfigLogSinkNames.push_back("syslog");
		}
	}

	//TODO: document these config options
	if(JSONRoot.isMember("LuaLog"))
	{
		const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
		auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));

		if(!JSONRoot["LuaLog"].isMember("LuaFile"))
		{
			temp_logger->error("LuaLog needs a 'LuaFile' field. Ignoring: ", JSONRoot["LuaLog"].toStyledString());
		}
		else
		{
			auto lualog_level_name = JSONRoot["LuaLog"].isMember("LogLevel") ? JSONRoot["LuaLog"]["LogLevel"].asString() : "";

			auto lualog_level = spdlog::level::from_str(lualog_level_name);
			//check for no match and set defaults
			if(lualog_level == spdlog::level::off && lualog_level_name != "off")
				lualog_level = log_level;

			try
			{
				auto lualog_sink = MakeLuaLogSink("lualog", JSONRoot["LuaLog"]["LuaFile"].asString(), JSONRoot["LuaLog"]);
				lualog_sink->set_level(lualog_level);
				LogSinks["lualog"] = lualog_sink;
				ConfigLogSinkNames.push_back("lualog");
			}
			catch(const std::exception& e)
			{
				temp_logger->error("{}",e.what());
			}
		}
	}

	//TODO: document these config options
	std::string tcp_level_name = "";
	std::string tcp_format = "";
	bool tcp_utc = false;
	if(JSONRoot.isMember("TCPLog"))
	{
		const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
		auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));

		auto TCPLogJSON = JSONRoot["TCPLog"];
		if(!TCPLogJSON.isMember("IP") || !TCPLogJSON.isMember("Port") || !TCPLogJSON.isMember("TCPClientServer"))
		{
			temp_logger->error("Invalid TCPLog config: need at least IP, Port, TCPClientServer: \n'{}\n' : ignoring", TCPLogJSON.toStyledString());
		}
		else
		{
			bool isServer = true;

			if(TCPLogJSON["TCPClientServer"].asString() == "CLIENT")
				isServer = false;
			else if(TCPLogJSON["TCPClientServer"].asString() != "SERVER")
				temp_logger->error("Invalid TCPLog TCPClientServer setting '{}'. Choose CLIENT or SERVER. Defaulting to SERVER.", TCPLogJSON["TCPClientServer"].asString());

			TCPbufs["tcp"].Init(pIOS, isServer, TCPLogJSON["IP"].asString(), TCPLogJSON["Port"].asString());
			pTCPostreams["tcp"] = std::make_unique<std::ostream>(&TCPbufs["tcp"]);
			tcp_level_name = TCPLogJSON.isMember("LogLevel") ? TCPLogJSON["LogLevel"].asString() : "";
			tcp_format = TCPLogJSON.isMember("Format") ? TCPLogJSON["Format"].asString() : "";
			tcp_utc = TCPLogJSON.isMember("UTC") ? TCPLogJSON["UTC"].asBool() : false;
		}
	}

	if(pTCPostreams.find("tcp") != pTCPostreams.end())
	{
		auto tcp_level = spdlog::level::from_str(tcp_level_name);
		//check for no match and set defaults
		if(tcp_level == spdlog::level::off && tcp_level_name != "off")
			tcp_level = log_level;

		auto tcp = std::make_shared<filter_tcp_sink>(*pTCPostreams["tcp"], true);
		tcp->set_level(tcp_level);
		auto [success,err_str] = ApplySinkFormat(tcp, tcp_format, tcp_utc);
		if(!success)
		{
			const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
			auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));
			temp_logger->error("TCPLog Format: {}",err_str);
		}
		LogSinks["tcp"] = tcp;
		ConfigLogSinkNames.push_back("tcp");
	}

	if(JSONRoot.isMember("LogSinkAdditions"))
	{
		const std::vector<spdlog::sink_ptr> sink_vec = GetAllSinks(LogSinks);
		auto temp_logger = std::make_shared<spdlog::logger>("init", begin(sink_vec), end(sink_vec));

		if(JSONRoot["LogSinkAdditions"].isArray())
		{
			for(const auto& sink_json : JSONRoot["LogSinkAdditions"])
			{
				if(!sink_json.isString())
				{
					temp_logger->error("LogSinkAdditions member not string: ", sink_json.toStyledString());
					continue;
				}
				std::stringstream ss(sink_json.asString());
				std::string cmd = ""; ss>>cmd;
				auto pos = ss.tellg();
				Json::Value result = Json::Value::nullSingleton();
				if(cmd == "add_logsink")
					result = AddLogSink(ss,false);
				else if(cmd == "blacklist_logfilter")
					result = SetLogFilter(ss,false);
				else if(cmd == "whitelist_logfilter")
					result = SetLogFilter(ss,true);
				else
					temp_logger->error("LogSinkAdditions member must begin with 'add_logsink', 'blacklist_logfilter', or 'whitelist_logfilter': ", result.toStyledString());
				if(result == IUIResponder::GenerateResult("Success"))
				{
					std::string sinkname;
					ss.seekg(pos);
					ss>>sinkname;
					ConfigLogSinkNames.push_back(sinkname);
				}
				else
					temp_logger->error("LogSinkAdditions error adding sink: ", result.toStyledString());
			}
		}
		else
		{
			temp_logger->error("LogSinkAdditions should be an array.", JSONRoot["LogSinkAdditions"].toStyledString());
		}
	}

	if(JSONRoot.isMember("PeriodicLogFlushSecs"))
	{
		log_flush_period = JSONRoot["PeriodicLogFlushSecs"].asUInt();
	}

	ReloadLogSinks(LogSinks,log_flush_period);
	return {log_level,console_level};
}

void DataConcentrator::ProcessElements(const Json::Value& JSONRoot)
{
	if(!JSONRoot.isObject())
		throw std::runtime_error("No valid JSON config object");

	odc::SetConfigVersion(JSONRoot.isMember("Version") ? JSONRoot["Version"].asString() : "No Version Available");
	if(JSONRoot.isMember("ReloadDelaySecs"))
		reload_disable_delay_s = JSONRoot["ReloadDelaySecs"].asUInt();

	std::pair<spdlog::level::level_enum,spdlog::level::level_enum> levels;
	try
	{
		odc::spdlog_init_thread_pool(4096,3);
		levels = ConfigureLogSinks(JSONRoot);
		AddLogger("opendatacon", LogSinks);
	}
	catch (const spdlog::spdlog_ex& ex)
	{
		throw std::runtime_error("Main logger initialization failed: " + std::string(ex.what()));
	}

	auto log = Log.GetLog();
	if(!log)
		throw std::runtime_error("Failed to fetch main logger registration");

	log->critical("This is opendatacon version '{}'", odc::version_string());
	log->critical("Log level set to {}", spdlog::level::level_string_views[levels.first]);
	log->critical("Console level set to {}", spdlog::level::level_string_views[levels.second]);
	log->info("Loading configuration... ");

	//conversions are global, so they're registered before any port is built
	if(JSONRoot.isMember("TranslationLibraries"))
		odc::LoadTranslationLibraries(JSONRoot["TranslationLibraries"]);

	//Configure the user interface
	if(JSONRoot.isMember("Plugins"))
		ProcessPlugins(JSONRoot["Plugins"]);

	if(JSONRoot.isMember("Ports"))
		ProcessPorts(JSONRoot["Ports"]);

	if(JSONRoot.isMember("Connectors"))
	{
		//make a logger for use by Connectors
		AddLogger("Connectors", LogSinks);
		ProcessConnectors(JSONRoot["Connectors"]);
	}

	if(log_flush_period > 0)
		odc::spdlog_flush_every(std::chrono::seconds(log_flush_period));
}

void DataConcentrator::ProcessPorts(const Json::Value& Ports)
{
	auto log = Log.GetLog();
	if(!log)
		throw std::runtime_error("Failed to fetch main logger registration");

	for(Json::Value::ArrayIndex n = 0; n < Ports.size(); ++n)
	{
		if(!Ports[n].isMember("Type") || !Ports[n].isMember("Name") || !Ports[n].isMember("ConfFilename"))
		{
			log->error("Invalid port config: need at least Type, Name, ConfFilename: \n'{}\n' : ignoring", Ports[n].toStyledString());
			continue;
		}
		if(DataPorts.count(Ports[n]["Name"].asString()))
		{
			log->error("Duplicate Port Name; ignoring:\n'{}\n'", Ports[n].toStyledString());
			continue;
		}

		std::function<void (IOHandler*)> set_init_mode;
		if(Ports[n].isMember("InitState"))
		{
			if(Ports[n]["InitState"].asString() == "ENABLED")
			{
				set_init_mode = [](IOHandler* aIOH)
						    {
							    aIOH->InitState = InitState_t::ENABLED;
						    };
			}
			else if(Ports[n]["InitState"].asString() == "DISABLED")
			{
				set_init_mode = [](IOHandler* aIOH)
						    {
							    aIOH->InitState = InitState_t::DISABLED;
						    };
			}
			else if(Ports[n]["InitState"].asString() == "DELAYED")
			{
				uint16_t delay = 0;
				if(Ports[n].isMember("EnableDelayms"))
				{
					delay = Ports[n]["EnableDelayms"].asUInt();
				}
				else
				{
					log->error("Invalid Port config: Missing 'EnableDelayms':'\n{}\n' : defaulting to 0", Ports[n].toStyledString());
				}
				set_init_mode = [=](IOHandler* aIOH)
						    {
							    aIOH->InitState = InitState_t::DELAYED;
							    aIOH->EnableDelayms = delay;
						    };
			}
		}
		else
		{
			set_init_mode = [](IOHandler* aIOH){};
		}

		if(Ports[n]["Type"].asString() == "Null")
		{
			DataPorts.emplace(Ports[n]["Name"].asString(), std::shared_ptr<DataPort>(new NullPort(Ports[n]["Name"].asString(), Ports[n]["ConfFilename"].asString(), Ports[n]["ConfOverrides"]),[](DataPort* pDP){delete pDP;}));
			set_init_mode(DataPorts.at(Ports[n]["Name"].asString()).get());
			continue;
		}

		//Looks for a specific library (for libs that implement more than one class)
		std::string libname;
		if(Ports[n].isMember("Library"))
		{
			libname = Ports[n]["Library"].asString();
		}
		//Otherwise use the naming convention lib<Type>Port.so to find the default lib that implements a type of port
		else
		{
			libname = Ports[n]["Type"].asString()+"Port";
		}
		std::string libfilename(GetLibFileName(libname));

		//try to load the lib
		auto portlib = LoadModule(libfilename);

		if(portlib == nullptr)
		{
			log->error("{}",LastSystemError());
			log->error("Failed to load library '{}' mapping {} to NullPort...", libfilename, Ports[n]["Name"].asString());
			DataPorts.emplace(Ports[n]["Name"].asString(), std::shared_ptr<DataPort>(new NullPort(Ports[n]["Name"].asString(), Ports[n]["ConfFilename"].asString(), Ports[n]["ConfOverrides"]),[](DataPort* pDP){delete pDP;}));
			set_init_mode(DataPorts.at(Ports[n]["Name"].asString()).get());
			continue;
		}

		//Create a logger if we haven't already
		if(!odc::spdlog_get(libname))
			AddLogger(libname, LogSinks);

		//Check for C API library
		auto c_api_version = reinterpret_cast<const char*(*)()>(LoadSymbol(portlib, "odc_c_api_version"));
		if(c_api_version != nullptr)
		{
			log->info("{} : Detected C API (v{}) port library — creating C_Port wrapper", Ports[n]["Name"].asString(), c_api_version());
			auto port_cleanup = [portlib](DataPort* port) { delete port; UnLoadModule(portlib); };
			DataPorts.emplace(Ports[n]["Name"].asString(),
				std::shared_ptr<DataPort>(
					new odc::C_Port(Ports[n]["Type"].asString(),
						Ports[n]["Name"].asString(),
						Ports[n]["ConfFilename"].asString(),
						Ports[n]["ConfOverrides"],
						portlib,
						libname),
					port_cleanup));
			set_init_mode(DataPorts.at(Ports[n]["Name"].asString()).get());
			continue;
		}

		//Our API says the library should export a creation function: DataPort* new_<Type>Port(Name, Filename, Overrides)
		//it should return a pointer to a heap allocated instance of a descendant of DataPort
		std::string new_funcname = "new_"+Ports[n]["Type"].asString()+"Port";
		auto new_port_func = reinterpret_cast<DataPort*(*)(const std::string&, const std::string&, const Json::Value&)>(LoadSymbol(portlib, new_funcname));

		std::string delete_funcname = "delete_"+Ports[n]["Type"].asString()+"Port";
		auto delete_port_func = reinterpret_cast<void (*)(DataPort*)>(LoadSymbol(portlib, delete_funcname));

		if(new_port_func == nullptr)
			log->info("{} : Failed to load symbol '{}' from library '{}' - {}", Ports[n]["Name"].asString(), new_funcname, libfilename, LastSystemError());
		if(delete_port_func == nullptr)
			log->info("{} : Failed to load symbol '{}' from library '{}' - {}", Ports[n]["Name"].asString(), delete_funcname, libfilename, LastSystemError());

		try
		{
			if(new_port_func == nullptr || delete_port_func == nullptr)
				throw std::runtime_error("Symbol lookup failed");

			auto port_cleanup = [=](DataPort* port)
						  {
							  delete_port_func(port);
							  UnLoadModule(portlib);
						  };

			//call the creation function and wrap the returned pointer to a new port
			DataPorts.emplace(Ports[n]["Name"].asString(), std::shared_ptr<DataPort>(new_port_func(Ports[n]["Name"].asString(), Ports[n]["ConfFilename"].asString(), Ports[n]["ConfOverrides"]), port_cleanup));
			set_init_mode(DataPorts.at(Ports[n]["Name"].asString()).get());
		}
		catch(std::exception& e)
		{
			log->error("{} : Failed to load port ({}), mapping to NullPort...", Ports[n]["Name"].asString(), e.what());
			DataPorts.emplace(Ports[n]["Name"].asString(), std::shared_ptr<DataPort>(new NullPort(Ports[n]["Name"].asString(), Ports[n]["ConfFilename"].asString(), Ports[n]["ConfOverrides"]),[](DataPort* pDP){delete pDP;}));
			set_init_mode(DataPorts.at(Ports[n]["Name"].asString()).get());
		}
	}
}

void DataConcentrator::ProcessConnectors(const Json::Value& Connectors)
{
	auto log = Log.GetLog();
	if(!log)
		throw std::runtime_error("Failed to fetch main logger registration");

	for(Json::Value::ArrayIndex n = 0; n < Connectors.size(); ++n)
	{
		if(!Connectors[n].isMember("Name") || !Connectors[n].isMember("ConfFilename"))
		{
			log->error("Invalid Connector config: need at least Name, ConfFilename: \n'{}\n' : ignoring", Connectors[n].toStyledString());
			continue;
		}
		if(DataConnectors.count(Connectors[n]["Name"].asString()))
		{
			log->error("Duplicate Connector Name; ignoring:\n'{}\n'", Connectors[n].toStyledString());
			continue;
		}
		DataConnectors.emplace(Connectors[n]["Name"].asString(), std::shared_ptr<DataConnector>(new DataConnector(Connectors[n]["Name"].asString(), Connectors[n]["ConfFilename"].asString(), Connectors[n]["ConfOverrides"]),[](DataConnector* pDC){delete pDC;}));
		if(Connectors[n].isMember("InitState"))
		{
			if(Connectors[n]["InitState"].asString() == "ENABLED")
			{
				DataConnectors.at(Connectors[n]["Name"].asString())->InitState = InitState_t::ENABLED;
			}
			else if(Connectors[n]["InitState"].asString() == "DISABLED")
			{
				DataConnectors.at(Connectors[n]["Name"].asString())->InitState = InitState_t::DISABLED;
			}
			else if(Connectors[n]["InitState"].asString() == "DELAYED")
			{
				uint16_t delay = 0;
				if(Connectors[n].isMember("EnableDelayms"))
				{
					delay = Connectors[n]["EnableDelayms"].asUInt();
				}
				else
				{
					log->error("Invalid Connector config: Missing 'EnableDelayms':'\n{}\n' : defaulting to 0", Connectors[n].toStyledString());
				}
				DataConnectors.at(Connectors[n]["Name"].asString())->InitState = InitState_t::DELAYED;
				DataConnectors.at(Connectors[n]["Name"].asString())->EnableDelayms = delay;
			}
		}
	}
}

void DataConcentrator::ProcessPlugins(const Json::Value& Plugins)
{
	auto log = Log.GetLog();
	if(!log)
		throw std::runtime_error("Failed to fetch main logger registration");

	log->info("Loading Plugins... ");

	for(Json::Value::ArrayIndex n = 0; n < Plugins.size(); ++n)
	{
		if(!Plugins[n].isMember("Type") || !Plugins[n].isMember("Name") || !Plugins[n].isMember("ConfFilename"))
		{
			log->error("Invalid plugin config: need at least Type, Name, ConfFilename: \n'{}\n' : ignoring", Plugins[n].toStyledString());
			continue;
		}

		auto PluginName = Plugins[n]["Name"].asString();
		if(Interfaces.count(PluginName) > 0)
		{
			log->error("Ignoring duplicate plugin name '{}'.", PluginName);
			continue;
		}

		//Looks for a specific library (for libs that implement more than one class)
		std::string libname;
		if(Plugins[n].isMember("Library"))
		{
			libname = Plugins[n]["Library"].asString();
		}
		//Otherwise use the naming convention lib<Type>Plugin.so to find the default lib that implements a type of plugin
		else
		{
			libname = Plugins[n]["Type"].asString();
		}
		std::string libfilename = GetLibFileName(libname);

		//try to load the lib
		auto pluginlib = LoadModule(libfilename);

		if(pluginlib == nullptr)
		{
			log->error("{}",LastSystemError());
			log->error("{} : Dynamic library '{}' load failed skipping plugin...", PluginName, libfilename);
			continue;
		}

		//Check for C API library
		auto c_api_version = reinterpret_cast<const char*(*)()>(LoadSymbol(pluginlib, "odc_c_api_version"));
		if(c_api_version != nullptr)
		{
			log->info("{} : Detected C API (v{}) plugin library — creating C_UI wrapper", PluginName, c_api_version());
			//Create a logger if we haven't already
			if(!odc::spdlog_get(libname))
				AddLogger(libname, LogSinks);
			auto plugin_cleanup = [pluginlib](IUI* plugin) { delete plugin; UnLoadModule(pluginlib);};
			Interfaces.emplace(PluginName, std::shared_ptr<IUI>(
				new odc::C_UI(Plugins[n]["Type"].asString(), PluginName, Plugins[n]["ConfFilename"].asString(),
					Plugins[n]["ConfOverrides"], pluginlib, libname),
				plugin_cleanup));
			continue;
		}

		//Our API says the library should export a creation function: IUI* new_<Type>Plugin(Name, Filename, Overrides)
		//it should return a pointer to a heap allocated instance of a descendant of IUI
		std::string new_funcname = "new_"+Plugins[n]["Type"].asString()+"Plugin";
		auto new_plugin_func = reinterpret_cast<IUI*(*)(const std::string&, const std::string&, const Json::Value&)>(LoadSymbol(pluginlib, new_funcname));

		std::string delete_funcname = "delete_"+Plugins[n]["Type"].asString()+"Plugin";
		auto delete_plugin_func = reinterpret_cast<void (*)(IUI*)>(LoadSymbol(pluginlib, delete_funcname));

		if(new_plugin_func == nullptr)
			log->info("{} : Failed to load symbol '{}' from library '{}' - {}", PluginName, new_funcname, libfilename, LastSystemError());
		if(delete_plugin_func == nullptr)
			log->info("{} : Failed to load symbol '{}' from library '{}' - {}", PluginName, delete_funcname, libfilename, LastSystemError());
		if(new_plugin_func == nullptr || delete_plugin_func == nullptr)
		{
			log->error("{} : Failed to load plugin, skipping...", PluginName);
			continue;
		}
		//Create a logger if we haven't already
		if(!odc::spdlog_get(libname))
			AddLogger(libname, LogSinks);

		auto plugin_cleanup = [=](IUI* plugin)
					    {
						    delete_plugin_func(plugin);
						    UnLoadModule(pluginlib);
					    };

		//call the creation function and wrap the returned pointer to a new plugin
		Interfaces.emplace(PluginName, std::shared_ptr<IUI>(new_plugin_func(PluginName, Plugins[n]["ConfFilename"].asString(), Plugins[n]["ConfOverrides"]), plugin_cleanup));
	}
}

void DataConcentrator::Build()
{
	Log.Info("Initialising Interfaces...");
	for(auto& Name_n_UI : Interfaces)
	{
		Name_n_UI.second->Build();
	}
	//Connectors subscribe to their ports when built, so build them first - in case a port publishes from its Build()
	Log.Info("Initialising DataConnectors...");
	for(auto& Name_n_Conn : DataConnectors)
	{
		Name_n_Conn.second->Build();
	}
	Log.Info("Initialising DataPorts...");
	for(auto& Name_n_Port : DataPorts)
	{
		try
		{
			Name_n_Port.second->Build();
		}
		catch(std::exception& e)
		{
			throw std::runtime_error("Port '"+Name_n_Port.first+"' Build() threw exception: " + e.what());
		}
	}
}

void DataConcentrator::EnableIOHandler(std::shared_ptr<IOHandler> ioh)
{
	starting_element_count++;
	if(ioh->InitState == InitState_t::ENABLED)
	{
		pIOS->post([this,ioh]()
			{
				ioh->Enable();
				starting_element_count--;
			});
	}
	else if(ioh->InitState == InitState_t::DELAYED)
	{
		std::shared_ptr<asio::steady_timer> pTimer = pIOS->make_steady_timer();
		pTimer->expires_from_now(std::chrono::milliseconds(ioh->EnableDelayms));
		pTimer->async_wait([this,pTimer,ioh](asio::error_code err_code)
			{
				//FIXME: check err_code?
				ioh->Enable();
				starting_element_count--;
			});
	}
	else
		starting_element_count--;
}

void DataConcentrator::EnableIUI(std::shared_ptr<IUI> iui)
{
	starting_element_count++;
	pIOS->post([this,iui]()
		{
			iui->Enable();
			starting_element_count--;
		});
}

void DataConcentrator::Run()
{
	Log.Info("Starting worker threads...");

	for (int i = 0; i < pIOS->GetConcurrency(); ++i)
		threads.emplace_back([this]()
			{
				try
				{
					pIOS->run();
				}
				catch (std::exception& e)
				{
					Log.Critical("Shutting down due to exception from thread pool: {}", e.what());
					Shutdown();
				}
			});
	try
	{
		Log.Info("Enabling DataConnectors...");
		size_t delayed_count = 0;
		for(auto& Name_n_Conn : DataConnectors)
		{
			EnableIOHandler(Name_n_Conn.second);
			delayed_count += Name_n_Conn.second->InitState == InitState_t::DELAYED ? 1 : 0;
		}

		while(starting_element_count > delayed_count)
			pIOS->run_one_for(std::chrono::milliseconds(10));

		Log.Info("Enabling DataPorts...");
		for(auto& Name_n_Port : DataPorts)
			EnableIOHandler(Name_n_Port.second);

		Log.Info("Enabling Interfaces...");
		for(auto& Name_n_UI : Interfaces)
			EnableIUI(Name_n_UI.second);

		while(starting_element_count > 0)
			pIOS->run_one_for(std::chrono::milliseconds(10));

		Log.Info("Up and running.");

		pIOS->run();
	}
	catch (std::exception& e)
	{
		Log.Critical("Shutting down due to exception from thread pool: {}", e.what());
		Shutdown();
		pIOS->run();
	}

	for(auto& thread : threads)
		thread.join();
	threads.clear();

	Log.Info("Destoying Interfaces...");
	Interfaces.clear();

	Log.Info("Destoying DataConnectors...");
	DataConnectors.clear();

	Log.Info("Destoying DataPorts...");
	DataPorts.clear();
	shut_down = true;
}

void DataConcentrator::ParkThread()
{
	if(shutting_down || !parking)
		return;

	//wait for startup to finish
	while(starting_element_count > 0)
		pIOS->run_one_for(std::chrono::milliseconds(10));

	//park another threads if there's any left
	pIOS->post([this](){ParkThread();});

	Log.Debug("ParkThread() parking thread {}",std::this_thread::get_id());

	num_parked_threads++;
	while(!shutting_down && parking)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	num_parked_threads--;

	Log.Debug("ParkThread() releasing thread {}",std::this_thread::get_id());
}

bool DataConcentrator::ParkThreads()
{
	parking = true;
	//post a paking task.
	//As each thread is parked, it posts another paking task
	pIOS->post([this](){ParkThread();});

	//we have to park the pool threads plus the main run thread
	auto threads_to_park = threads.size()+1;
	while(num_parked_threads < threads_to_park && !shutting_down)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));

	if(shutting_down)
		parking = false;

	Log.Debug("ParkThreads() returning {}",parking);

	return parking;
}

Json::Value DataConcentrator::FindChangedConfs(const std::string& collection_name,
	std::unordered_map<std::string,std::shared_ptr<Json::Value>>& old_file_confs,
	const Json::Value& old_main_conf, const Json::Value& new_main_conf,
	std::set<std::string>& created, std::set<std::string>& changed, std::set<std::string>& deleted)
{
	//Results of comparing config files cached in this hash map
	std::unordered_map<std::string,bool> file_cmp_cache;

	//Create a hash map of the old config objects indexed against "Name", for fast lookup
	//iterate in reverse order in case the original config had ignored duplicates
	std::unordered_map<std::string, const Json::Value&> OldObjects;
	for(auto const& old_obj : old_main_conf[collection_name])
	{
		if(old_obj.isMember("Name"))
		{
			auto [_,success] = OldObjects.try_emplace(old_obj["Name"].asString(), old_obj);
			if(!success)
				Log.Warn("Ignoring old config {} object with duplicate 'Name' : '{}'",collection_name,old_obj.toStyledString());
		}
		else Log.Error("Old config {} object without 'Name' : '{}'",collection_name,old_obj.toStyledString());
	}

	Json::Value changed_confs;
	std::unordered_set<std::string> new_object_names;
	//check for new or changed objects in the new config
	for(const auto& new_object : new_main_conf[collection_name])
	{
		if(!new_object.isMember("Name"))
		{
			Log.Error("New config {} object without 'Name' : '{}'",collection_name,new_object.toStyledString());
			continue;
		}
		const auto& name = new_object["Name"].asString();
		if(!new_object_names.insert(name).second)
		{
			Log.Warn("Ignoring new config {} object with duplicate 'Name' : '{}'",collection_name,new_object.toStyledString());
			continue;
		}

		//check if it existed in the old config
		const auto old_object_it = OldObjects.find(name);
		if(old_object_it != OldObjects.end())
		{
			auto withoutInherits = [](Json::Value conf)
						     {
							     if(conf.isObject())
								     conf.removeMember("Inherits");
							     return conf;
						     };
			auto inheritsOf = [](const Json::Value& conf) -> Json::Value
						{
							if(conf.isObject() && conf.isMember("Inherits") && conf["Inherits"].isArray())
								return conf["Inherits"];
							return Json::Value(Json::arrayValue);
						};
			std::function<bool(const std::string&, const std::string&)> fileIsDifferent;
			//compare the Inherits by position - the number of them, and then the contents of each pair of files
			auto inheritsAreDifferent = [&](const Json::Value& old_conf, const Json::Value& new_conf)->bool
							    {
								    const auto old_inherits = inheritsOf(old_conf);
								    const auto new_inherits = inheritsOf(new_conf);
								    if(old_inherits.size() != new_inherits.size())
									    return true;
								    for(Json::ArrayIndex n = 0; n < new_inherits.size(); ++n)
									    if(fileIsDifferent(old_inherits[n].asString(),new_inherits[n].asString()))
										    return true;
								    return false;
							    };
			fileIsDifferent = [&](const std::string& old_filename, const std::string& new_filename)->bool
						{
							auto file_cmp_result_it = file_cmp_cache.find(old_filename+"<=>"+new_filename);
							if(file_cmp_result_it != file_cmp_cache.end())
								return !file_cmp_result_it->second;

							auto pOld = old_file_confs[old_filename];
							if(!pOld)
								pOld = std::make_shared<Json::Value>();
							auto pNew = RecallOrCreate(new_filename);

							//provisionally the same, so a loop that's in both configs ends the recursion
							file_cmp_cache[old_filename+"<=>"+new_filename] = true;
							const auto different = withoutInherits(*pOld) != withoutInherits(*pNew) || inheritsAreDifferent(*pOld,*pNew);
							file_cmp_cache[old_filename+"<=>"+new_filename] = !different;
							return different;
						};
			auto isDifferent = [&]() -> bool
						 {
							 if(old_object_it->second["Type"] != new_object["Type"])
								 return true;
							 if(old_object_it->second["Library"] != new_object["Library"])
								 return true;
							 const auto& old_overrides = old_object_it->second["ConfOverrides"];
							 const auto& new_overrides = new_object["ConfOverrides"];
							 if(withoutInherits(old_overrides) != withoutInherits(new_overrides))
								 return true;
							 if(inheritsAreDifferent(old_overrides,new_overrides))
								 return true;

							 const auto& old_filename = old_object_it->second["ConfFilename"].asString();
							 const auto& new_filename = new_object["ConfFilename"].asString();

							 return fileIsDifferent(old_filename,new_filename);
						 };

			if(isDifferent())
			{
				changed.insert(name);
				changed_confs.append(new_object);
			}
			//erase from the old object cache if it's same or changed in the new conf
			//what's left at the end are the old objects to delete (not in the new conf)
			OldObjects.erase(name);
		}
		else //totally new
		{
			created.insert(name);
			changed_confs.append(new_object);
		}
	}

	//the old object cache now only has objects that aren't in the new config
	for(const auto& [name,_] : OldObjects)
		deleted.insert(name);

	return changed_confs;
}

bool DataConcentrator::ReloadConfig(const std::string &filename, const size_t disable_delay)
{
	static std::mutex mtx;
	std::unique_lock<std::mutex> lock(mtx, std::try_to_lock);
	if(!lock.owns_lock())
	{
		Log.Error("Reload failed: Another reload already in progress.");
		return false;
	}

	Log.Debug("DataConcentrator::ReloadConfig() called with filename '{}'",filename);
	auto before = msSinceEpoch();
	auto before_everything = before;

	auto old_main_conf = RecallOrCreate(ConfFilename);

	//copy all the old config file contents
	auto old_file_confs = ConfigParser::JSONFileCache;

	//clear the config parser cache so new files are loaded when we GetConfiguration()
	ConfigParser::JSONFileCache.clear();

	auto old_ConfFilename = ConfFilename;
	if(filename != "")
		ConfFilename = filename;

	auto new_main_conf = RecallOrCreate(ConfFilename);

	Log.Debug("DataConcentrator::ReloadConfig() parsed main file in {}ms", msSinceEpoch() - before);

	Json::Value changed_confs;
	std::set<std::string> createdIOHs;
	std::set<std::string> changedIOHs;
	std::set<std::string> deletedIOHs;
	std::set<std::string> createdIUIs;
	std::set<std::string> changedIUIs;
	std::set<std::string> deletedIUIs;
	try
	{
		if(new_main_conf->isNull() ||
		   (!(*new_main_conf)["Ports"].size()
		    && !(*new_main_conf)["Connectors"].size()
		    && !(*new_main_conf)["Plugins"].size()))
			throw std::runtime_error("No objects found");

		before = msSinceEpoch();
		changed_confs["Ports"] = FindChangedConfs("Ports",old_file_confs,*old_main_conf,*new_main_conf,createdIOHs,changedIOHs,deletedIOHs);
		Log.Debug("DataConcentrator::ReloadConfig() compared for Port changes in {}ms", msSinceEpoch() - before);

		before = msSinceEpoch();
		changed_confs["Connectors"] = FindChangedConfs("Connectors",old_file_confs,*old_main_conf,*new_main_conf,createdIOHs,changedIOHs,deletedIOHs);
		Log.Debug("DataConcentrator::ReloadConfig() compared for Connector changes in {}ms", msSinceEpoch() - before);

		before = msSinceEpoch();
		changed_confs["Plugins"] = FindChangedConfs("Plugins",old_file_confs,*old_main_conf,*new_main_conf,createdIUIs,changedIUIs,deletedIUIs);
		Log.Debug("DataConcentrator::ReloadConfig() compared for Plugin changes in {}ms", msSinceEpoch() - before);

	}
	catch(std::exception& e)
	{
		Log.Error("DataConcentrator::ReloadConfig() Failed : '{}'",e.what());
		ConfigParser::JSONFileCache = old_file_confs;
		ConfFilename = old_ConfFilename;
		return false;
	}

	if(auto log = Log.GetLog())
	{
		for(auto create : createdIOHs)
			log->info("New IOHandler: '{}'",create);
		for(auto change : changedIOHs)
			log->info("Changed IOHandler: '{}'",change);
		for(auto del : deletedIOHs)
			log->info("Deleted IOHandler: '{}'",del);
		for(auto create : createdIUIs)
			log->info("New UI: '{}'",create);
		for(auto change : changedIUIs)
			log->info("Changed UI: '{}'",change);
		for(auto del : deletedIUIs)
			log->info("Deleted UI: '{}'",del);
	}

	//do log sinks first
	before = msSinceEpoch();
	std::pair<spdlog::level::level_enum,spdlog::level::level_enum> levels;
	try
	{
		Json::Value copy_old = *old_main_conf;
		Json::Value copy_new = *new_main_conf;
		for(Json::Value* conf_copy : {&copy_new,&copy_old})
		{
			(*conf_copy)["Ports"] = Json::Value::nullSingleton();
			(*conf_copy)["Connectors"] = Json::Value::nullSingleton();
			(*conf_copy)["Plugins"] = Json::Value::nullSingleton();
		}
		//all that's left in the copied confs should be logging config
		if(copy_old != copy_new)
		{
			Log.Info("Logging config changed - reloading log sinks");
			levels = ConfigureLogSinks(*new_main_conf);
			if(auto log = Log.GetLog())
			{
				log->critical("Log level set to {}", spdlog::level::level_string_views[levels.first]);
				log->critical("Console level set to {}", spdlog::level::level_string_views[levels.second]);
				log->debug("DataConcentrator::ReloadConfig() compared and configured log sinks in {}ms", msSinceEpoch() - before);
			}
		}
		else Log.Info("Logging config didn't change - not reloading log sinks (compared in {}ms)", msSinceEpoch() - before);
	}
	catch(std::exception& e)
	{
		Log.Error("DataConcentrator::ReloadConfig() Failed : '{}'",e.what());
		ConfigureLogSinks(*old_main_conf);
		ConfigParser::JSONFileCache = old_file_confs;
		ConfFilename = old_ConfFilename;
		return false;
	}

	before = msSinceEpoch();

	//if nothig else has changed, we're done
	if(createdIOHs.size()+changedIOHs.size()+deletedIOHs.size()
	   +createdIUIs.size()+changedIUIs.size()+deletedIUIs.size() == 0)
	{
		Log.Info("No changed objects - reload finished.");
		odc::SetConfigVersion(new_main_conf->isMember("Version") ? (*new_main_conf)["Version"].asString() : "No Version Available");
		if(new_main_conf->isMember("ReloadDelaySecs"))
			reload_disable_delay_s = (*new_main_conf)["ReloadDelaySecs"].asUInt();
		return true;
	}

	//superset for all IOHs that will be deleted
	std::set<std::string> delete_or_changeIOHs(deletedIOHs);
	for(auto name : changedIOHs)
		delete_or_changeIOHs.insert(name);

	//check to make sure IOHs really got constructed, not just in the config
	std::set<std::string> not_found;
	for(auto& name : delete_or_changeIOHs)
	{
		if(IOHandler::GetIOHandlers().find(name) == IOHandler::GetIOHandlers().end())
		{
			Log.Warn("IOHandler '{}' from old config not found.",name);
			not_found.insert(name);
		}
	}
	for(auto& name : not_found)
	{
		delete_or_changeIOHs.erase(name);
		deletedIOHs.erase(name);
		if(changedIOHs.erase(name))
			createdIOHs.insert(name);
	}

	//superset for all IUIs that will be deleted
	std::set<std::string> delete_or_changeIUIs(deletedIUIs);
	for(auto name : changedIUIs)
		delete_or_changeIUIs.insert(name);

	//check to make sure IUIs really got constructed, not just in the config
	not_found.clear();
	for(auto name : delete_or_changeIUIs)
		if(Interfaces.find(name) == Interfaces.end())
		{
			Log.Warn("UI '{}' from old config not found.",name);
			not_found.insert(name);
		}
	for(auto& name : not_found)
	{
		delete_or_changeIUIs.erase(name);
		deletedIUIs.erase(name);
		if(changedIUIs.erase(name))
			createdIUIs.insert(name);
	}

	//check for connections that would be left dangling by deleted ports before we do anything
	for(auto name : deletedIOHs)
		for(auto& sub_pair : IOHandler::GetIOHandlers().at(name)->GetSubscribers())
			if(dynamic_cast<DataConnector*>(sub_pair.second) && delete_or_changeIOHs.find(sub_pair.first) == delete_or_changeIOHs.end())
			{
				Log.Error("Connector '{}' would be left with dangling reference to deleted object '{}'.",sub_pair.first,name);
				ConfigParser::JSONFileCache = old_file_confs;
				ConfFilename = old_ConfFilename;
				return false;
			}

	std::set<std::string> reenable;
	for(auto name : delete_or_changeIOHs)
	{
		//disable IOHandlers marked for delete/change
		IOHandler::GetIOHandlers().at(name)->Disable();

		//if it's a connector, also disable connected ports (but not connected connectors - they just get UNDEFINED from this one)
		if(auto pConn = dynamic_cast<DataConnector*>(IOHandler::GetIOHandlers().at(name)))
			pConn->ForEachFlow([&](const auto& flow)
				{
					if(flow.second->Enabled() && !dynamic_cast<DataConnector*>(flow.second) && delete_or_changeIOHs.find(flow.second->GetName()) == delete_or_changeIOHs.end())
					{
						Log.Debug("Temporary disablement of IOHandler '{}', connected to changing connection '{}'.",flow.second->GetName(),pConn->GetName());
						flow.second->Disable();
						reenable.insert(flow.second->GetName());
					}
				});
	}

	Log.Debug("DataConcentrator::ReloadConfig() validated changes in {}ms", msSinceEpoch() - before);
	before = msSinceEpoch();

	//Disable all interfaces because deleteing ports can delete IUIResponders - refresh those below
	for(auto interface : Interfaces)
		interface.second->Disable();

	Log.Info("Disabled {} objects affected by reload.",Interfaces.size()+delete_or_changeIOHs.size()+reenable.size());

	//wait a while to make sure disable events flow through
	for(auto t = disable_delay; t>0; t--)
	{
		Log.Info("{} seconds until reload...",t);
		std::this_thread::sleep_for(std::chrono::milliseconds(1000));
	}
	//post a task and wait for it, just in case it's all backed up
	std::promise<char> result_prom;
	auto result = result_prom.get_future();
	pIOS->post([&result_prom]()
		{
			result_prom.set_value(0);
		});
	result.wait();

	Log.Debug("DataConcentrator::ReloadConfig() Disable + ReloadDelay : {}ms", msSinceEpoch() - before);
	before = msSinceEpoch();

	///////////// PARK THREADS ///////////////
	if(!ParkThreads()) //This should only return false if we're shutting down, so no cleanup required
		return false;

	Log.Debug("DataConcentrator::ReloadConfig() parked threads in {}ms", msSinceEpoch() - before);
	before = msSinceEpoch();

	//Now we can modify the unprotected collections
	//We've induced a state similar to start-up (when there are no other threads running)
	Log.Critical("Applying reloaded config.");

	////////////////// Failues beyond this point are terminal because we're about to start breaking connections and delteing stuff //////////

	Log.Debug("Clearing copy of old file cache - unneeded cache items will be deleted.");
	old_file_confs.clear();

	//Unsubscribe conns to be deleted (from thier ports)
	for(auto name : delete_or_changeIOHs)
	{
		if(auto pConn = dynamic_cast<DataConnector*>(IOHandler::GetIOHandlers().at(name)))
			pConn->ForEachFlow([&](const auto& flow) { flow.second->UnSubscribe(pConn->GetName()); });
	}

	//delete old objects
	//a bit of stuff to backup first
	Log.Debug("Preparing to delete old config objects.");
	std::vector<std::shared_ptr<void>> to_delete;
	std::map<std::string,std::unordered_map<std::string,IOHandler*>> old_subs;
	std::map<std::string,std::map<std::string,Demands_t>> old_demands;
	std::multimap<std::string,DataConnector*> needs_new_addr;
	for(auto name : delete_or_changeIOHs)
	{
		if(changedIOHs.find(name) != changedIOHs.end())
		{
			//store the old addr
			auto pIOH = IOHandler::GetIOHandlers().at(name);
			old_demands[name] = pIOH->GetDemands();
			old_subs[name] = pIOH->GetSubscribers();

			for(auto& sub_pair : old_subs[name])
				if(auto pConn = dynamic_cast<DataConnector*>(sub_pair.second))
					if(delete_or_changeIOHs.find(sub_pair.first) == delete_or_changeIOHs.end())
						needs_new_addr.insert({name,pConn});
		}

		IOHandler::GetIOHandlers().erase(name);
		if(DataPorts.find(name) != DataPorts.end())
			to_delete.push_back(DataPorts.at(name));
		if(DataConnectors.find(name) != DataConnectors.end())
			to_delete.push_back(DataConnectors.at(name));
		DataPorts.erase(name);
		DataConnectors.erase(name);
	}
	for(auto name : delete_or_changeIUIs)
	{
		if(Interfaces.find(name) != Interfaces.end())
			to_delete.push_back(Interfaces.at(name));
		Interfaces.erase(name);
	}

	Log.Debug("Deleting old config objects.");
	//make another thread run the destructors
	//just in case they block on anything posted to asio (which is paused)
	auto del_done = std::make_shared<std::atomic_bool>(false);
	std::thread delete_thread( [d{std::move(to_delete)},del_done]() mutable
		{
			d.clear();
			*del_done=true;
		});

	//give some time now for the thread to either complete or get blocked
	//we don't want to be constructing things if it's actually running
	size_t wait_count = 0;
	while(!*del_done && wait_count++ < 200)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	if(*del_done)
		Log.Info("Old config objects deleted within {}ms",wait_count*5);
	else
		Log.Warn("Old config objects not deleted after {}ms - may be blocked. Trying again after asio un-parked",wait_count*5);

	//create replacements and new
	Log.Debug("Creating new and replacement Ports.");
	ProcessPorts(changed_confs["Ports"]);
	for(auto name : changedIOHs)
	{
		//go through and replace subscriptions and inDemand states
		auto ioh_it = IOHandler::GetIOHandlers().find(name);
		if(ioh_it != IOHandler::GetIOHandlers().end())
			//Can't downcast to DataPort because RTTI info isn't exported from our dynamically loaded modules
			//This is intentional - to have a simple C API
			//Not to worry - if it's not a connector, it's a port
			if(!dynamic_cast<DataConnector*>(ioh_it->second))
			{
				for(auto sub_pair : old_subs[name])
					ioh_it->second->Subscribe(sub_pair.second,sub_pair.first);
				for(auto name_demand : old_demands[name][""])
					if(name_demand.second)
						ioh_it->second->Event(ConnectState::CONNECTED, name_demand.first);
			}
	}

	Log.Debug("Creating new and replacement Connectors.");
	ProcessConnectors(changed_confs["Connectors"]);
	for(auto name : changedIOHs)
	{
		//go through and replace addresses
		auto ioh_it = IOHandler::GetIOHandlers().find(name);
		if(ioh_it != IOHandler::GetIOHandlers().end())
		{
			//other connectors can refer to a connector, so it needs its subscriptions restored too
			if(dynamic_cast<DataConnector*>(ioh_it->second))
				for(auto sub_pair : old_subs[name])
					ioh_it->second->Subscribe(sub_pair.second,sub_pair.first);
			auto bounds = needs_new_addr.equal_range(name);
			for(auto aMatch_it = bounds.first; aMatch_it != bounds.second; aMatch_it++)
				aMatch_it->second->ReplaceAddress(name,ioh_it->second);
		}
		else if(auto count = needs_new_addr.count(name))
		{
			Log.Critical("{} connectors with dangling pointer because port '{}' construction failed.",count,name);
			throw std::runtime_error("Reload config failed terminally - connectors with dangling pointer");
		}
	}

	Log.Debug("Creating new and replacement Plugins.");
	ProcessPlugins(changed_confs["Plugins"]);

	//superset for all changed and new
	std::set<std::string> created_or_changeIOHs(createdIOHs);
	for(auto name : changedIOHs)
		created_or_changeIOHs.insert(name);
	std::set<std::string> created_or_changeIUIs(createdIUIs);
	for(auto name : changedIUIs)
		created_or_changeIUIs.insert(name);

	//Connectors subscribe to their ports when built, so build them first - in case a port publishes from its Build()
	Log.Debug("Building new and replacement Connectors.");
	for(auto& conn_pair : DataConnectors)
		if(created_or_changeIOHs.find(conn_pair.first) != created_or_changeIOHs.end())
		{
			conn_pair.second->Build();
			auto old_demand_it = old_demands.find(conn_pair.first);
			if(old_demand_it != old_demands.end())
				conn_pair.second->RestoreDemands(old_demand_it->second);
		}

	std::set<std::string> do_not_enable;
	Log.Debug("Building new and replacement Ports.");
	for(auto& port_pair : DataPorts)
	{
		try
		{
			if(created_or_changeIOHs.find(port_pair.first) != created_or_changeIOHs.end())
				port_pair.second->Build();
		}
		catch(std::exception& e)
		{
			Log.Critical("Will not enable Port '{}': Build() threw exception: '{}'",port_pair.first,e.what());
			do_not_enable.insert(port_pair.first);
		}
	}

	Log.Debug("Building new and replacement Plugins.");
	RefreshIUIResponders();
	for(auto& ui_pair : Interfaces)
	{
		if(created_or_changeIUIs.find(ui_pair.first) != created_or_changeIUIs.end())
		{
			PrepInterface(ui_pair.second);
			ui_pair.second->Build();
		}
		else
		{
			ui_pair.second->SetResponders(RespondersMasterCopy);
		}
	}

	odc::SetConfigVersion(new_main_conf->isMember("Version") ? (*new_main_conf)["Version"].asString() : "No Version Available");
	if(new_main_conf->isMember("ReloadDelaySecs"))
		reload_disable_delay_s = (*new_main_conf)["ReloadDelaySecs"].asUInt();

	Log.Critical("Reloaded config applied in {}ms", msSinceEpoch() - before);

	////////////// UNPARK THREADS ////////////
	parking = false;

	//wait for delete thread, or detach it if it takes too long
	before = msSinceEpoch();
	wait_count = 0;
	while(!*del_done && wait_count++ < 200)
		pIOS->run_one_for(std::chrono::milliseconds(5));
	if(*del_done)
		delete_thread.join();
	else
	{
		Log.Error("Reload cleanup thread taking too long - detaching");
		delete_thread.detach();
	}
	Log.Debug("DataConcentrator::ReloadConfig() waited on cleanup thread for {}ms", msSinceEpoch() - before);
	before = msSinceEpoch();

	Log.Debug("Enabling objects after reload.");

	for(auto& conn_pair : DataConnectors)
		if(created_or_changeIOHs.find(conn_pair.first) != created_or_changeIOHs.end())
			EnableIOHandler(conn_pair.second);

	for(auto& port_pair : DataPorts)
	{
		if(do_not_enable.find(port_pair.first) != do_not_enable.end())
			continue;
		if(created_or_changeIOHs.find(port_pair.first) != created_or_changeIOHs.end())
			EnableIOHandler(port_pair.second);
	}

	for(auto enable : reenable)
		IOHandler::GetIOHandlers().at(enable)->Enable();

	//enable all interfaces because we disabled them all above
	for(auto& ui_pair : Interfaces)
		EnableIUI(ui_pair.second);

	Log.Info("Enabled {} objects affected by reload in {}ms.",created_or_changeIUIs.size()+created_or_changeIOHs.size()+reenable.size()-do_not_enable.size(), msSinceEpoch() - before);

	Log.Debug("DataConcentrator::ReloadConfig() whole reload took {}ms", msSinceEpoch() - before_everything);

	return true;
}

void DataConcentrator::Shutdown()
{
	//Shutdown gets called from various places (signal handling, user interface(s))
	//ensure we only act once, and catch all exceptions
	//call_once propagates exceptions, but allows calling again in that case!
	// so we catch within handler
	std::call_once(shutdown_flag, [this]()
		{
			shutting_down = true;
			try
			{
				//wait for startup to finish before shutdown
				while(starting_element_count > 0)
					pIOS->run_one_for(std::chrono::milliseconds(10));

				if(auto log = Log.GetLog())
				{
					log->critical("Shutting Down...");
					log->info("Disabling Interfaces...");
				}
				for(auto& Name_n_UI : Interfaces)
				{
					Name_n_UI.second->Disable();
				}
				Log.Info("Disabling DataConnectors...");
				for(auto& Name_n_Conn : DataConnectors)
				{
					Name_n_Conn.second->Disable();
				}
				Log.Info("Disabling DataPorts...");
				for(auto& Name_n_Port : DataPorts)
				{
					Name_n_Port.second->Disable();
				}

				if (auto log = Log.GetLog())
				{
					log->info("Destroying user log sinks");
					//wait for async logging, so the sinks get the message before they're destroyed
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					log->flush();
				}

				auto user_sinks = LogSinks;
				user_sinks.erase("file");
				user_sinks.erase("console");
				for (const auto& [sink_name,sink_ptr] : user_sinks)
					LogSinks.erase(sink_name);
				ReloadLogSinks(LogSinks,0);

				// Wait for spdlog to finish with the user sinks
				// and make sure they're well flushed
				size_t max_refs;
				do
				{
					max_refs = 0;
					for(const auto& [sink_name,sink_ptr] : user_sinks)
					{
						size_t refs = sink_ptr.use_count();
						max_refs = refs > max_refs ? refs : max_refs;
						sink_ptr->flush();
					}
				} while(max_refs > 1);
				user_sinks.clear();

				Log.Info("Finishing asynchronous tasks...");

				//shutdown tcp stream bufs so they don't keep the io_service going
				for (auto it = TCPbufs.begin(); it != TCPbufs.end(); ++it)
					it->second.DeInit();

				ios_working.reset();
			}
			catch(const std::exception& e)
			{
				Log.Critical("Caught exception in DataConcentrator::Shutdown(): {}", e.what());
				//Fall through - we set the shutting_down flag for watchdog
			}
		});
}

bool DataConcentrator::isShuttingDown()
{
	return shutting_down;
}
bool DataConcentrator::isShutDown()
{
	return shut_down;
}

Json::Value DataConcentrator::SpoofEvent(std::stringstream& ss, SharedStatusCallback_t callback)
{
	Json::Value result(Json::objectValue);
	std::string snd_name,rcv_name,event_json_str;
	if(extract_delimited_string("\"'`/",ss,snd_name)
	   && extract_delimited_string("\"'`/",ss,rcv_name)
	   && extract_delimited_string("\"'`/",ss,event_json_str))
	{
		auto rcv_it = IOHandler::GetIOHandlers().find(rcv_name);
		auto end = IOHandler::GetIOHandlers().end();
		if(rcv_it == end)
			return IUIResponder::GenerateResult("Failed to find receiver IOHandler.");
		try
		{
			auto event = EventInfoFromJson(event_json_str);
			rcv_it->second->Event(event,snd_name,callback);
		}
		catch(const std::exception& e)
		{
			return IUIResponder::GenerateResult(e.what());
		}
		return IUIResponder::GenerateResult("Success");
	}
	else
		return IUIResponder::GenerateResult("Usage: spoof_event <sender IOHandler> <receiver IOHandler> <EventInfo JSON>");
}
