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
 * TranslationObject.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  Lifetime, as for the network objects: the handle (a userdata) owns the native object through a shared_ptr. From creation until close() the object
 *  is in the context's 'live' set and the handle is pinned by a registry reference, so neither is collected: callbacks go on until the script closes it.
 *  The engine is never destroyed on the Lua strand or inside a callback: it's handed to the io service.
 *  The engine's outputs come from any thread: they hop to the Lua strand, so a callback is never made from inside the call that caused it.
 */
#include "TranslationObject.h"
#include "LuaHelpers.h"
#include "IOTypeWrappers.h"
#include "NetCommon.h"
#include "TranslationWrappers.h"
#include <opendatacon/TranslationEngine.h>
#include <json/json.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <sstream>

namespace
{
const char* const TransMeta = "odc.Translation";
const char* const CtxMeta = "odc.TranslationContext";

std::atomic<size_t> LiveObjects{0};

using odcnet::PortInfo;
using odcnet::LogMsg;

constexpr int MaxConfigDepth = 32;

//A Lua value as JSON: a table is an array if its keys are 1..n, else an object (so an empty table is an empty object). False if there's no JSON form.
bool LuaToJson(lua_State* L, int idx, Json::Value& out, std::string& why, int depth = 0)
{
	idx = lua_absindex(L,idx);
	switch(lua_type(L,idx))
	{
		case LUA_TNIL:
			out = Json::Value();
			return true;
		case LUA_TBOOLEAN:
			out = static_cast<bool>(lua_toboolean(L,idx));
			return true;
		case LUA_TNUMBER:
			if(lua_isinteger(L,idx))
				out = static_cast<Json::Int64>(lua_tointeger(L,idx));
			else
				out = lua_tonumber(L,idx);
			return true;
		case LUA_TSTRING:
		{
			size_t len = 0;
			auto s = lua_tolstring(L,idx,&len);
			out = std::string(s,len);
			return true;
		}
		case LUA_TTABLE:
			break;
		default:
			why = std::string("a ")+luaL_typename(L,idx)+" has no JSON form";
			return false;
	}
	//(each level of a table uses a few slots of the Lua stack)
	if(depth > MaxConfigDepth || !lua_checkstack(L,4))
	{
		why = "it is nested too deeply";
		return false;
	}
	const auto n = static_cast<lua_Integer>(lua_rawlen(L,idx));
	size_t count = 0;
	bool seq = n > 0;
	lua_pushnil(L);
	while(lua_next(L,idx))
	{
		++count;
		if(lua_type(L,-2) == LUA_TSTRING)
			seq = false;
		else if(!(lua_isinteger(L,-2) && lua_tointeger(L,-2) >= 1 && lua_tointeger(L,-2) <= n))
		{
			lua_pop(L,2);
			why = "a table has a key that isn't a string or a list index";
			return false;
		}
		lua_pop(L,1);
	}
	if(seq && static_cast<lua_Integer>(count) != n)
	{
		why = "a table mixes a list and named members";
		return false;
	}
	if(seq)
	{
		out = Json::Value(Json::arrayValue);
		for(lua_Integer i = 1; i <= n; ++i)
		{
			lua_rawgeti(L,idx,i);
			Json::Value v;
			const bool ok = LuaToJson(L,-1,v,why,depth+1);
			lua_pop(L,1);
			if(!ok)
				return false;
			out.append(v);
		}
		return true;
	}
	out = Json::Value(Json::objectValue);
	lua_pushnil(L);
	while(lua_next(L,idx))
	{
		if(lua_type(L,-2) != LUA_TSTRING)
		{
			lua_pop(L,2);
			why = "a table mixes a list and named members";
			return false;
		}
		const std::string k = lua_tostring(L,-2);
		Json::Value v;
		const bool ok = LuaToJson(L,-1,v,why,depth+1);
		if(!ok)
		{
			lua_pop(L,2);
			return false;
		}
		out[k] = v;
		lua_pop(L,1);
	}
	return true;
}

//What a feed() cookie is: a nil, boolean, number or string, given back in the message
struct LuaCookie
{
	odc::Value Val;
};

class TransObj;
struct TransCtx
{
	PortInfo port;
	std::set<std::shared_ptr<TransObj>> live; //Lua strand only
};

class TransObj: public std::enable_shared_from_this<TransObj>
{
public:
	//The deleter posts the destruction to the io service, so it never happens on the Lua strand or inside a callback of the object
	static std::shared_ptr<TransObj> Create(const PortInfo& port, std::weak_ptr<TransCtx> ctx, std::unique_ptr<odc::TranslationEngine> engine)
	{
		auto ios = odc::asio_service::Get();
		std::shared_ptr<TransObj> p(new TransObj(port,std::move(ctx),std::move(engine)), [ios](TransObj* o)
			{
				if(ios->stopped())
					delete o;
				else
					ios->post([up{std::unique_ptr<TransObj>(o)}](){});
			});
		p->Init();
		return p;
	}

	~TransObj()
	{
		--LiveObjects;
	}

	//The handle is at the top of the stack: pin it until the object ends
	void Start(lua_State* L)
	{
		auto ctx = ctx_weak.lock();
		if(!ctx)
			return;
		ctx->live.insert(shared_from_this());
		lua_pushvalue(L,-1);
		handle_ref = luaL_ref(L,LUA_REGISTRYINDEX);
	}

	//Ends the object: no more callbacks, and the engine goes
	void Terminate()
	{
		if(closed)
			return;
		auto self = shared_from_this();
		closed = true;
		if(auto ctx = ctx_weak.lock())
			ctx->live.erase(self);
		for(auto& [id,ref] : drains)
			luaL_unref(port.L,LUA_REGISTRYINDEX,ref);
		drains.clear();
		if(engine)
		{
			auto ios = odc::asio_service::Get();
			std::shared_ptr<odc::TranslationEngine> e(std::move(engine));
			if(!ios->stopped())
				ios->post([e](){});
		}
		if(handle_ref != LUA_NOREF)
		{
			luaL_unref(port.L,LUA_REGISTRYINDEX,handle_ref);
			handle_ref = LUA_NOREF;
		}
		LogMsg(port.logname,spdlog::level::debug,port.name,"Translation closed.");
	}

	//---- the Lua methods (Lua strand)
	//(EventInfoFromLua() leaves what it pushed on the stack: put it back, so the arguments after the event are where they were)
	std::shared_ptr<odc::EventInfo> EventArg(lua_State* L)
	{
		const int nargs = lua_gettop(L);
		auto event = EventInfoFromLua(L,port.name,port.logname,2);
		lua_settop(L,nargs);
		return event;
	}

	int LuaFeed(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		auto event = EventArg(L);
		if(!event)
			return PushError(L,"invalid_options: event");
		std::string sender;
		if(!OptString(L,3,sender))
			return PushError(L,"invalid_options: sender");
		odc::DynamicFields dyn;
		if(!lua_isnoneornil(L,4))
		{
			if(!lua_istable(L,4))
				return PushError(L,"invalid_options: dynamic");
			lua_pushnil(L);
			while(lua_next(L,4))
			{
				const int vt = lua_type(L,-1);
				if(lua_type(L,-2) != LUA_TSTRING || !(vt == LUA_TBOOLEAN || vt == LUA_TNUMBER || vt == LUA_TSTRING))
				{
					lua_pop(L,2);
					return PushError(L,"invalid_options: dynamic");
				}
				dyn.emplace_back(lua_tostring(L,-2),FieldValueFromLua(L,-1));
				lua_pop(L,1);
			}
		}
		std::string variant;
		if(!OptString(L,5,variant))
			return PushError(L,"invalid_options: variant");
		std::shared_ptr<void> cookie;
		if(!CookieArg(L,6,cookie))
			return PushError(L,"invalid_options: cookie");
		try
		{
			engine->Feed(event,sender,dyn,variant,cookie);
		}
		catch(const std::exception& e)
		{
			return PushError(L,e.what());
		}
		return PushTrue(L);
	}

	//A cookie is a nil, boolean, number or string
	static bool CookieArg(lua_State* L, int idx, std::shared_ptr<void>& cookie)
	{
		if(lua_isnoneornil(L,idx))
			return true;
		const int ct = lua_type(L,idx);
		if(!(ct == LUA_TBOOLEAN || ct == LUA_TNUMBER || ct == LUA_TSTRING))
			return false;
		cookie = std::make_shared<LuaCookie>(LuaCookie{FieldValueFromLua(L,idx)});
		return true;
	}

	int LuaFeedPayload(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		std::string channel, key, value, variant;
		if(!OptString(L,2,channel))
			return PushError(L,"invalid_options: channel");
		if(!OptString(L,3,key))
			return PushError(L,"invalid_options: key");
		if(lua_type(L,4) != LUA_TSTRING || !OptString(L,4,value))
			return PushError(L,"invalid_options: value");
		if(!OptString(L,5,variant))
			return PushError(L,"invalid_options: variant");
		const bool has_key = !lua_isnoneornil(L,3);
		std::shared_ptr<void> cookie;
		if(!CookieArg(L,6,cookie))
			return PushError(L,"invalid_options: cookie");
		try
		{
			if(!engine->FeedPayload(channel,has_key ? reinterpret_cast<const uint8_t*>(key.data()) : nullptr,key.size(),
				reinterpret_cast<const uint8_t*>(value.data()),value.size(),variant,cookie))
			{
				lua_pushboolean(L,false);
				lua_pushstring(L,"no_match");
				return 2;
			}
		}
		catch(const std::exception& e)
		{
			return PushError(L,e.what());
		}
		return PushTrue(L);
	}

	int LuaIsMapped(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		auto event = EventArg(L);
		if(!event)
			return PushError(L,"invalid_options: event");
		std::string sender;
		if(!OptString(L,3,sender))
			return PushError(L,"invalid_options: sender");
		try
		{
			lua_pushboolean(L,engine->IsMapped(event,sender));
		}
		catch(const std::exception& e)
		{
			return PushError(L,e.what());
		}
		return 1;
	}

	int LuaFlush(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		try
		{
			engine->Flush();
		}
		catch(const std::exception& e)
		{
			return PushError(L,e.what());
		}
		return PushTrue(L);
	}

	int LuaDrain(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		if(!lua_isfunction(L,2))
			return PushError(L,"invalid_options: callback");
		lua_pushvalue(L,2);
		const auto id = ++drain_id;
		drains[id] = luaL_ref(L,LUA_REGISTRYINDEX);
		auto weak = weak_from_this();
		try
		{
			engine->Drain([weak,id](bool)
				{
					if(auto self = weak.lock())
						self->Hop([id](TransObj& o){ o.OnDrained(id); });
				});
		}
		catch(const std::exception& e)
		{
			luaL_unref(L,LUA_REGISTRYINDEX,drains[id]);
			drains.erase(id);
			return PushError(L,e.what());
		}
		return PushTrue(L);
	}

	int LuaChannels(lua_State* L)
	{
		if(closed)
			return PushError(L,"closed");
		const auto& channels = engine->Channels();
		lua_createtable(L,static_cast<int>(channels.size()),0);
		lua_Integer i = 0;
		for(const auto& c : channels)
		{
			lua_pushlstring(L,c.data(),c.size());
			lua_rawseti(L,-2,++i);
		}
		return 1;
	}

	int LuaOn(lua_State* L)
	{
		std::string ev = luaL_checkstring(L,2);
		if(ev.rfind("on_",0) == 0)
			ev = ev.substr(3);
		if(!(ev == "message" || ev == "events" || ev == "error") || (!lua_isfunction(L,3) && !lua_isnil(L,3)))
			return PushError(L,"invalid_options: "+ev);
		if(closed)
			return PushError(L,"closed");
		lua_getiuservalue(L,1,1);
		lua_pushvalue(L,3);
		lua_setfield(L,-2,ev.c_str());
		lua_pop(L,1);
		return PushTrue(L);
	}

	int LuaClose(lua_State* L)
	{
		Terminate();
		return PushTrue(L);
	}

private:
	TransObj(const PortInfo& port, std::weak_ptr<TransCtx> ctx, std::unique_ptr<odc::TranslationEngine> engine):
		port(port),
		ctx_weak(std::move(ctx)),
		engine(std::move(engine))
	{
		++LiveObjects;
	}

	void Init()
	{
		auto weak = weak_from_this();
		engine->SetOutputs(
			[weak](odc::TranslationEngine::Message&& msg)
			{
				if(auto self = weak.lock())
					self->Hop([m{std::move(msg)}](TransObj& o){ o.OnMessage(m); });
			},
			[weak](odc::EventsOut&& events)
			{
				if(auto self = weak.lock())
					self->Hop([e{std::move(events)}](TransObj& o){ o.OnEvents(e); });
			},
			[weak](const std::string& err)
			{
				if(auto self = weak.lock())
					self->Hop([err](TransObj& o){ o.OnError(err); });
			});
	}

	//An optional string argument. False if it's something else. (It doesn't raise a Lua error: that would jump over the C++ objects that the caller has.)
	static bool OptString(lua_State* L, int idx, std::string& out)
	{
		out.clear();
		if(lua_isnoneornil(L,idx))
			return true;
		if(lua_type(L,idx) != LUA_TSTRING)
			return false;
		size_t len = 0;
		auto s = lua_tolstring(L,idx,&len);
		out.assign(s,len);
		return true;
	}

	static int PushTrue(lua_State* L)
	{
		lua_pushboolean(L,true);
		return 1;
	}

	static int PushError(lua_State* L, const std::string& err)
	{
		lua_pushnil(L);
		lua_pushstring(L,err.c_str());
		return 2;
	}

	//From any thread: run f on the Lua strand, if the host is still alive and the object not closed
	template<typename F>
	void Hop(F&& f)
	{
		auto self = weak_from_this().lock();
		auto strand = port.strand.lock();
		auto tracker = port.tracker.lock();
		if(!self || !strand || !tracker)
			return;
		strand->post([self,tracker,f{std::forward<F>(f)}]() mutable
			{
				if(!self->closed)
					f(*self);
			});
	}

	//Calls the script's callback for an event: fn(handle, ...) with the arguments that push pushes (returning how many). Returns false if there isn't one.
	//An error is logged, and the object carries on.
	template<typename F>
	bool Call(const char* event, F&& push)
	{
		if(handle_ref == LUA_NOREF)
			return false;
		lua_State* L = port.L;
		const int top = lua_gettop(L);
		if(!lua_checkstack(L,8))
			return false;
		lua_rawgeti(L,LUA_REGISTRYINDEX,handle_ref);
		lua_getiuservalue(L,-1,1);
		if(!lua_istable(L,-1))
		{
			lua_settop(L,top);
			return false;
		}
		lua_getfield(L,-1,event);
		if(!lua_isfunction(L,-1))
		{
			lua_settop(L,top);
			return false;
		}
		lua_pushvalue(L,top+1);
		const int nargs = 1 + push(L);
		if(PCallTraceback(L,nargs,0) != LUA_OK)
		{
			std::string err = lua_isstring(L,-1) ? lua_tostring(L,-1) : "(error object is not a string)";
			LogMsg(port.logname,spdlog::level::err,port.name,std::string("Error calling Translation on_")+event+" callback: "+err);
		}
		lua_settop(L,top);
		return true;
	}

	//---- outputs (Lua strand, object not closed)
	void OnMessage(const odc::TranslationEngine::Message& msg)
	{
		Call("message",[&](lua_State* L)
			{
				lua_createtable(L,0,5);
				auto str = [L](const char* k, const char* d, size_t n){ lua_pushlstring(L,d,n); lua_setfield(L,-2,k); };
				str("channel",msg.Channel.data(),msg.Channel.size());
				str("key",reinterpret_cast<const char*>(msg.Key.data()),msg.Key.size());
				str("value",reinterpret_cast<const char*>(msg.Value.data()),msg.Value.size());
				str("variant",msg.Variant.data(),msg.Variant.size());
				if(auto cookie = static_cast<const LuaCookie*>(msg.Cookie.get()))
				{
					PushFieldValue(L,cookie->Val);
					lua_setfield(L,-2,"cookie");
				}
				return 1;
			});
	}

	void OnEvents(const odc::EventsOut& events)
	{
		Call("events",[&](lua_State* L)
			{
				lua_createtable(L,static_cast<int>(events.Items.size()),0);
				lua_Integer i = 0;
				for(const auto& item : events.Items)
				{
					PushEventInfo(L,item.Event);
					lua_rawseti(L,-2,++i);
				}
				lua_createtable(L,0,static_cast<int>(events.Envelope.size()));
				for(const auto& [k,v] : events.Envelope)
				{
					PushFieldValue(L,v);
					lua_setfield(L,-2,k.c_str());
				}
				if(auto cookie = static_cast<const LuaCookie*>(events.Cookie.get()))
					PushFieldValue(L,cookie->Val);
				else
					lua_pushnil(L);
				if(std::none_of(events.Items.begin(),events.Items.end(),[](const auto& i){ return bool(i.OnStatus); }))
					return 3;
				//callbacks[i]: function(status) for events[i], as for odc.PublishEvent()
				lua_createtable(L,static_cast<int>(events.Items.size()),0);
				i = 0;
				for(const auto& item : events.Items)
				{
					++i;
					if(!item.OnStatus)
						continue;
					auto p = lua_newuserdatauv(L,sizeof(std::shared_ptr<void>),0);
					new(p) std::shared_ptr<void>(std::make_shared<std::function<void (odc::CommandStatus)>>(item.OnStatus));
					luaL_getmetatable(L,"std_shared_ptr_void");
					lua_setmetatable(L,-2);
					lua_pushcclosure(L,[](lua_State* const L) -> int
						{
							auto cb_void = static_cast<std::shared_ptr<void>*>(lua_touserdata(L,lua_upvalueindex(1)));
							auto cb = std::static_pointer_cast<std::function<void (odc::CommandStatus)>>(*cb_void);
							(*cb)(static_cast<odc::CommandStatus>(luaL_checkinteger(L,1)));
							return 0;
						},1);
					lua_rawseti(L,-2,i);
				}
				return 4;
			});
	}

	void OnError(const std::string& err)
	{
		const bool called = Call("error",[&](lua_State* L)
			{
				lua_pushlstring(L,err.data(),err.size());
				return 1;
			});
		if(!called)
			LogMsg(port.logname,spdlog::level::err,port.name,"Translation: "+err);
	}

	void OnDrained(uint64_t id)
	{
		auto it = drains.find(id);
		if(it == drains.end())
			return;
		lua_State* L = port.L;
		const int top = lua_gettop(L);
		lua_rawgeti(L,LUA_REGISTRYINDEX,it->second);
		luaL_unref(L,LUA_REGISTRYINDEX,it->second);
		drains.erase(it);
		if(handle_ref != LUA_NOREF)
		{
			lua_rawgeti(L,LUA_REGISTRYINDEX,handle_ref);
			if(PCallTraceback(L,1,0) != LUA_OK)
				LogMsg(port.logname,spdlog::level::err,port.name,std::string("Error calling Translation drain callback: ")+(lua_isstring(L,-1) ? lua_tostring(L,-1) : "(error object is not a string)"));
		}
		lua_settop(L,top);
	}

	const PortInfo port;
	const std::weak_ptr<TransCtx> ctx_weak;

	//Lua strand only
	bool closed = false;
	int handle_ref = LUA_NOREF;
	uint64_t drain_id = 0;
	std::map<uint64_t,int> drains;
	std::unique_ptr<odc::TranslationEngine> engine;
};

struct TransHandle
{
	std::shared_ptr<TransObj> obj;
};

TransObj& Self(lua_State* L)
{
	auto h = static_cast<TransHandle*>(luaL_checkudata(L,1,TransMeta));
	return *h->obj;
}

//odc.Translation{...}: upvalue 1 is the context
int TransNew(lua_State* L)
{
	auto pCtx = *static_cast<std::shared_ptr<TransCtx>*>(lua_touserdata(L,lua_upvalueindex(1)));
	auto fail = [L](const std::string& error)
			{
				lua_pushnil(L);
				lua_pushstring(L,error.c_str());
				return 2;
			};
	if(!lua_istable(L,1))
		return fail("invalid_options: options");

	static const std::set<std::string> known{"config","direction","on_message","on_events","on_error"};
	lua_pushnil(L);
	while(lua_next(L,1))
	{
		std::string key = (lua_type(L,-2) == LUA_TSTRING) ? lua_tostring(L,-2) : "(non-string key)";
		lua_pop(L,1);
		if(!known.count(key))
		{
			lua_pop(L,1);
			return fail("invalid_options: "+key);
		}
	}
	for(const char* cb : {"on_message","on_events","on_error"})
	{
		lua_getfield(L,1,cb);
		const bool ok = lua_isnil(L,-1) || lua_isfunction(L,-1);
		lua_pop(L,1);
		if(!ok)
			return fail(std::string("invalid_options: ")+cb);
	}

	auto direction = odc::TranslationEngine::Direction::Both;
	lua_getfield(L,1,"direction");
	if(!lua_isnil(L,-1))
	{
		const std::string d = lua_isstring(L,-1) ? lua_tostring(L,-1) : "";
		if(d == "forward")
			direction = odc::TranslationEngine::Direction::Forward;
		else if(d == "reverse")
			direction = odc::TranslationEngine::Direction::Reverse;
		else if(d != "both")
		{
			lua_pop(L,1);
			return fail("invalid_options: direction");
		}
	}
	lua_pop(L,1);

	Json::Value root;
	lua_getfield(L,1,"config");
	if(lua_type(L,-1) == LUA_TSTRING)
	{
		Json::CharReaderBuilder builder;
		std::string errs;
		std::istringstream ss(lua_tostring(L,-1));
		if(!Json::parseFromStream(builder,ss,&root,&errs))
		{
			lua_pop(L,1);
			return fail("config: not valid JSON: "+errs);
		}
	}
	else if(lua_istable(L,-1))
	{
		std::string why;
		if(!LuaToJson(L,-1,root,why))
		{
			lua_pop(L,1);
			return fail("config: "+why);
		}
	}
	else
	{
		lua_pop(L,1);
		return fail("invalid_options: config");
	}
	lua_pop(L,1);

	std::unique_ptr<odc::TranslationEngine> engine;
	try
	{
		engine = odc::TranslationEngine::CreateFromConfig(root,direction);
	}
	catch(const std::exception& e)
	{
		return fail(std::string("config: ")+e.what());
	}

	auto h = static_cast<TransHandle*>(lua_newuserdatauv(L,sizeof(TransHandle),1));
	new(h) TransHandle();
	luaL_setmetatable(L,TransMeta);

	//the callbacks live in the handle, so a handle that is closed and collected takes them with it
	lua_newtable(L);
	for(const char* ev : {"message","events","error"})
	{
		lua_getfield(L,1,(std::string("on_")+ev).c_str());
		lua_setfield(L,-2,ev);
	}
	lua_setiuservalue(L,-2,1);

	h->obj = TransObj::Create(pCtx->port,pCtx,std::move(engine));
	h->obj->Start(L);
	return 1;
}

int TransGC(lua_State* L)
{
	auto h = static_cast<TransHandle*>(lua_touserdata(L,1));
	std::destroy_at(h);
	return 0;
}

int CtxGC(lua_State* L)
{
	auto p = static_cast<std::shared_ptr<TransCtx>*>(lua_touserdata(L,1));
	std::destroy_at(p);
	return 0;
}

const luaL_Reg TransMethods[] =
{
	{"feed",[](lua_State* L) -> int { return Self(L).LuaFeed(L); }},
	{"feed_payload",[](lua_State* L) -> int { return Self(L).LuaFeedPayload(L); }},
	{"is_mapped",[](lua_State* L) -> int { return Self(L).LuaIsMapped(L); }},
	{"flush",[](lua_State* L) -> int { return Self(L).LuaFlush(L); }},
	{"drain",[](lua_State* L) -> int { return Self(L).LuaDrain(L); }},
	{"channels",[](lua_State* L) -> int { return Self(L).LuaChannels(L); }},
	{"on",[](lua_State* L) -> int { return Self(L).LuaOn(L); }},
	{"close",[](lua_State* L) -> int { return Self(L).LuaClose(L); }},
	{nullptr,nullptr}
};
} //namespace

void ExportTranslationObjects(lua_State* const L,
	std::shared_ptr<odc::strand_t> pSyncStrand,
	std::shared_ptr<void> handler_tracker,
	const std::string& Name,
	const std::string& LogName)
{
	lua_getglobal(L,"odc");
	if(!lua_istable(L,-1))
	{
		lua_pop(L,1);
		return;
	}

	if(luaL_newmetatable(L,CtxMeta))
	{
		lua_pushcfunction(L,CtxGC);
		lua_setfield(L,-2,"__gc");
	}
	lua_pop(L,1);

	if(luaL_newmetatable(L,TransMeta))
	{
		lua_pushcfunction(L,TransGC);
		lua_setfield(L,-2,"__gc");
		lua_newtable(L);
		luaL_setfuncs(L,TransMethods,0);
		lua_setfield(L,-2,"__index");
	}
	lua_pop(L,1);

	auto ctx = std::make_shared<TransCtx>();
	ctx->port = PortInfo{L,pSyncStrand,handler_tracker,Name,LogName};
	auto p = lua_newuserdatauv(L,sizeof(std::shared_ptr<TransCtx>),0);
	new(p) std::shared_ptr<TransCtx>(ctx);
	luaL_setmetatable(L,CtxMeta);
	lua_pushcclosure(L,TransNew,1);
	lua_setfield(L,-2,"Translation");
	lua_pop(L,1);
}

size_t TranslationObjectCount()
{
	return LiveObjects.load();
}
