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

#include "LuaCodecs.h"
#include <Lua/Wrappers.h>
#include <Lua/DynamicSymbols.h>
#include "TranslationWrappers.h"
#include "LuaHelpers.h"
#include <opendatacon/Translation.h>
#include <opendatacon/asio.h>
#include <atomic>
#include <fstream>
#include <thread>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{

//What a script defines (see LuaCodecs.h): the functions are named after the methods of ISerialiser and IDeserialiser.
//	A codec that has both is one object, so it has one Lua state: it's given the events that a consumer is fed, as well as the messages.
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
			//the codec's parameters (what makes this instance different from another of the same script)
			lua_createtable(L,0,static_cast<int>(env.Params.size()));
			for(const auto& [pname,v] : env.Params)
			{
				PushFieldValue(L,v);
				lua_setfield(L,-2,pname.c_str());
			}
			lua_setfield(L,-2,"params");
			lua_setglobal(L,"odc");

			luaL_openlibs(L);
			ExportWrappersToLua(L,pStrand,handler_tracker,Name,Config.LogName,false);
			//override the default wrapper config
			ExportTranslationWrappers(L,&Config);
			ExportEmit();
			//a key script is called from any thread, under key_mtx (not on the strand), so nothing in it can call back on the strand
			if(Role == odc::TranslationRole::Key)
				for(const char* name : {"msTimerCallback","msCoroutineLoop","Translation"})
				{
					lua_getglobal(L,"odc");
					lua_pushnil(L);
					lua_setfield(L,-2,name);
					lua_pop(L,1);
				}

			if(luaL_loadbufferx(L, content.data(), content.size(), chunkname.c_str(), nullptr) != LUA_OK
			   || lua_pcall(L,0,0,0) != LUA_OK)
			{
				std::string err = lua_tostring(L,-1) ? lua_tostring(L,-1) : "unknown error";
				throw odc::TranslationError(Name+": Failed to load Lua code: "+err);
			}
			//what the script has. A function that takes the done argument is the one that says when the input is done.
			HasSerialise = IsFunction("serialise");
			HasSerialiseBatch = IsFunction("serialise_batch");
			HasDeserialise = IsFunction("deserialise");
			HasKey = IsFunction("serialise_key");
			OwnsDone["serialise"] = TakesDone("serialise",2);
			OwnsDone["serialise_batch"] = TakesDone("serialise_batch",4);
			OwnsDone["deserialise"] = TakesDone("deserialise",4);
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

	//Throws if the script can't be used for what the codec is for
	void RequireSerialiser()
	{
		if(Role == odc::TranslationRole::Key)
		{
			if(!HasKey)
				throw odc::TranslationError(Name+": Lua code doesn't have a 'serialise_key' function.");
		}
		else if(!HasSerialise && !HasSerialiseBatch)
			throw odc::TranslationError(Name+": Lua code doesn't have a 'serialise' or 'serialise_batch' function.");
	}
	void RequireDeserialiser()
	{
		if(!HasDeserialise)
			throw odc::TranslationError(Name+": Lua code doesn't have a 'deserialise' function.");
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

	//A script that has both is one codec
	std::shared_ptr<odc::IDeserialiser> AsDeserialiser() override
	{
		if(Role == odc::TranslationRole::Key || !HasDeserialise)
			return nullptr;
		return std::static_pointer_cast<odc::IDeserialiser>(shared_from_this());
	}
	std::shared_ptr<odc::ISerialiser> AsSerialiser() override
	{
		if(Role == odc::TranslationRole::Key || !(HasSerialise || HasSerialiseBatch))
			return nullptr;
		return std::static_pointer_cast<odc::ISerialiser>(shared_from_this());
	}

	/*********************** serialiser ***********************/

	void Feed(const odc::SerialiseContext& context, odc::DoneCallback done = nullptr) override
	{
		Post([context,done](LuaTranslator& self){ self.DoSerialise(context,done); },done);
	}

	void FeedBatch(const std::vector<odc::SerialiseContext>& items, const odc::DynamicFields& envelope, const std::string& variant, odc::DoneCallback done = nullptr) override
	{
		Post([items,envelope,variant,done](LuaTranslator& self){ self.DoSerialiseBatch(items,envelope,variant,done); },done);
	}

	//a key has to be made now, so this uses the Lua state on the calling thread (a key script has no other use of it)
	std::vector<uint8_t> SerialiseNow(const odc::SerialiseContext& context) const override
	{
		std::scoped_lock lck(key_mtx);
		StackGuard guard(L);
		lua_getglobal(L,"serialise_key");
		PushContext(context);
		if(PCallTraceback(L,1,1) != LUA_OK)
			throw odc::TranslationError(Name+": Lua serialise_key() error: "+ErrString());
		if(!lua_isstring(L,-1))
			throw odc::TranslationError(Name+": Lua serialise_key() didn't return a string");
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
				self.EmitFailed.reset();
				if(PCallTraceback(self.L,0,0) != LUA_OK)
					self.Error("Lua flush() error: "+self.ErrString());
				else if(self.EmitFailed)
					self.Error("Lua flush(): "+*self.EmitFailed);
			},nullptr);
	}

	//Flushes, then done is called when everything that was fed before has been given to the script (inputs are in order on the strand).
	//	It doesn't wait for the inputs that the script hasn't called done for: flush() is where a script finishes or drops what it's waiting for.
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
		auto cookie = key.Cookie;
		Post([payload,key_bytes,hint,variant,cookie,done](LuaTranslator& self){ self.DoDeserialise(payload,key_bytes,hint,variant,cookie,done); },done);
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

	bool IsFunction(const char* name) const
	{
		lua_getglobal(L,name);
		const bool is_function = lua_isfunction(L,-1);
		lua_pop(L,1);
		return is_function;
	}

	//Whether the function has a parameter at that position (or is variadic): it's the one that calls done. Otherwise it's done when it returns.
	bool TakesDone(const char* name, int position) const
	{
		lua_getglobal(L,name);
		if(!lua_isfunction(L,-1))
		{
			lua_pop(L,1);
			return false;
		}
		lua_Debug info;
		lua_getinfo(L,">u",&info);
		return info.isvararg || info.nparams >= position;
	}

	void PushDynamic(const odc::DynamicFields& dynamic) const
	{
		lua_createtable(L,0,static_cast<int>(dynamic.size()));
		for(const auto& [k,v] : dynamic)
		{
			PushFieldValue(L,v);
			lua_setfield(L,-2,k.c_str());
		}
	}

	void PushExtraFields(const odc::SerialiseContext& context) const
	{
		lua_createtable(L,0,context.PointFields ? static_cast<int>(context.PointFields->size()) : 0);
		if(context.PointFields)
			for(const auto& [k,v] : *context.PointFields)
			{
				PushFieldValue(L,v);
				lua_setfield(L,-2,k.c_str());
			}
	}

	//{ event =, sender =, point_fields =, dynamic =, variant = }
	void PushContext(const odc::SerialiseContext& ctx) const
	{
		lua_createtable(L,0,5);
		PushEventInfo(L,ctx.Event);
		lua_setfield(L,-2,"event");
		lua_pushlstring(L,ctx.SenderName.data(),ctx.SenderName.size());
		lua_setfield(L,-2,"sender");
		PushExtraFields(ctx);
		lua_setfield(L,-2,"point_fields");
		PushDynamic(ctx.Dynamic);
		lua_setfield(L,-2,"dynamic");
		lua_pushlstring(L,ctx.Variant.data(),ctx.Variant.size());
		lua_setfield(L,-2,"variant");
	}

	//The function and its nargs arguments are on the stack. The script says that it's done, by calling the done function that it's given as the last argument,
	//	or if it doesn't take one, it's done when it returns. An error is done(false).
	void Invoke(const char* name, int nargs, const odc::DoneCallback& done)
	{
		const bool owns = OwnsDone[name];
		uint64_t id = 0;
		if(owns)
		{
			id = PushDone(done);
			++nargs;
		}
		EmitFailed.reset();
		bool ok = PCallTraceback(L,nargs,0) == LUA_OK;
		if(!ok)
			Error(std::string("Lua ")+name+"() error: "+ErrString());
		else if(EmitFailed)
		{
			//a bad odc.emit_message()/odc.emit_events() argument: the script ran to completion (a Lua error here would jump out through
			//	the emit closures' C++ scopes, which MSVC doesn't allow), but it's an error for this call like any other
			Error(std::string("Lua ")+name+"(): "+*EmitFailed);
			ok = false;
		}
		if(!owns)
		{
			if(done)
				done(ok);
		}
		else if(!ok)
			CallDone(id,false);
	}

	//the done function that a script is given: done(ok), and ok is true if it's left out
	uint64_t PushDone(const odc::DoneCallback& done)
	{
		const auto id = ++LastDoneId;
		PendingDone[id] = done;
		lua_pushlightuserdata(L,this);
		lua_pushinteger(L,static_cast<lua_Integer>(id));
		lua_pushcclosure(L,[](lua_State* L)->int
			{
				auto self = static_cast<LuaTranslator*>(lua_touserdata(L,lua_upvalueindex(1)));
				const auto id = static_cast<uint64_t>(lua_tointeger(L,lua_upvalueindex(2)));
				const bool ok = lua_isnoneornil(L,1) || lua_toboolean(L,1);
				if(!self->CallDone(id,ok))
					self->Error("Lua: done was called more than once for an input");
				return 0;
			},2);
		return id;
	}
	bool CallDone(uint64_t id, bool ok)
	{
		auto it = PendingDone.find(id);
		if(it == PendingDone.end())
			return false;
		auto done = std::move(it->second);
		PendingDone.erase(it);
		if(done)
			done(ok);
		return true;
	}

	void DoSerialise(const odc::SerialiseContext& ctx, const odc::DoneCallback& done)
	{
		if(!HasSerialise)
			return DoSerialiseBatch({ctx},{},ctx.Variant,done);
		StackGuard guard(L);
		Current = &ctx;
		lua_getglobal(L,"serialise");
		PushContext(ctx);
		Invoke("serialise",1,done);
		Current = nullptr;
	}

	void DoSerialiseBatch(const std::vector<odc::SerialiseContext>& items, const odc::DynamicFields& envelope, const std::string& variant, const odc::DoneCallback& done)
	{
		if(!HasSerialiseBatch)
		{
			//a script without serialise_batch is given the events one at a time, with the envelope's values as their dynamic values
			if(items.empty())
			{
				if(done)
					done(true);
				return;
			}
			auto remaining = std::make_shared<size_t>(items.size());
			auto all_ok = std::make_shared<bool>(true);
			for(auto ctx : items)
			{
				ctx.Variant = variant;
				ctx.Dynamic = envelope;
				DoSerialise(ctx,[remaining,all_ok,done](bool ok)
					{
						*all_ok = *all_ok && ok;
						if(--*remaining == 0 && done)
							done(*all_ok);
					});
			}
			return;
		}
		StackGuard guard(L);
		Current = items.empty() ? nullptr : &items.front();
		lua_getglobal(L,"serialise_batch");
		lua_createtable(L,static_cast<int>(items.size()),0);
		for(size_t i = 0; i < items.size(); ++i)
		{
			PushContext(items[i]);
			lua_rawseti(L,-2,static_cast<lua_Integer>(i+1));
		}
		PushDynamic(envelope);
		lua_pushlstring(L,variant.data(),variant.size());
		Invoke("serialise_batch",3,done);
		Current = nullptr;
	}

	void EmitMessage(const std::shared_ptr<const odc::Route>& route, const std::shared_ptr<void>& cookie, std::optional<std::vector<uint8_t>> key, const std::string& payload, const std::string& variant) const
	{
		if(closed || !MsgSink)
			return;
		MsgSink(odc::MessageOut{route,cookie,std::move(key),std::vector<uint8_t>(payload.begin(),payload.end()),variant});
	}

	void DoDeserialise(const std::string& payload, const std::optional<std::string>& key, const std::optional<odc::PointIdentity>& hint, const std::string& variant,
		const std::shared_ptr<void>& cookie, const odc::DoneCallback& done)
	{
		StackGuard guard(L);
		lua_getglobal(L,"deserialise");
		lua_pushlstring(L,payload.data(),payload.size());
		//key = { bytes =, hint = { EventType, Index, SourcePort } }
		lua_createtable(L,0,2);
		if(key)
		{
			lua_pushlstring(L,key->data(),key->size());
			lua_setfield(L,-2,"bytes");
		}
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
			lua_setfield(L,-2,"hint");
		}
		lua_pushlstring(L,variant.data(),variant.size());

		CurrentCookie = cookie;
		CurrentHint = hint;
		Invoke("deserialise",3,done);
		CurrentCookie = nullptr;
		CurrentHint.reset();
	}

	//Applies what the key says to an event that a script emits while it's deserialising the message of that key. False if the event isn't what the key says.
	bool ApplyHint(odc::EventInfo& event) const
	{
		if(!CurrentHint)
			return true;
		const auto& hint = *CurrentHint;
		if(event.GetEventType() != hint.Type)
		{
			Error("Lua emitted EventType "+odc::ToString(event.GetEventType())+", but the key says "+odc::ToString(hint.Type)+". Dropping.");
			return false;
		}
		if(event.GetIndex() != hint.Index)
		{
			Log.Warn("{}: Lua emitted Index {}, but the key says {}. Using the key's.",Name,event.GetIndex(),hint.Index);
			event.SetIndex(hint.Index);
		}
		if(hint.SourcePort)
		{
			if(event.GetSourcePort() != *hint.SourcePort && !event.GetSourcePort().empty())
				Log.Warn("{}: Lua emitted SourcePort '{}', but the key says '{}'. Using the key's.",Name,event.GetSourcePort(),*hint.SourcePort);
			event.SetSource(*hint.SourcePort);
		}
		return true;
	}

	//The function that's at the top of the stack is called with the status, on the strand, when the event has been published
	std::function<void (odc::CommandStatus)> MakeOnStatus()
	{
		const int ref = luaL_ref(L,LUA_REGISTRYINDEX);
		auto called = std::make_shared<std::atomic<bool>>(false);
		return [weak_self = weak_from_this(),ref,called](odc::CommandStatus status)
			 {
				 //(only once)
				 if(called->exchange(true))
					 return;
				 auto self = weak_self.lock();
				 if(!self)
					 return;
				 self->Post([ref,status](LuaTranslator& t)
					 {
						 StackGuard guard(t.L);
						 lua_rawgeti(t.L,LUA_REGISTRYINDEX,ref);
						 luaL_unref(t.L,LUA_REGISTRYINDEX,ref);
						 lua_pushinteger(t.L,static_cast<lua_Integer>(status));
						 t.EmitFailed.reset();
						 if(PCallTraceback(t.L,1,0) != LUA_OK)
							 t.Error("Lua on_status() error: "+t.ErrString());
						 else if(t.EmitFailed)
							 t.Error("Lua on_status(): "+*t.EmitFailed);
					 },nullptr);
			 };
	}

	/*********************** odc.emit_message and odc.emit_events ***********************/

	//Records a problem with an emit call, instead of raising a Lua error: a longjmp out of these closures would unwind through
	//	their C++ scopes, which MSVC doesn't allow (it fails fast). Invoke() turns a recorded error into done(false), as a Lua error would.
	void EmitError(std::string msg)
	{
		if(!EmitFailed)
			EmitFailed = std::move(msg);
	}

	void ExportEmit()
	{
		lua_getglobal(L,"odc");
		lua_pushlightuserdata(L,this);
		lua_pushcclosure(L,[](lua_State* L)->int
			{
				auto self = static_cast<LuaTranslator*>(lua_touserdata(L,lua_upvalueindex(1)));
				if(self->Role == odc::TranslationRole::Key || !self->MsgSink)
				{
					self->EmitError("odc.emit_message() is only for scripts that serialise");
					return 0;
				}
				if(lua_type(L,1) != LUA_TTABLE)
				{
					self->EmitError("odc.emit_message() needs a table");
					return 0;
				}
				lua_getfield(L,1,"payload");
				if(lua_type(L,-1) != LUA_TSTRING)
				{
					self->EmitError("odc.emit_message() needs a payload, a string");
					return 0;
				}
				lua_getfield(L,1,"key");
				lua_getfield(L,1,"variant");
				{
					size_t len;
					const char* payload = lua_tolstring(L,-3,&len);
					std::optional<std::vector<uint8_t>> key;
					if(lua_type(L,-2) == LUA_TSTRING)
					{
						size_t klen;
						auto k = lua_tolstring(L,-2,&klen);
						key = std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(k),reinterpret_cast<const uint8_t*>(k)+klen);
					}
					//from within serialise(), the message is for that event. Otherwise it goes to the default channel.
					std::string variant = self->Current ? self->Current->Variant : std::string();
					if(lua_type(L,-1) == LUA_TSTRING)
						variant = lua_tostring(L,-1);
					if(self->Current)
						self->EmitMessage(self->Current->MessageRoute,self->Current->Cookie,std::move(key),std::string(payload,len),variant);
					else
						self->EmitMessage(nullptr,nullptr,std::move(key),std::string(payload,len),variant);
				}
				return 0;
			},1);
		lua_setfield(L,-2,"emit_message");

		lua_pushlightuserdata(L,this);
		lua_pushcclosure(L,[](lua_State* L)->int
			{
				auto self = static_cast<LuaTranslator*>(lua_touserdata(L,lua_upvalueindex(1)));
				if(!self->EvSink)
				{
					self->EmitError("odc.emit_events() is only for scripts that deserialise");
					return 0;
				}
				if(lua_type(L,1) != LUA_TTABLE)
				{
					self->EmitError("odc.emit_events() needs a table");
					return 0;
				}
				const char* error = nullptr;
				{
					odc::EventsOut out;
					out.Cookie = self->CurrentCookie;
					const int base = lua_gettop(L);
					lua_getfield(L,1,"envelope");
					if(lua_istable(L,-1))
					{
						lua_pushnil(L);
						while(lua_next(L,-2) != 0)
						{
							if(lua_type(L,-2) == LUA_TSTRING)
								out.Envelope.emplace_back(lua_tostring(L,-2),FieldValueFromLua(L,-1));
							lua_pop(L,1);
						}
					}
					else if(!lua_isnil(L,-1))
						error = "odc.emit_events() needs an envelope that's a table of values";
					lua_settop(L,base);
					lua_getfield(L,1,"items");
					if(!error && lua_istable(L,-1))
					{
						const int items_idx = lua_gettop(L);
						const auto count = lua_rawlen(L,items_idx);
						for(lua_Unsigned i = 1; i <= count && !error; ++i)
						{
							lua_rawgeti(L,items_idx,static_cast<lua_Integer>(i));
							const int item_idx = lua_gettop(L);
							if(!lua_istable(L,item_idx))
							{
								error = "odc.emit_events() needs each of the items to be a table with an event";
								break;
							}
							lua_getfield(L,item_idx,"event");
							auto event = EventInfoFromLua(L,self->Name,self->Config.LogName,lua_gettop(L));
							lua_settop(L,item_idx);
							if(!event)
							{
								error = "odc.emit_events() needs each of the items to have an event that's valid";
								break;
							}
							if(count == 1 && !self->ApplyHint(*event))
							{
								error = "odc.emit_events() has an event that isn't what the key says";
								break;
							}
							odc::EventsOut::Item item;
							item.Event = event;
							lua_getfield(L,item_idx,"dynamic");
							if(lua_istable(L,-1))
							{
								lua_pushnil(L);
								while(lua_next(L,-2) != 0)
								{
									if(lua_type(L,-2) == LUA_TSTRING)
										item.Dynamic.emplace_back(lua_tostring(L,-2),FieldValueFromLua(L,-1));
									lua_pop(L,1);
								}
							}
							lua_settop(L,item_idx);
							lua_getfield(L,item_idx,"on_status");
							if(lua_isfunction(L,-1))
								item.OnStatus = self->MakeOnStatus();
							lua_settop(L,item_idx - 1);
							out.Items.push_back(std::move(item));
						}
					}
					else if(!error && !lua_isnil(L,-1))
						error = "odc.emit_events() needs items that's a list of tables";
					lua_settop(L,base);
					if(!error && !self->closed && (!out.Items.empty() || !out.Envelope.empty()))
						self->EvSink(std::move(out));
				}
				if(error)
					self->EmitError(error);
				return 0;
			},1);
		lua_setfield(L,-2,"emit_events");
		lua_pop(L,1);
	}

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
	//set by the odc.emit_message()/odc.emit_events() closures instead of raising a Lua error: see Invoke()
	std::optional<std::string> EmitFailed;
	//what the script defines
	bool HasSerialise = false, HasSerialiseBatch = false, HasDeserialise = false, HasKey = false;
	std::map<std::string,bool> OwnsDone;
	//the inputs that a script has been given a done function for, and hasn't called it (strand only)
	uint64_t LastDoneId = 0;
	std::map<uint64_t,odc::DoneCallback> PendingDone;
	//the input that the script is being called for, on the strand
	const odc::SerialiseContext* Current = nullptr;
	std::shared_ptr<void> CurrentCookie;
	std::optional<odc::PointIdentity> CurrentHint;
};

}

void RegisterLuaCodec()
{
	//(a second LuaCodecs plugin, for more conversions, has nothing to add)
	if(odc::TranslationFactory::IsRegistered("Lua"))
		return;
	odc::TranslationFactory::Register("Lua",
		[](const Json::Value& def, const odc::CodecEnv& env)->std::shared_ptr<odc::ISerialiser>
		{
			auto pTranslator = std::make_shared<LuaTranslator>(def,env);
			pTranslator->RequireSerialiser();
			return pTranslator;
		},
		[](const Json::Value& def, const odc::CodecEnv& env)->std::shared_ptr<odc::IDeserialiser>
		{
			auto pTranslator = std::make_shared<LuaTranslator>(def,env);
			pTranslator->RequireDeserialiser();
			return pTranslator;
		});
}
