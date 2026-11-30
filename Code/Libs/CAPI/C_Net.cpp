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
 * C_Net.cpp
 *
 *  The network functions of the C host API (1.2): TCP/TLS sockets on TCPSessionManager,
 *  and an HTTP(S) client and server on Simple-Web-Server, all on ODC's io service.
 */

#include "C_Internal.h"
#include <opendatacon/TCPSessionManager.h>
#include <opendatacon/TLSConf.h>
#include <opendatacon/asio.h>
#include <opendatacon/spdlog.h>
//(SWS after opendatacon/asio.h: it includes standalone asio, which is ODC's)
#include <server_http.hpp>
#include <client_http.hpp>
#ifdef USE_HTTPS
#include <server_https.hpp>
#include <client_https.hpp>
#endif
#include <json/json.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <regex>
#include <sstream>

namespace
{
std::string& NetError()
{
	thread_local std::string last_error;
	return last_error;
}

bool ParseOptions(const char* json, Json::Value& root)
{
	if(!json)
	{
		NetError() = "options_json is null";
		return false;
	}
	Json::CharReaderBuilder builder;
	std::string errs;
	std::istringstream ss(json);
	if(!Json::parseFromStream(builder,ss,&root,&errs) || !root.isObject())
	{
		NetError() = "options_json isn't a JSON object: "+errs;
		return false;
	}
	return true;
}

std::string StrOpt(const Json::Value& o, const char* name, const std::string& def = "")
{
	return o.isMember(name) && o[name].isString() ? o[name].asString() : def;
}

bool BoolOpt(const Json::Value& o, const char* name, bool def)
{
	return o.isMember(name) && o[name].isBool() ? o[name].asBool() : def;
}

//a port number: an integer or a string of digits, 1 to 65535. "" if it isn't
std::string PortOpt(const Json::Value& o, const char* name)
{
	if(!o.isMember(name))
		return "";
	const auto& v = o[name];
	Json::UInt64 n = 0;
	if(v.isUInt64())
		n = v.asUInt64();
	else if(v.isString() && !v.asString().empty() && v.asString().size() <= 5 && v.asString().find_first_not_of("0123456789") == std::string::npos)
		n = std::stoull(v.asString());
	return n >= 1 && n <= 65535 ? std::to_string(n) : "";
}

bool HasControlChars(const std::string& s)
{
	return s.find_first_of("\r\n") != std::string::npos;
}

asio::io_context& IoContext(odc::asio_service& ios)
{
	return static_cast<asio::io_context&>(ios.make_steady_timer()->get_executor().context());
}

//ODC's io_context, kept alive as long as a copy of the pointer
std::shared_ptr<asio::io_context> SharedIoContext()
{
	auto ios = odc::asio_service::Get();
	return std::shared_ptr<asio::io_context>(&IoContext(*ios),[ios](asio::io_context*){});
}
}

/* ------------------------------------------------------------------ */
/*  Sockets                                                            */
/* ------------------------------------------------------------------ */
struct C_Socket
{
	C_SocketCallbacks cb;
	void* user = nullptr;
	std::string end_reason;                       //only touched on the manager's strand
	std::unique_ptr<odc::TCPSessionManager> pMgr; //last: destroyed first, which waits for the callbacks
};

extern "C" C_Socket* odc_SocketCreate(const char* options_json, const struct C_SocketCallbacks* callbacks, void* user)
{
	try
	{
		Json::Value root;
		if(!ParseOptions(options_json,root))
			return nullptr;
		const bool server = BoolOpt(root,"server",false);
		const bool auto_reopen = BoolOpt(root,"auto_reopen",false);
		const auto host = StrOpt(root,"host",server ? "127.0.0.1" : "");
		const auto port = PortOpt(root,"port");
		if(host.empty() || host.size() > 255)
			throw std::invalid_argument("invalid_options: host");
		if(port.empty())
			throw std::invalid_argument("invalid_options: port");
		const auto retry = root.get("retry_ms",0);
		if(!retry.isUInt() || retry.asUInt() > 65535)
			throw std::invalid_argument("invalid_options: retry_ms");

		auto sock = std::make_unique<C_Socket>();
		if(callbacks)
			sock->cb = *callbacks;
		else
			std::memset(&sock->cb,0,sizeof(sock->cb));
		sock->user = user;
		auto* s = sock.get();

		auto read_cb = [s](odc::buf_t& buf)
				   {
					   std::string data(asio::buffers_begin(buf.data()),asio::buffers_end(buf.data()));
					   buf.consume(buf.size());
					   if(s->cb.on_data)
						   s->cb.on_data(s->user,reinterpret_cast<const uint8_t*>(data.data()),data.size());
				   };
		auto log_cb = [desc{host+":"+port}](const std::string& level, const std::string& msg)
				  {
					  if(auto log = odc::spdlog_get("opendatacon"))
						  log->log(spdlog::level::from_str(level),"Socket {}: {}",desc,msg);
				  };

		const bool tls = root.isMember("tls");
		if(tls)
		{
			if(!odc::tls::TlsSupported())
				throw std::invalid_argument("no_tls");
			Json::Value section = root["tls"];
			if(!section.isObject())
				throw std::invalid_argument("invalid_options: tls");
			section["Enabled"] = true;
			if(!server && !section.isMember("VerifyHostname"))
				section["VerifyHostname"] = true;
			Json::Value tls_root(Json::objectValue);
			tls_root["TLS"] = section;
			odc::tls::TlsConf conf;
			std::vector<std::string> problems;
			odc::tls::ParseTlsConf(tls_root,server,conf,problems);
			if(!problems.empty())
			{
				std::string all;
				for(const auto& p : problems)
					all += (all.empty() ? "" : "; ")+p;
				throw std::invalid_argument("tls config: "+all);
			}
			std::string error;
			auto ctx = odc::tls::Context::Create(conf,server ? odc::tls::Role::Server : odc::tls::Role::Client,error);
			if(!ctx)
				throw std::invalid_argument(error.empty() ? "tls config: the TLS context could not be created" : error);
			sock->pMgr = std::make_unique<odc::TCPSessionManager>(odc::asio_service::Get(),server,host,port,ctx,StrOpt(root,"peer_name"),
				read_cb,[](bool){},std::numeric_limits<size_t>::max(),auto_reopen,static_cast<uint16_t>(retry.asUInt()),0,0,0,log_cb);
		}
		else
			sock->pMgr = std::make_unique<odc::TCPSessionManager>(odc::asio_service::Get(),server,host,port,read_cb,[](bool){},
				std::numeric_limits<size_t>::max(),auto_reopen,static_cast<uint16_t>(retry.asUInt()),0,0,0,log_cb);

		odc::TCPSessionManager::SessionEvents events;
		//(plain TCP: established is when the connection is up)
		events.onEstablished = [s](const odc::tls::PeerInfo&, uint64_t serial)
					     {
						     if(s->cb.on_open)
							     s->cb.on_open(s->user,serial);
					     };
		events.onConnection = [s](bool up, uint64_t)
					    {
						    if(up)
							    return;
						    auto reason = s->end_reason.empty() ? std::string("closed") : s->end_reason;
						    s->end_reason.clear();
						    if(s->cb.on_close)
							    s->cb.on_close(s->user,reason.c_str());
					    };
		if(tls)
			events.onEnded = [s](const odc::TCPSessionManager::SessionEnd& end)
					     {
						     s->end_reason = end.kind == odc::TCPSessionManager::SessionEnd::Kind::Failed ? "tls_failed: "+end.reason : "closed";
					     }
		;
		sock->pMgr->SetSessionEvents(events);
		return sock.release();
	}
	catch(const std::exception& e)
	{
		NetError() = e.what();
		return nullptr;
	}
}

extern "C" int odc_SocketOpen(C_Socket* socket)
{
	if(!socket)
		return 1;
	socket->pMgr->Open();
	return 0;
}

extern "C" int odc_SocketWrite(C_Socket* socket, const uint8_t* data, size_t size)
{
	if(!socket || (!data && size) || !socket->pMgr->Connected())
		return 1;
	socket->pMgr->Write(std::string(reinterpret_cast<const char*>(data),size));
	return 0;
}

extern "C" void odc_SocketClose(C_Socket* socket)
{
	if(socket)
		socket->pMgr->Close();
}

extern "C" void odc_SocketDestroy(C_Socket* socket)
{
	if(!socket)
		return;
	socket->pMgr->Close();
	delete socket;
}

/* ------------------------------------------------------------------ */
/*  HTTP client                                                        */
/* ------------------------------------------------------------------ */
namespace
{
//SWS's client, on ODC's io service
template<class S>
struct WebClient: SimpleWeb::Client<S>
{
	template<typename ... Args>
	explicit WebClient(Args&& ... args): SimpleWeb::Client<S>(std::forward<Args>(args)...)
	{
		this->io_service = SharedIoContext();
	}
};

struct ClientRequest
{
	std::string method;
	std::string path;
	std::string body;
	SimpleWeb::CaseInsensitiveMultimap headers;
	long timeout_s;
	size_t max_response;
	C_HttpResponseFunc_t callback;
	void* user;
};

template<class C>
void RunRequest(std::shared_ptr<C> client, std::shared_ptr<ClientRequest> req)
{
	client->config.timeout = req->timeout_s;
	client->config.max_response_streambuf_size = req->max_response;
	auto finished = std::make_shared<std::atomic<bool>>(false);
	client->request(req->method,req->path,req->body,req->headers,
		[client,req,finished](std::shared_ptr<typename C::Response> response, const SimpleWeb::error_code& ec)
		{
			//an error can be reported more than once: the first counts
			if(finished->exchange(true))
				return;
			C_HttpResponse out{};
			std::string error, body;
			std::vector<std::pair<std::string,std::string>> hdrs;
			std::vector<C_HttpHeader> chdrs;
			if(ec)
				error = ec.message();
			else
			{
				try
				{
					out.status = std::stoi(response->status_code.substr(0,3));
					for(const auto& h : response->header)
						hdrs.emplace_back(h.first,h.second);
					body = response->content.string();
				}
				catch(const std::exception&)
				{
					error = "bad_response";
				}
			}
			for(const auto& h : hdrs)
				chdrs.push_back({h.first.c_str(),h.second.c_str()});
			out.error = error.empty() ? nullptr : error.c_str();
			out.headers = chdrs.data();
			out.header_count = chdrs.size();
			out.body = reinterpret_cast<const uint8_t*>(body.data());
			out.body_size = body.size();
			req->callback(req->user,&out);
			//not destroyed in its own callback
			odc::asio_service::Get()->post([client](){});
		});
}
}

extern "C" int odc_HttpRequest(const char* options_json, const uint8_t* body, size_t body_size, C_HttpResponseFunc_t callback, void* user)
{
	try
	{
		Json::Value root;
		if(!ParseOptions(options_json,root))
			return 1;
		if(!callback || (!body && body_size))
			throw std::invalid_argument("invalid_options: callback or body");

		const auto url = StrOpt(root,"url");
		const bool https = url.rfind("https://",0) == 0;
		if(!https && url.rfind("http://",0) != 0)
			throw std::invalid_argument("invalid_options: url (http:// or https://)");
		const auto rest = url.substr(https ? 8 : 7);
		const auto slash = rest.find_first_of("/?");
		auto host_port = rest.substr(0,slash);
		auto path = slash == std::string::npos ? std::string("/") : rest.substr(slash);
		if(path[0] == '?')
			path = "/"+path;
		if(host_port.empty() || host_port.find_first_of("[]@ ") != std::string::npos)
			throw std::invalid_argument("invalid_options: url host");
		if(HasControlChars(path) || path.find(' ') != std::string::npos)
			throw std::invalid_argument("invalid_options: url path");

		auto req = std::make_shared<ClientRequest>();
		req->method = StrOpt(root,"method","GET");
		if(req->method.empty() || HasControlChars(req->method) || req->method.find(' ') != std::string::npos)
			throw std::invalid_argument("invalid_options: method");
		req->path = path;
		req->body.assign(reinterpret_cast<const char*>(body),body_size);
		if(root.isMember("headers"))
		{
			if(!root["headers"].isObject())
				throw std::invalid_argument("invalid_options: headers");
			for(const auto& name : root["headers"].getMemberNames())
			{
				const auto value = root["headers"][name].asString();
				if(name.empty() || HasControlChars(name) || HasControlChars(value) || name.find(':') != std::string::npos)
					throw std::invalid_argument("invalid_options: headers");
				req->headers.emplace(name,value);
			}
		}
		req->headers.emplace("Connection","close");
		if(req->body.empty() && (req->method == "POST" || req->method == "PUT" || req->method == "PATCH"))
			req->headers.emplace("Content-Length","0");
		const auto timeout_ms = root.get("timeout_ms",15000).asUInt64();
		req->timeout_s = static_cast<long>((timeout_ms+999)/1000);
		req->max_response = static_cast<size_t>(root.get("max_response_bytes",1048576).asUInt64());
		req->callback = callback;
		req->user = user;

		if(!https)
		{
			RunRequest(std::make_shared<WebClient<SimpleWeb::HTTP>>(host_port),req);
			return 0;
		}
		#ifdef USE_HTTPS
		const auto& tls = root["tls"];
		if(root.isMember("tls") && !tls.isObject())
			throw std::invalid_argument("invalid_options: tls");
		RunRequest(std::make_shared<WebClient<SimpleWeb::HTTPS>>(host_port,BoolOpt(tls,"VerifyPeer",true),
			StrOpt(tls,"CertFile"),StrOpt(tls,"KeyFile"),StrOpt(tls,"CAFile")),req);
		return 0;
		#else
		throw std::invalid_argument("no_tls");
		#endif
	}
	catch(const std::exception& e)
	{
		NetError() = e.what();
		return 1;
	}
}

/* ------------------------------------------------------------------ */
/*  HTTP server                                                        */
/* ------------------------------------------------------------------ */
struct C_HttpExchange
{
	//returns non-zero if status isn't known; sends the response if it is
	std::function<int(int,const SimpleWeb::CaseInsensitiveMultimap&,const std::string&)> respond;
};

struct C_HttpServer
{
	virtual ~C_HttpServer() = default;
	virtual void AddRoute(const std::string& method, const std::string& regex, C_HttpHandlerFunc_t handler, void* user) = 0;
	virtual int Start(uint16_t* out_port) = 0;
	virtual void Stop() = 0;
};

namespace
{
template<class S>
class TypedServer final: public C_HttpServer
{
public:
	template<typename ... Args>
	TypedServer(const std::string& address, uint16_t port, Args&& ... args): server(std::forward<Args>(args)...)
	{
		server.config.address = address;
		server.config.port = port;
		server.io_service = SharedIoContext();
		//SWS answers nothing at all for a request no route matches
		for(const char* m : {"GET","POST","PUT","DELETE","PATCH","HEAD","OPTIONS"})
			server.default_resource[m] = [](std::shared_ptr<typename S::Response> res, std::shared_ptr<typename S::Request>)
							     {
								     res->write(SimpleWeb::StatusCode::client_error_not_found,"Not Found");
							     }
		;
	}

	~TypedServer() override
	{
		server.stop();
	}

	void AddRoute(const std::string& method, const std::string& regex, C_HttpHandlerFunc_t handler, void* user) override
	{
		using Key = typename decltype(S::resource)::key_type;
		auto h = Handler(handler,user);
		if(method == "*")
			for(const char* m : {"GET","POST","PUT","DELETE","PATCH","HEAD","OPTIONS"})
				server.resource[Key(regex)][m] = h;
		else
			server.resource[Key(regex)][method] = h;
	}

	int Start(uint16_t* out_port) override
	{
		try
		{
			server.start();
		}
		catch(const std::exception& e)
		{
			NetError() = e.what();
			return 1;
		}
		if(out_port)
			*out_port = server.LocalPort();
		return 0;
	}

	void Stop() override
	{
		server.stop();
	}

private:
	//SWS's server, with the bound port made readable
	struct Exposed: S
	{
		template<typename ... Args>
		explicit Exposed(Args&& ... args): S(std::forward<Args>(args)...) {}
		unsigned short LocalPort()
		{
			try
			{
				return this->acceptor ? this->acceptor->local_endpoint().port() : 0;
			}
			catch(...)
			{
				return 0;
			}
		}
	};

	static std::function<void(std::shared_ptr<typename S::Response>, std::shared_ptr<typename S::Request>)> Handler(C_HttpHandlerFunc_t handler, void* user)
	{
		return [handler,user](std::shared_ptr<typename S::Response> res, std::shared_ptr<typename S::Request> req)
			 {
				 //SWS sends the response when the last reference is gone: the exchange holds this one until it is answered
				 auto ex = new C_HttpExchange;
				 ex->respond = [res](int status, const SimpleWeb::CaseInsensitiveMultimap& headers, const std::string& body) mutable
						   {
							   auto code = static_cast<SimpleWeb::StatusCode>(status);
							   if(!SimpleWeb::status_code_strings().count(code))
								   return 1;
							   res->write(code,body,headers);
							   res.reset();
							   return 0;
						   };
				 std::vector<C_HttpHeader> hdrs;
				 for(const auto& h : req->header)
					 hdrs.push_back({h.first.c_str(),h.second.c_str()});
				 const auto body = req->content.string();
				 C_HttpRequest creq{req->method.c_str(),req->path.c_str(),req->query_string.c_str(),hdrs.data(),hdrs.size(),
					              reinterpret_cast<const uint8_t*>(body.data()),body.size()};
				 handler(user,&creq,ex);
			 };
	}

	Exposed server;
};
}

extern "C" C_HttpServer* odc_HttpServerCreate(const char* options_json)
{
	try
	{
		Json::Value root;
		if(!ParseOptions(options_json,root))
			return nullptr;
		const auto address = StrOpt(root,"address","127.0.0.1");
		const auto port_val = root.get("port",0);
		if(!port_val.isUInt() || port_val.asUInt() > 65535)
			throw std::invalid_argument("invalid_options: port");
		const auto port = static_cast<uint16_t>(port_val.asUInt());
		if(!root.isMember("tls"))
			return new TypedServer<SimpleWeb::Server<SimpleWeb::HTTP>>(address,port);
		#ifdef USE_HTTPS
		const auto& tls = root["tls"];
		if(!tls.isObject() || StrOpt(tls,"CertFile").empty() || StrOpt(tls,"KeyFile").empty())
			throw std::invalid_argument("invalid_options: tls (CertFile and KeyFile)");
		return new TypedServer<SimpleWeb::Server<SimpleWeb::HTTPS>>(address,port,StrOpt(tls,"CertFile"),StrOpt(tls,"KeyFile"),StrOpt(tls,"CAFile"));
		#else
		throw std::invalid_argument("no_tls");
		#endif
	}
	catch(const std::exception& e)
	{
		NetError() = e.what();
		return nullptr;
	}
}

extern "C" int odc_HttpServerRoute(C_HttpServer* server, const char* method, const char* path_regex, C_HttpHandlerFunc_t handler, void* user)
{
	if(!server || !method || !path_regex || !handler)
	{
		NetError() = "Null argument";
		return 1;
	}
	try
	{
		std::regex check(path_regex); //reject a bad one here, not when the server starts
		server->AddRoute(method,path_regex,handler,user);
		return 0;
	}
	catch(const std::exception& e)
	{
		NetError() = e.what();
		return 1;
	}
}

extern "C" int odc_HttpServerStart(C_HttpServer* server, uint16_t* out_port)
{
	if(!server)
	{
		NetError() = "Null argument";
		return 1;
	}
	return server->Start(out_port);
}

extern "C" void odc_HttpServerStop(C_HttpServer* server)
{
	if(server)
		server->Stop();
}

extern "C" void odc_HttpServerDestroy(C_HttpServer* server)
{
	delete server;
}

extern "C" int odc_HttpServerRespond(C_HttpExchange* exchange, int status, const struct C_HttpHeader* headers, size_t header_count,
	const uint8_t* body, size_t body_size)
{
	if(!exchange || (!body && body_size) || (!headers && header_count))
	{
		NetError() = "Null argument";
		return 1;
	}
	SimpleWeb::CaseInsensitiveMultimap hdrs;
	for(size_t i = 0; i < header_count; ++i)
	{
		if(!headers[i].name || !headers[i].value || HasControlChars(headers[i].name) || HasControlChars(headers[i].value))
		{
			NetError() = "invalid header";
			return 1;
		}
		hdrs.emplace(headers[i].name,headers[i].value);
	}
	if(exchange->respond(status,hdrs,std::string(reinterpret_cast<const char*>(body),body_size)))
	{
		NetError() = "unknown HTTP status code";
		return 1;
	}
	delete exchange;
	return 0;
}

extern "C" const char* odc_NetLastError(void)
{
	return NetError().c_str();
}
