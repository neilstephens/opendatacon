/*	opendatacon
 *
 *	Copyright (c) 2026:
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
 *
 *	Author: Neil Stephens
 */

#include <opendatacon/ConfigParser.h>
#include <opendatacon/asio.h>
#include <opendatacon/asio_syslog_spdlog_sink.h>
#include <opendatacon/filter_spdlog_sink.h>
#include <stdexcept>

extern "C" spdlog::sinks::sink* new_SyslogLoggingSink(const std::string& Name, const std::string& File, const Json::Value& Overrides)
{
	FlatConfig conf(File,Overrides);
	const auto& c = conf.Config;
	if(!c.isMember("Host"))
		throw std::runtime_error("SyslogLogging needs a Host");
	auto get = [&](const char* name, const char* def) { return c.isMember(name) ? c[name].asString() : std::string(def); };
	return new odc::filter_spdlog_sink_mt<odc::asio_syslog_spdlog_sink_mt>(
		*odc::asio_service::Get(),c["Host"].asString(),get("Port","514"),1,get("LocalHost","-"),get("AppName","opendatacon"),get("MsgCategory","-"));
}

extern "C" void delete_SyslogLoggingSink(spdlog::sinks::sink* pSink)
{
	delete pSink;
}
