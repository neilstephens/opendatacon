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
#include <opendatacon/TCPstringbuf.h>
#include <opendatacon/asio.h>
#include <opendatacon/filter_spdlog_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include <ostream>
#include <stdexcept>

namespace
{
//the stream has to exist before the sink that writes to it
struct TCPStream
{
	TCPStream(const std::string& host, const std::string& port, bool isServer): Stream(&Buf)
	{
		Buf.Init(odc::asio_service::Get(),isServer,host,port);
	}
	~TCPStream()
	{
		Buf.DeInit();
	}
	odc::TCPstringbuf Buf;
	std::ostream Stream;
};

class TCPLogSink: private TCPStream, public odc::filter_spdlog_sink_mt<spdlog::sinks::ostream_sink_mt>
{
	using Base = odc::filter_spdlog_sink_mt<spdlog::sinks::ostream_sink_mt>;
public:
	TCPLogSink(const std::string& host, const std::string& port, bool isServer):
		TCPStream(host,port,isServer),
		Base(Stream,true)
	{}
};
}

extern "C" spdlog::sinks::sink* new_TCPLoggingSink(const std::string& Name, const std::string& File, const Json::Value& Overrides)
{
	FlatConfig conf(File,Overrides);
	for(const auto* member : {"IP","Port","TCPClientServer"})
		if(!conf.Config.isMember(member))
			throw std::runtime_error("TCPLogging needs IP, Port and TCPClientServer");
	const auto mode = conf.Config["TCPClientServer"].asString();
	if(mode != "CLIENT" && mode != "SERVER")
		throw std::runtime_error("TCPLogging TCPClientServer has to be CLIENT or SERVER, not '"+mode+"'");
	return new TCPLogSink(conf.Config["IP"].asString(),conf.Config["Port"].asString(),mode == "SERVER");
}

extern "C" void delete_TCPLoggingSink(spdlog::sinks::sink* pSink)
{
	delete pSink;
}
