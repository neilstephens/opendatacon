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
 * LuaTranslation.cpp
 *
 *  Author: Neil Stephens
 */
/*
 *  LuaTranslation.cpp
 */

#include <Lua/Translation.h>
#include <Lua/Wrappers.h>
#include <Lua/DynamicSymbols.h>
#include "TranslationWrappers.h"
#include <opendatacon/Translation.h>
#include <opendatacon/asio.h>
#include <atomic>
#include <fstream>
#include <thread>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{

void PushValue(lua_State* const L, const odc::Value& v)
{
	std::visit([&](const auto& x)
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				lua_pushnil(L);
			else if constexpr (std::is_same_v<T,bool>)
				lua_pushboolean(L,x);
			else if constexpr (std::is_same_v<T,int64_t> || std::is_same_v<T,uint64_t>)
				lua_pushinteger(L,static_cast<lua_Integer>(x));
			else if constexpr (std::is_same_v<T,double> || std::is_same_v<T,float>)
				lua_pushnumber(L,static_cast<lua_Number>(x));
			else if constexpr (std::is_same_v<T,std::string>)
				lua_pushlstring(L,x.data(),x.size());
			else if constexpr (std::is_same_v<T,odc::Bytes>)
				lua_pushlstring(L,reinterpret_cast<const char*>(x.data()),x.size());
			else if constexpr (std::is_same_v<T,odc::EnumValue>)
				lua_pushinteger(L,static_cast<lua_Integer>(x.Num));
			else
				lua_pushinteger(L,static_cast<lua_Integer>(x.Ms));
		}, v);
}

odc::Value ValueFromLua(lua_State* const L, int idx)
{
	switch(lua_type(L,idx))
	{
		case LUA_TBOOLEAN: return static_cast<bool>(lua_toboolean(L,idx));
		case LUA_TNUMBER:
			if(lua_isinteger(L,idx))
				return static_cast<int64_t>(lua_tointeger(L,idx));
			return lua_tonumber(L,idx);
		case LUA_TSTRING:
		{
			size_t len;
			auto str = lua_tolstring(L,idx,&len);
			return std::string(str,len);
		}
		default: return {};
	}
}

class LuaTranslator: public odc::ISerialiser, public odc::IDeserialiser, public std::enable_shared_from_this<LuaTranslator>
{
public:
	LuaTranslator(const Json::Value& def, const odc::CodecEnv& env):
		Config(env.Config),
		Role(env.Role),
		Name("LuaTranslation("+env.Origin+")"),
		Log(env.Config.LogName),
		pStrand(odc::make_shared(odc::asio_service::Get()->make_strand()))
	{
		std::string content, chunkname;
		if(def.isMember("File"))
		{
			std::ifstream file(def["File"].asString(), std::ios::binary);
			if(!file)
				throw odc::TranslationError(Name+": Failed to open Lua file '"+def["File"].asString()+"'");
			std::stringstream ss;
			ss << file.rdbuf();
			content = ss.str();
			chunkname = "@"+def["File"].asString();
		}
		else if(def.isMember("Code"))
		{
			content = def["Code"].asString();
			chunkname = "=inline Lua";
		}
		else
			throw odc::TranslationError(Name+": A Lua codec needs Code or a File");
		if(def.isMember("Variants") && def["Variants"].isArray())
			for(const auto& v : def["Variants"])
				Variants.insert(v.asString());

		L = luaL_newstate();
		if(!L)
			throw odc::TranslationError(Name+": Failed to create Lua state");
		try
		{
			lua_newtable(L);
			lua_pushstring(L,Name.c_str());
			lua_setfield(L,-2,"Name");
			lua_setglobal(L,"odc");

			luaL_openlibs(L);
			ExportWrappersToLua(L,pStrand,handler_tracker,Name,Config.LogName,false);
			//override the default wrapper config
			ExportTranslationWrappers(L,&Config);
			ExportEmit();

			if(luaL_loadbufferx(L, content.data(), content.size(), chunkname.c_str(), nullptr) != LUA_OK
			   || lua_pcall(L,0,0,0) != LUA_OK)
			{
				std::string err = lua_tostring(L,-1) ? lua_tostring(L,-1) : "unknown error";
				throw odc::TranslationError(Name+": Failed to load Lua code: "+err);
			}
		}
		catch(...)
		{
			lua_close(L);
			throw;
		}
	}
	~LuaTranslator() override
	{
		closed = true;
		//Wait for outstanding handlers (timers that the script set), as the LuaPort does
		std::weak_ptr<void> tracker = handler_tracker;
		handler_tracker.reset();
		auto ios = odc::asio_service::Get();
		while(!tracker.expired() && !ios->stopped())
			if(!ios->poll_one()) std::this_thread::yield();

		std::scoped_lock lck(key_mtx);
		lua_close(L);
	}

	void RequireFunction(const std::string& func_name)
	{
		std::scoped_lock lck(key_mtx);
		lua_getglobal(L,func_name.c_str());
		bool is_func = lua_isfunction(L,-1);
		lua_pop(L,1);
		if(!is_func)
			throw odc::TranslationError(Name+": Lua code doesn't have a '"+func_name+"' function.");
	}

	void SetOutput(odc::MessageSink sink, odc::ErrorSink error) override
	{
		MsgSink = std::move(sink);
		Err = std::move(error);
	}
	void SetOutput(odc::EventSink sink, odc::ErrorSink error) override
	{
		EvSink = std::move(sink);
		Err = std::move(error);
	}
	void Shutdown() override { closed = true; }
	std::set<std::string> VariantNames() const override { return Variants; }

	/*********************** serialiser ***********************/

	void Feed(const odc::SerialiseContext& context, odc::DoneCallback done = nullptr) override
	{
		Post([context,done](LuaTranslator& self){ self.DoSerialise(context,done); },done);
	}

	void FeedBatch(const std::vector<odc::SerialiseContext>& items, const odc::DynamicFields&, const std::string& variant, odc::DoneCallback done = nullptr) override
	{
		//a script is given the events one at a time (it can batch them itself)
		Post([items,variant,done](LuaTranslator& self)
			{
				for(auto ctx : items)
				{
					ctx.Variant = variant;
					self.DoSerialise(ctx,nullptr);
				}
				if(done)
					done(true);
			},done);
	}

	//a key has to be made now, so this uses the Lua state on the calling thread (a key script has no other use of it)
	std::vector<uint8_t> SerialiseNow(const odc::SerialiseContext& context) const override
	{
		std::scoped_lock lck(key_mtx);
		StackGuard guard(L);
		lua_getglobal(L,"key");
		PushEventInfo(L,context.Event);
		lua_pushlstring(L,context.SenderName.data(),context.SenderName.size());
		PushExtraFields(context);
		if(lua_pcall(L,3,1,0) != LUA_OK)
			throw odc::TranslationError(Name+": Lua key() error: "+ErrString());
		if(!lua_isstring(L,-1))
			throw odc::TranslationError(Name+": Lua key() didn't return a string");
		size_t len;
		auto str = lua_tolstring(L,-1,&len);
		return std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(str),reinterpret_cast<const uint8_t*>(str)+len);
	}

	void Flush() override
	{
		Post([](LuaTranslator& self)
			{
				StackGuard guard(self.L);
				lua_getglobal(self.L,"flush");
				if(!lua_isfunction(self.L,-1))
					return;
				if(lua_pcall(self.L,0,0,0) != LUA_OK)
					self.Error("Lua flush() error: "+self.ErrString());
			},nullptr);
	}

	//Flushes, then done is called when everything that was fed before is processed (inputs are in order on the strand)
	void Drain(odc::DoneCallback done) override
	{
		Flush();
		Post([done](LuaTranslator&)
			{
				if(done)
					done(true);
			},done);
	}

	/*********************** deserialiser ***********************/

	void Feed(const uint8_t* data, size_t size, const odc::KeyContext& key, const std::string& variant = {}, odc::DoneCallback done = nullptr) override
	{
		//everything that's kept is copied: the caller's buffers are only good for the call
		std::string payload(reinterpret_cast<const char*>(data),size);
		std::optional<std::string> key_bytes;
		if(key.Key)
			key_bytes = std::string(reinterpret_cast<const char*>(key.Key),key.KeySize);
		auto hint = key.Hint;
		Post([payload,key_bytes,hint,variant,done](LuaTranslator& self){ self.DoDeserialise(payload,key_bytes,hint,variant,done); },done);
	}

private:
	/*********************** on the strand ***********************/

	template <typename F>
	void Post(F&& func, const odc::DoneCallback& done)
	{
		auto weak_self = weak_from_this();
		pStrand->post([weak_self,func,done]()
			{
				auto self = weak_self.lock();
				if(!self || self->closed)
				{
					if(done)
						done(false);
					return;
				}
				func(*self);
				//The translator can't be destroyed on its own strand: it waits for handlers that run there
				odc::asio_service::Get()->post([self](){});
			});
	}

	void Error(const std::string& msg) const
	{
		if(closed)
			return;
		if(Err)
			Err(Name+": "+msg);
		else
			Log.Error("{}: {}",Name,msg);
	}

	void PushExtraFields(const odc::SerialiseContext& context) const
	{
		lua_createtable(L,0,context.PointFields ? context.PointFields->size() : 0);
		if(context.PointFields)
			for(const auto& [k,v] : *context.PointFields)
			{
				PushValue(L,v);
				lua_setfield(L,-2,k.c_str());
			}
	}

	void DoSerialise(const odc::SerialiseContext& ctx, const odc::DoneCallback& done)
	{
		StackGuard guard(L);
		Current = &ctx;
		lua_getglobal(L,"serialise");
		PushEventInfo(L,ctx.Event);
		lua_pushlstring(L,ctx.SenderName.data(),ctx.SenderName.size());
		PushExtraFields(ctx);
		lua_createtable(L,0,ctx.Dynamic.size());
		for(const auto& [k,v] : ctx.Dynamic)
		{
			PushValue(L,v);
			lua_setfield(L,-2,k.c_str());
		}
		lua_pushlstring(L,ctx.Variant.data(),ctx.Variant.size());

		const bool ok = lua_pcall(L,5,1,0) == LUA_OK;
		Current = nullptr;
		bool result_ok = ok;
		if(!ok)
			Error("Lua serialise() error: "+ErrString());
		else if(!lua_isnil(L,-1))
		{
			//nil is 'no message (yet)'
			if(!lua_isstring(L,-1))
			{
				Error("Lua serialise() didn't return a string or nil");
				result_ok = false;
			}
			else
			{
				size_t len;
				auto str = lua_tolstring(L,-1,&len);
				EmitMessage(ctx.MessageRoute,ctx.Cookie,std::nullopt,std::string(str,len),ctx.Variant);
			}
		}
		if(done)
			done(result_ok);
	}

	void EmitMessage(const std::shared_ptr<const odc::Route>& route, const std::shared_ptr<void>& cookie, std::optional<std::vector<uint8_t>> key, const std::string& payload, const std::string& variant) const
	{
		if(closed || !MsgSink)
			return;
		MsgSink(odc::MessageOut{route,cookie,std::move(key),std::vector<uint8_t>(payload.begin(),payload.end()),variant});
	}

	void DoDeserialise(const std::string& payload, const std::optional<std::string>& key, const std::optional<odc::PointIdentity>& hint, const std::string& variant, const odc::DoneCallback& done)
	{
		StackGuard guard(L);
		lua_getglobal(L,"deserialise");
		lua_pushlstring(L,payload.data(),payload.size());
		if(key)
			lua_pushlstring(L,key->data(),key->size());
		else
			lua_pushnil(L);
		if(hint)
		{
			lua_createtable(L,0,3);
			lua_pushinteger(L,static_cast<lua_Integer>(hint->Type));
			lua_setfield(L,-2,"EventType");
			lua_pushinteger(L,static_cast<lua_Integer>(hint->Index));
			lua_setfield(L,-2,"Index");
			if(hint->SourcePort)
			{
				lua_pushstring(L,hint->SourcePort->c_str());
				lua_setfield(L,-2,"SourcePort");
			}
		}
		else
			lua_pushnil(L);
		lua_pushlstring(L,variant.data(),variant.size());

		if(lua_pcall(L,4,1,0) != LUA_OK)
		{
			Error("Lua deserialise() error: "+ErrString());
			if(done)
				done(false);
			return;
		}
		bool ok = true;
		if(!lua_isnil(L,-1))
		{
			odc::EventsOut out;
			ok = EventsFromTop(out,hint);
			if(ok && !out.Items.empty() && EvSink && !closed)
				EvSink(std::move(out));
		}
		//nil is 'nothing (yet)': the script can emit later
		if(done)
			done(ok);
	}

	//the value at the top of the stack is an event, or a list of events (a table without an EventType)
	bool EventsFromTop(odc::EventsOut& out, const std::optional<odc::PointIdentity>& hint) const
	{
		if(lua_istable(L,-1))
		{
			lua_getfield(L,-1,"EventType");
			const bool is_list = lua_isnil(L,-1) && lua_rawlen(L,-2) > 0;
			lua_pop(L,1);
			if(is_list)
				return EventListFromTop(out,hint);
		}

		auto event = EventInfoFromLua(L,Name,Config.LogName,-1);
		if(!event)
		{
			Error("Lua deserialise() didn't return a valid event");
			return false;
		}
		if(hint)
		{
			if(event->GetEventType() != hint->Type)
			{
				Error("Lua deserialise() returned EventType "+odc::ToString(event->GetEventType())+", but the key says "+odc::ToString(hint->Type)+". Dropping.");
				return false;
			}
			if(event->GetIndex() != hint->Index)
			{
				Log.Warn("{}: Lua deserialise() returned Index {}, but the key says {}. Using the key's.",Name,event->GetIndex(),hint->Index);
				event->SetIndex(hint->Index);
			}
			if(hint->SourcePort)
			{
				if(event->GetSourcePort() != *hint->SourcePort && !event->GetSourcePort().empty())
					Log.Warn("{}: Lua deserialise() returned SourcePort '{}', but the key says '{}'. Using the key's.",Name,event->GetSourcePort(),*hint->SourcePort);
				event->SetSource(*hint->SourcePort);
			}
		}
		out.Items.push_back({event,{}});
		return true;
	}

	//the list is at the top of the stack. All of it converts, or none of it: a partial sequence of events would be misleading
	bool EventListFromTop(odc::EventsOut& out, const std::optional<odc::PointIdentity>& hint) const
	{
		if(hint)
			Log.Debug("{}: Lua deserialise() returned a list of events, so the key's point is ignored.",Name);

		const int list_idx = lua_gettop(L);
		const auto count = lua_rawlen(L,list_idx);
		out.Items.reserve(count);
		for(lua_Unsigned i = 1; i <= count; i++)
		{
			lua_rawgeti(L,list_idx,static_cast<lua_Integer>(i));
			auto event = EventInfoFromLua(L,Name,Config.LogName,list_idx+1);
			lua_settop(L,list_idx);
			if(!event)
			{
				Error("Lua returned a list of events, but item "+std::to_string(i)+" isn't a valid event. Dropping all "+std::to_string(count)+" items.");
				out.Items.clear();
				return false;
			}
			out.Items.push_back({event,{}});
		}
		return true;
	}

	/*********************** odc.emit and odc.emit_events ***********************/

	void ExportEmit()
	{
		lua_getglobal(L,"odc");
		lua_pushlightuserdata(L,this);
		lua_pushcclosure(L,[](lua_State* L)->int
			{
				auto self = static_cast<LuaTranslator*>(lua_touserdata(L,lua_upvalueindex(1)));
				if(self->Role == odc::TranslationRole::Key || !self->MsgSink)
					return luaL_error(L,"odc.emit() is only for scripts that serialise");
				size_t len;
				const char* payload = luaL_checklstring(L,1,&len);
				std::optional<std::vector<uint8_t>> key;
				if(lua_isstring(L,2))
				{
					size_t klen;
					auto k = lua_tolstring(L,2,&klen);
					key = std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(k),reinterpret_cast<const uint8_t*>(k)+klen);
				}
				//from within serialise(), the message is for that event. Otherwise it goes to the default channel.
				if(self->Current)
					self->EmitMessage(self->Current->MessageRoute,self->Current->Cookie,std::move(key),std::string(payload,len),self->Current->Variant);
				else
					self->EmitMessage(nullptr,nullptr,std::move(key),std::string(payload,len),"");
				return 0;
			},1);
		lua_setfield(L,-2,"emit");

		lua_pushlightuserdata(L,this);
		lua_pushcclosure(L,[](lua_State* L)->int
			{
				auto self = static_cast<LuaTranslator*>(lua_touserdata(L,lua_upvalueindex(1)));
				if(!self->EvSink)
					return luaL_error(L,"odc.emit_events() is only for scripts that deserialise");
				odc::EventsOut out;
				lua_settop(L,2);
				lua_pushvalue(L,1);
				std::string err;
				bool ok;
				{
					ok = self->EventsFromTop(out,std::nullopt);
				}
				if(!ok)
					return luaL_error(L,"odc.emit_events() needs an event or a list of events");
				if(lua_istable(L,2))
				{
					lua_pushnil(L);
					while(lua_next(L,2) != 0)
					{
						if(lua_type(L,-2) == LUA_TSTRING)
							out.Envelope.emplace_back(lua_tostring(L,-2),ValueFromLua(L,-1));
						lua_pop(L,1);
					}
				}
				if(!self->closed && !out.Items.empty())
					self->EvSink(std::move(out));
				return 0;
			},1);
		lua_setfield(L,-2,"emit_events");
		lua_pop(L,1);
	}

	//restore the Lua stack size at the end of a call
	struct StackGuard
	{
		explicit StackGuard(lua_State* L): L(L), top(lua_gettop(L)) {}
		~StackGuard(){ lua_settop(L,top); }
		lua_State* L;
		int top;
	};
	std::string ErrString() const
	{
		auto err = lua_tostring(L,-1);
		return err ? err : "unknown error";
	}

	const odc::TranslationConfig Config;
	const odc::TranslationRole Role;
	const std::string Name;
	odc::LogHelpers Log;
	std::set<std::string> Variants;
	Lua::DynamicSymbols lua_syms; //in case lua modules need to resolve symbols
	std::shared_ptr<void> handler_tracker = odc::make_shared(char {});
	std::shared_ptr<odc::strand_t> pStrand;
	//the Lua state is only used on the strand, except by a key script (which only makes keys) and when it's destroyed
	mutable std::mutex key_mtx;
	lua_State* L = nullptr;
	std::atomic_bool closed {false};
	odc::MessageSink MsgSink;
	odc::EventSink EvSink;
	odc::ErrorSink Err;
	//the input that serialise() is being called for, on the strand
	const odc::SerialiseContext* Current = nullptr;
};

}

extern "C" void RegisterLuaTranslation()
{
	odc::TranslationFactory::Register("Lua",
		[](const Json::Value& def, const odc::CodecEnv& env)->std::shared_ptr<odc::ISerialiser>
		{
			auto pTranslator = std::make_shared<LuaTranslator>(def,env);
			pTranslator->RequireFunction(env.Role == odc::TranslationRole::Key ? "key" : "serialise");
			return pTranslator;
		},
		[](const Json::Value& def, const odc::CodecEnv& env)->std::shared_ptr<odc::IDeserialiser>
		{
			auto pTranslator = std::make_shared<LuaTranslator>(def,env);
			pTranslator->RequireFunction("deserialise");
			return pTranslator;
		});
}
