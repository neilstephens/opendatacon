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
 * TranslationEngine.cpp
 *
 *  Point mapping and config parsing extracted from KafkaPort
 *      Author: Neil Stephens
 */

#include <optional>
#include <opendatacon/TranslationEngine.h>
#include <opendatacon/Layout.h>
#include <cstdio>
#include <atomic>
#include <stdexcept>
#include <unordered_map>

namespace odc
{

/*********************************************************************/
/*  Config parsing                                                   */
/*********************************************************************/

void ParseTranslationSettings(const Json::Value& JSONRoot, TranslationSettings& settings)
{
	if(!JSONRoot.isObject()) return;

	if(JSONRoot.isMember("Codecs"))
	{
		if(!JSONRoot["Codecs"].isObject())
			throw TranslationError("Codecs has to be an object of codec definitions, by name");
		for(const auto& name : JSONRoot["Codecs"].getMemberNames())
		{
			if(name.rfind("builtin:", 0) == 0)
				throw TranslationError("The codec name '" + name + "' is reserved for built in codecs");
			if(!JSONRoot["Codecs"][name].isObject() || !JSONRoot["Codecs"][name].isMember("Type"))
				throw TranslationError("The codec '" + name + "' needs to be an object with a Type");
			//a definition replaces one of the same name from an earlier layer
			settings.Codecs[name] = JSONRoot["Codecs"][name];
		}
	}
	if(JSONRoot.isMember("DefaultPayloadCodec"))
		settings.DefaultPayloadCodec = JSONRoot["DefaultPayloadCodec"];
	if(JSONRoot.isMember("DefaultKeyCodec"))
		settings.DefaultKeyCodec = JSONRoot["DefaultKeyCodec"];

	if(JSONRoot.isMember("KeyClashDetection"))
	{
		if(JSONRoot["KeyClashDetection"].asString() == "STRICT")
			settings.ClashDetection = KeyClashDetection::Strict;
		else if(JSONRoot["KeyClashDetection"].asString() == "WARN")
			settings.ClashDetection = KeyClashDetection::Warn;
		else if(JSONRoot["KeyClashDetection"].asString() == "DYNAMIC")
			settings.ClashDetection = KeyClashDetection::Dynamic;
		else
			throw TranslationError("Unknown KeyClashDetection '" + JSONRoot["KeyClashDetection"].asString() + "': it can be STRICT, WARN or DYNAMIC");
	}
	if(JSONRoot.isMember("PointTranslationSource"))
	{
		if(JSONRoot["PointTranslationSource"].asString() == "SenderName")
			settings.PointTranslationSource = SourceLookupMethod::SenderName;
		else if(JSONRoot["PointTranslationSource"].asString() == "SourcePort")
			settings.PointTranslationSource = SourceLookupMethod::SourcePort;
		else if(JSONRoot["PointTranslationSource"].asString() == "None")
			settings.PointTranslationSource = SourceLookupMethod::None;
		else
			throw TranslationError("Unknown PointTranslationSource '" + JSONRoot["PointTranslationSource"].asString() + "': it can be SenderName, SourcePort or None");
	}
	if(JSONRoot.isMember("OctetStringFormat"))
	{
		auto fmt = JSONRoot["OctetStringFormat"].asString();
		if(fmt == "Hex")
			settings.Config.OctetStringFormat = DataToStringMethod::Hex;
		else if(fmt == "Raw")
			settings.Config.OctetStringFormat = DataToStringMethod::Raw;
		else if(fmt == "Base64")
			settings.Config.OctetStringFormat = DataToStringMethod::Base64;
		else
			throw TranslationError("Unknown OctetStringFormat '" + fmt + "': it can be Raw, Hex or Base64");
	}
	if(JSONRoot.isMember("DateTimeOptions"))
		settings.Config.DateTime = TranslationDateTimeOptions(JSONRoot["DateTimeOptions"], settings.Config.DateTime);
	if(JSONRoot.isMember("PublishSequenceGuarantee"))
		settings.Config.PublishSequenceGuarantee = JSONRoot["PublishSequenceGuarantee"].asBool();
	if(JSONRoot.isMember("RegexEscapeTemplates"))
		settings.Config.RegexEscapeTemplates = JSONRoot["RegexEscapeTemplates"].asBool();
	if(JSONRoot.isMember("OnRangeError"))
	{
		auto policy = JSONRoot["OnRangeError"].asString();
		if(policy == "Error") settings.Config.RangeErrorPolicy = OnRangeError::Error;
		else if(policy == "Clamp") settings.Config.RangeErrorPolicy = OnRangeError::Clamp;
		else if(policy == "Default") settings.Config.RangeErrorPolicy = OnRangeError::Default;
		else
			throw TranslationError("Unknown OnRangeError '" + policy + "': it can be Error, Clamp or Default");
	}
	if(JSONRoot.isMember("PointIdentities"))
	{
		settings.Config.PointIdentities.clear();
		for(const auto& list : JSONRoot["PointIdentities"])
		{
			std::vector<std::string> names;
			for(const auto& n : list)
				names.push_back(n.asString());
			settings.Config.PointIdentities.push_back(std::move(names));
		}
	}
}

void ParsePointTranslationMap(const Json::Value& JSON_PTM, PointTranslationMap& ptm, bool overriding, bool OverridesCreateNewPTMEntries, const std::string& LogName, const PointMemberHandler& handler)
{
	LogHelpers Log(LogName);
	for(auto EventTypeStr : JSON_PTM.getMemberNames())
	{
		auto eventType = EventTypeFromString(EventTypeStr);
		if(eventType == odc::EventType::AfterRange)
		{
			Log.Error("Unknown EventType '{}' in PointTranslationMap. Ignoring.", EventTypeStr);
			continue;
		}
		if(!JSON_PTM[EventTypeStr].isArray())
		{
			Log.Error("PointTranslationMap member '{}' should be an array. Ignoring.", EventTypeStr);
			continue;
		}
		for(auto& entry : JSON_PTM[EventTypeStr])
		{
			size_t start, stop, inc=1;
			if(entry.isMember("Index"))
				start = stop = entry["Index"].asUInt();
			else if(entry.isMember("Range") && entry["Range"].isMember("Start") && entry["Range"].isMember("Stop"))
			{
				start = entry["Range"]["Start"].asUInt();
				stop = entry["Range"]["Stop"].asUInt();
				if(entry["Range"].isMember("Increment"))
					inc = entry["Range"]["Increment"].asUInt();
				if(inc == 0)
				{
					Log.Error("A PointTranslationMap \"Range\" needs an \"Increment\" of at least 1: skipping '{}'", entry.toStyledString());
					continue;
				}
			}
			else
			{
				Log.Error("A PointTranslationMap entry needs an \"Index\" or a \"Range\" with a \"Start\" and a \"Stop\" : skipping '{}'", entry.toStyledString());
				continue;
			}
			//(counted, so the index can't wrap past the largest one)
			const size_t count = start > stop ? 0 : (stop - start) / inc + 1;
			for(size_t n = 0; n < count; ++n)
			{
				const size_t idx = start + n * inc;
				//Work out the TranslationID
				TranslationID tid; auto& [source,point_idx,evt_type] = tid;
				point_idx = idx; evt_type = eventType;
				if(entry.isMember("Source"))
					source = entry["Source"].asString();
				else
					source = "";

				bool existing_point = ptm.find(tid) != ptm.end();
				if(overriding && !existing_point && !OverridesCreateNewPTMEntries)
					continue;

				//Take a copy and update the existing entry, or create a new one
				PointTranslationEntry pte = existing_point ? std::move(ptm.at(tid)) : PointTranslationEntry();

				if(existing_point)
					pte.override = true;

				for(auto pte_member : entry.getMemberNames())
				{
					//Skip members that are already processed
					if(pte_member == "Index" || pte_member == "Range" || pte_member == "Source")
						continue;

					if(pte_member == "PayloadCodec")
						pte.PayloadCodec = entry[pte_member];
					else if(pte_member == "KeyCodec")
						pte.KeyCodec = entry[pte_member];
					else if(handler && handler(pte_member, entry, pte))
						continue;
					else
						pte.ExtraFields.insert_or_assign(pte_member, entry[pte_member].asString());
				}
				ptm[tid] = std::move(pte);
			}
		}
	}
}

/*********************************************************************/
/*  Engine                                                           */
/*********************************************************************/

namespace
{

std::string KeyToString(const std::string& key)
{
	std::string ret;
	for(unsigned char c : key)
	{
		if(c >= 0x20 && c < 0x7f)
			ret.push_back(c);
		else
		{
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\x%02X", c);
			ret += buf;
		}
	}
	return ret;
}

std::string TidToString(const TranslationID& tid)
{
	const auto& [source,index,type] = tid;
	return ToString(type)+"("+std::to_string(index)+")"+(source.empty() ? "" : " from '"+source+"'");
}

struct ReverseKey
{
	std::string Channel;
	std::string Key;
	bool operator==(const ReverseKey& o) const { return Channel == o.Channel && Key == o.Key; }
};
struct ReverseKeyHash
{
	size_t operator()(const ReverseKey& k) const
	{
		auto h1 = std::hash<std::string>()(k.Channel);
		auto h2 = std::hash<std::string>()(k.Key);
		constexpr size_t golden = static_cast<size_t>(0x9e3779b97f4a7c15ULL); //(2^64 over the golden ratio, as much of it as a size_t has)
		return h1 ^ (h2 + golden + (h1 << 6) + (h1 >> 2));
	}
};

Value ParamValue(const Json::Value& j, const std::string& name)
{
	if(j.isBool()) return j.asBool();
	if(j.isInt64()) return j.asInt64();
	if(j.isUInt64()) return j.asUInt64();
	if(j.isDouble()) return j.asDouble();
	if(j.isString()) return j.asString();
	throw TranslationError("The parameter '" + name + "' has to be a boolean, number or text");
}

}

struct TranslationEngine::Impl: public std::enable_shared_from_this<Impl>
{
	explicit Impl(const TranslationSettings& s): settings(s), Log(s.Config.LogName) {}

	struct ForwardPoint
	{
		std::string Channel;
		std::shared_ptr<ISerialiser> Serialiser;
		//The key's serialiser, used when the key has to be made for each event (a dynamic key, or a variant that the key codec has)
		std::shared_ptr<ISerialiser> KeySerialiser;
		std::set<std::string> KeyVariants;
		//Set when the key is static
		std::shared_ptr<const Route> StaticRoute;
		std::shared_ptr<const TypedPointFields> Fields;
		std::shared_ptr<const TypedPointFields> KeyFields;
	};
	struct ReverseTarget
	{
		std::shared_ptr<IDeserialiser> Deserialiser;
		std::optional<PointIdentity> Hint;
		//Set if the deserialiser has <POINT:name> fields that can identify the point
		std::shared_ptr<const PointResolver> Resolver;
	};
	//what a codec reference means
	struct Resolved
	{
		Json::Value Definition;
		CodecEnv Env;
		std::string CacheKey;
		bool Literal = false;
	};

	const TranslationSettings settings;
	LogHelpers Log;
	//The outputs can be set at any time, while a codec (a Lua timer, say) is emitting, so they're swapped as a whole and a copy is taken to call
	struct Outputs
	{
		MessageHandler OnMessage;
		EventHandler OnEvents;
		ErrorHandler OnError;
	};
	std::shared_ptr<const Outputs> GetOutputs() const { return std::atomic_load(&CurrentOutputs); }
	std::shared_ptr<const Outputs> CurrentOutputs;

	ForwardPoint DefaultPoint;
	std::map<TranslationID,ForwardPoint> Forward;
	std::unordered_map<ReverseKey,ReverseTarget,ReverseKeyHash> Reverse;
	std::shared_ptr<IDeserialiser> FallbackDeserialiser;
	std::shared_ptr<const PointResolver> FallbackResolver;
	std::set<std::string> ChannelSet;

	//caches, so that points with identical codecs share (de)serialisers
	std::map<std::string,std::shared_ptr<ISerialiser>> SerialiserCache;
	std::map<std::string,std::shared_ptr<IDeserialiser>> DeserialiserCache;
	//the deserialisers that are serialisers too, made for an engine that reads messages: they're given the events that the engine is fed
	std::vector<std::shared_ptr<ISerialiser>> Bidirectional;
	//what the (de)serialisers of each point are, for the variant queries
	std::map<TranslationID,std::pair<std::shared_ptr<ISerialiser>,std::shared_ptr<ISerialiser>>> PointSerialisers;
	std::shared_ptr<ISerialiser> DefaultKeySerialiserForVariants;
	//the point's extra fields, as a hint or resolved point has them
	std::map<TranslationID,std::shared_ptr<const ExtraPointFields>> PointExtra;

	/********************** codec references **************************/

	//Points that don't have a codec of their own share the port's, resolved once
	Resolved ResolveFor(const Json::Value& point_ref, TranslationRole role, const std::string& where) const
	{
		if(!point_ref.isNull())
			return Resolve(point_ref, role, where);
		auto& cached = role == TranslationRole::Key ? DefaultKeyResolved : DefaultPayloadResolved;
		if(!cached)
			cached = Resolve(role == TranslationRole::Key ? settings.DefaultKeyCodec : settings.DefaultPayloadCodec, role, where);
		return *cached;
	}
	mutable std::optional<Resolved> DefaultPayloadResolved;
	mutable std::optional<Resolved> DefaultKeyResolved;

	Resolved Resolve(const Json::Value& ref, TranslationRole role, const std::string& where) const
	{
		Resolved r;
		r.Env.Config = settings.Config;
		r.Env.Role = role;
		Json::Value ref_params;
		if(ref.isNull())
		{
			if(role == TranslationRole::Payload)
			{
				r.Definition = *BuiltInCodec("builtin:default-template");
				r.Env.Origin = "builtin:default-template";
			}
			else
			{
				r.Definition = Json::Value(Json::objectValue);
				r.Definition["Type"] = "Literal";
				r.Definition["Value"] = "";
				r.Env.Origin = "the default key";
			}
		}
		else
		{
			std::string name;
			if(ref.isString())
				name = ref.asString();
			else if(ref.isObject() && ref.isMember("Codec"))
			{
				name = ref["Codec"].asString();
				if(ref.isMember("Params"))
					ref_params = ref["Params"];
			}
			else if(ref.isObject() && ref.isMember("Type"))
			{
				r.Definition = ref;
				r.Env.Origin = where + " (inline)";
			}
			else
				throw TranslationError("A codec has to be given as a name, {\"Codec\" : name, \"Params\" : {...}}, or a definition with a Type (" + where + ")");
			if(!name.empty())
			{
				r.Env.Origin = name;
				if(auto builtin = BuiltInCodec(name))
					r.Definition = *builtin;
				else
				{
					auto it = settings.Codecs.find(name);
					if(it == settings.Codecs.end())
						throw TranslationError("There's no codec called '" + name + "' (" + where + ")");
					r.Definition = it->second;
				}
			}
		}
		r.Literal = r.Definition["Type"].asString() == "Literal";

		//the definition's defaults, then the reference's. A name that the port gives too is an error.
		std::map<std::string,std::string> described;
		auto add = [&](const Json::Value& params)
			     {
				     for(const auto& pname : params.getMemberNames())
				     {
					     if(settings.PortParams.count(pname))
						     throw TranslationError("The parameter '" + pname + "' is given by the config and by the port (" + where + ")");
					     r.Env.Params[pname] = ParamValue(params[pname], pname);
				     }
			     };
		if(r.Definition.isMember("Params") && r.Definition["Params"].isObject())
			add(r.Definition["Params"]);
		if(ref_params.isObject())
			add(ref_params);
		for(const auto& [pname, v] : settings.PortParams)
			r.Env.Params[pname] = v;
		for(const auto& [pname, v] : r.Env.Params)
			described[pname] = ValueToText(v, {});
		r.CacheKey = std::string(role == TranslationRole::Key ? "K" : "P") + r.Definition.toStyledString() + "|";
		for(const auto& [pname, text] : described)
			r.CacheKey += pname + "=" + text + ";";
		return r;
	}

	//A codec's output can hold the last reference to the engine, and a codec can't be destroyed from inside its own output (Lua waits for its handlers)
	static void LetGo(std::shared_ptr<Impl> self)
	{
		if(self.use_count() == 1)
			asio_service::Get()->post([self = std::move(self)](){});
	}

	void WireSerialiser(const std::shared_ptr<ISerialiser>& pSer)
	{
		auto weak = weak_from_this();
		pSer->SetOutput([weak](MessageOut&& m)
			{
				if(auto self = weak.lock())
				{
					self->EmitMessage(std::move(m));
					LetGo(std::move(self));
				}
			},
			[weak](const std::string& err)
			{
				if(auto self = weak.lock())
				{
					self->EmitError(err);
					LetGo(std::move(self));
				}
			});
	}

	void WireDeserialiser(const std::shared_ptr<IDeserialiser>& pDes)
	{
		auto weak = weak_from_this();
		pDes->SetOutput([weak](EventsOut&& e)
			{
				if(auto self = weak.lock())
				{
					if(auto out = self->GetOutputs(); out && out->OnEvents)
						out->OnEvents(std::move(e));
					LetGo(std::move(self));
				}
			},
			[weak](const std::string& err)
			{
				if(auto self = weak.lock())
				{
					self->EmitError(err);
					LetGo(std::move(self));
				}
			});
	}

	//A codec that is both (one object, so it has one state) is in both caches
	std::shared_ptr<ISerialiser> GetSerialiser(const Resolved& r)
	{
		auto it = SerialiserCache.find(r.CacheKey);
		if(it != SerialiserCache.end())
			return it->second;
		auto pSer = TranslationFactory::CreateSerialiser(r.Definition, r.Env);
		WireSerialiser(pSer);
		SerialiserCache[r.CacheKey] = pSer;
		if(auto pDes = pSer->AsDeserialiser())
		{
			WireDeserialiser(pDes);
			DeserialiserCache.emplace(r.CacheKey, pDes);
		}
		return pSer;
	}

	std::shared_ptr<IDeserialiser> GetDeserialiser(const Resolved& r)
	{
		auto it = DeserialiserCache.find(r.CacheKey);
		if(it != DeserialiserCache.end())
			return it->second;
		auto pDes = TranslationFactory::CreateDeserialiser(r.Definition, r.Env);
		WireDeserialiser(pDes);
		DeserialiserCache[r.CacheKey] = pDes;
		if(auto pSer = pDes->AsSerialiser())
		{
			WireSerialiser(pSer);
			SerialiserCache.emplace(r.CacheKey, pSer);
			Bidirectional.push_back(pSer);
		}
		return pDes;
	}

	/********************** outputs **************************/

	void EmitError(const std::string& err) const
	{
		if(auto out = GetOutputs(); out && out->OnError)
			out->OnError(err);
		else
			Log.Error("{}", err);
	}

	void EmitMessage(MessageOut&& m) const
	{
		//(a port that only reads messages has no use for what a codec that's both writes)
		if(auto out = GetOutputs(); !out || !out->OnMessage)
			return;
		Message msg;
		if(m.MessageRoute)
		{
			msg.Channel = m.MessageRoute->Channel;
			msg.Key = m.MessageRoute->Key;
		}
		else
		{
			//a translator that emits later: it goes to the default channel, with its own key or the default one
			msg.Channel = settings.DefaultChannel;
			if(!m.Key)
			{
				if(!DefaultPoint.StaticRoute)
				{
					EmitError("A message from a translator that emits later has no key, and the default key isn't static");
					return;
				}
				msg.Key = DefaultPoint.StaticRoute->Key;
			}
		}
		if(m.Key)
			msg.Key = std::move(*m.Key);
		msg.Value = std::move(m.Payload);
		msg.Variant = std::move(m.Variant);
		msg.Cookie = std::move(m.Cookie);
		if(auto out = GetOutputs(); out && out->OnMessage)
			out->OnMessage(std::move(msg));
	}

	/********************** forward **************************/

	//Checks that a key serialiser is static (unless dynamic keys are allowed). Returns whether it is.
	bool CheckKeySerialiser(const std::shared_ptr<ISerialiser>& pKeySer, const std::string& what) const
	{
		auto non_static = pKeySer->Analyse(settings.PointTranslationSource);
		if(non_static.empty())
			return true;
		if(settings.ClashDetection != KeyClashDetection::Dynamic)
			throw TranslationError("Key for "+what+" uses '"+non_static+"', which isn't static for a point. Only KeyClashDetection DYNAMIC allows non-static keys.");
		return false;
	}

	std::vector<uint8_t> ResolveKey(const std::shared_ptr<ISerialiser>& pKeySer, const TranslationID& tid, const std::shared_ptr<const TypedPointFields>& fields) const
	{
		const auto& [source,index,type] = tid;
		//(the default point's identity is only there for a literal key)
		auto event = std::make_shared<EventInfo>(type == EventType::BeforeRange ? EventType::Binary : type, index,
			settings.PointTranslationSource == SourceLookupMethod::SourcePort ? source : "", QualityFlags::ONLINE, 0);
		event->SetPayload(); //default payload, so a script can't trip over a missing one
		SerialiseContext ctx;
		ctx.Event = event;
		ctx.SenderName = settings.PointTranslationSource == SourceLookupMethod::SenderName ? source : "";
		ctx.PointFields = fields;
		return pKeySer->SerialiseNow(ctx);
	}

	//fill in the codecs and key parts of a ForwardPoint. Returns false if the key is dynamic.
	bool ResolvePoint(const TranslationID& tid, const PointTranslationEntry* pte, ForwardPoint& fp, bool& literal_key, bool need_payload)
	{
		static const ExtraPointFields no_extra;
		const auto& extra = pte ? pte->ExtraFields : no_extra;
		const auto what = pte ? TidToString(tid) : std::string("the default point");
		fp.Channel = pte && pte->Channel ? *pte->Channel : settings.DefaultChannel;

		if(need_payload)
		{
			auto payload = ResolveFor(pte ? pte->PayloadCodec : Json::Value::nullSingleton(), TranslationRole::Payload, what);
			fp.Serialiser = GetSerialiser(payload);
			fp.Fields = fp.Serialiser->TypePointFields(extra);
		}
		auto key = ResolveFor(pte ? pte->KeyCodec : Json::Value::nullSingleton(), TranslationRole::Key, what);
		literal_key = key.Literal;
		auto pKeySer = GetSerialiser(key);
		fp.KeyFields = pKeySer->TypePointFields(extra);
		//(a reverse build has no payload serialiser: keep the one a forward build found)
		auto& serialisers = PointSerialisers[tid];
		if(need_payload)
			serialisers.first = fp.Serialiser;
		serialisers.second = pKeySer;
		const bool is_static = CheckKeySerialiser(pKeySer, what);
		//the default point isn't a point (it has no identity), so its key is made for each event unless it's a literal
		fp.KeySerialiser = pKeySer;
		fp.KeyVariants = pKeySer->VariantNames();
		if(!is_static || (!pte && !key.Literal))
			return false;
		fp.StaticRoute = std::make_shared<const Route>(Route{fp.Channel, ResolveKey(pKeySer, tid, fp.KeyFields)});
		return true;
	}

	void BuildForward(const PointTranslationMap& ptm)
	{
		TranslationID default_tid{"", 0, EventType::BeforeRange};
		bool literal = false;
		ResolvePoint(default_tid, nullptr, DefaultPoint, literal, true);
		DefaultKeySerialiserForVariants = PointSerialisers[default_tid].second;

		for(const auto& [tid, pte] : ptm)
		{
			ForwardPoint fp;
			try
			{
				ResolvePoint(tid, &pte, fp, literal, true);
			}
			catch(const std::exception& e)
			{
				throw TranslationError("Failed to build translation for "+TidToString(tid)+": "+e.what());
			}
			Forward.emplace(tid, std::move(fp));
		}
	}

	/********************** reverse **************************/

	PointIdentity IdentityOf(const TranslationID& tid) const
	{
		const auto& [source,index,type] = tid;
		PointIdentity id;
		id.Type = type;
		id.Index = index;
		if(settings.PointTranslationSource == SourceLookupMethod::SourcePort)
			id.SourcePort = source;
		id.Fields = PointExtra.at(tid);
		return id;
	}

	//Index the points that share a deserialiser by the values of the extra fields that it captures (<POINT:name>)
	template <typename Points>
	std::shared_ptr<const PointResolver> BuildResolver(const ReverseKey& rk, const Points& points, const PointTranslationMap& ptm)
	{
		const auto& first_des = points.front().second;
		auto lists = first_des->PointIdentities();
		if(lists.empty())
			return nullptr;
		{
			std::string text;
			for(const auto& l : lists)
			{
				text += text.empty() ? "[" : ", [";
				for(size_t i = 0; i < l.size(); ++i)
					text += (i ? "," : "") + l[i];
				text += "]";
			}
			Log.Debug("A codec finds its points by: {}", text);
		}

		auto pResolver = std::make_shared<PointResolver>();
		pResolver->Lists = lists;
		pResolver->Indexes.resize(lists.size());
		for(const auto& [tid, pDes] : points)
		{
			if(pDes != first_des)
				continue; //it's a clash, and the first wins
			const auto& extra = ptm.at(tid).ExtraFields;
			for(size_t i = 0; i < lists.size(); ++i)
			{
				std::vector<std::string> values;
				for(const auto& name : lists[i])
				{
					auto it = extra.find(name);
					if(it == extra.end())
						break;
					values.push_back(it->second);
				}
				if(values.size() != lists[i].size())
					continue; //the point doesn't have all the fields, so can't be identified that way

				auto inserted = pResolver->Indexes[i].emplace(PointResolver::MakeKey(values), IdentityOf(tid));
				if(!inserted.second)
				{
					auto msg = "Channel '"+rk.Channel+"', key '"+KeyToString(rk.Key)+"': more than one point has the same <POINT:> field values: "
					           +TidToString(tid);
					if(settings.ClashDetection == KeyClashDetection::Strict)
						throw TranslationError(msg);
					if(settings.ClashDetection == KeyClashDetection::Warn)
						Log.Warn("{}. Using the first.", msg);
				}
			}
		}
		return pResolver;
	}

	void BuildReverse(const PointTranslationMap& ptm)
	{
		struct Group
		{
			std::vector<std::pair<TranslationID,std::shared_ptr<IDeserialiser>>> Points;
			bool Literal = false;
		};
		std::unordered_map<ReverseKey,Group,ReverseKeyHash> groups;
		std::vector<ReverseKey> order; //so the clash handling is deterministic

		for(const auto& [tid, pte] : ptm)
		{
			PointExtra[tid] = std::make_shared<const ExtraPointFields>(pte.ExtraFields);
			try
			{
				ForwardPoint fp;
				bool literal = false;
				if(!ResolvePoint(tid, &pte, fp, literal, false))
					continue; //dynamic keys can't be reverse looked-up
				auto payload = ResolveFor(pte.PayloadCodec, TranslationRole::Payload, TidToString(tid));
				auto pDes = GetDeserialiser(payload);
				ReverseKey rk{fp.Channel, std::string(fp.StaticRoute->Key.begin(), fp.StaticRoute->Key.end())};
				auto it = groups.find(rk);
				if(it == groups.end())
				{
					order.push_back(rk);
					it = groups.emplace(rk, Group()).first;
				}
				it->second.Literal = literal;
				it->second.Points.emplace_back(tid, std::move(pDes));
			}
			catch(const std::exception& e)
			{
				throw TranslationError("Failed to build translation for "+TidToString(tid)+": "+e.what());
			}
		}

		for(const auto& rk : order)
		{
			auto& group = groups.at(rk);
			auto& points = group.Points;
			const auto& [first_tid, first_des] = points.front();

			for(const auto& [tid, pDes] : points)
			{
				if(pDes == first_des)
					continue;
				auto msg = "Channel '"+rk.Channel+"', key '"+KeyToString(rk.Key)+"' is used by points with different deserialisers: "
				           +TidToString(first_tid)+" and "+TidToString(tid);
				if(settings.ClashDetection == KeyClashDetection::Strict)
					throw TranslationError(msg);
				if(settings.ClashDetection == KeyClashDetection::Warn)
					Log.Warn("{}. Using the first.", msg);
				break;
			}

			ReverseTarget target{first_des, std::nullopt, nullptr};
			//Only keys that were generated by a key serialiser can identify a point
			//	(a literal key never does, to preserve the behaviour that the payload identifies the point)
			if(points.size() == 1 && !group.Literal)
				target.Hint = IdentityOf(first_tid);
			target.Resolver = BuildResolver(rk, points, ptm);
			Reverse.emplace(rk, std::move(target));
		}

		if(settings.ClashDetection == KeyClashDetection::Dynamic)
		{
			FallbackDeserialiser = GetDeserialiser(ResolveFor(Json::Value(), TranslationRole::Payload, "the default point"));
			//a message that isn't for a known key finds its point by the <POINT:> fields that it has
			std::vector<std::pair<TranslationID,std::shared_ptr<IDeserialiser>>> defaults;
			for(const auto& [tid, pte] : ptm)
				if(pte.PayloadCodec.isNull())
					defaults.emplace_back(tid, FallbackDeserialiser);
			if(!defaults.empty())
				FallbackResolver = BuildResolver(ReverseKey{"", ""}, defaults, ptm);
		}
	}
};

TranslationEngine::TranslationEngine(std::shared_ptr<Impl> impl): pImpl(std::move(impl)) {}

std::unique_ptr<TranslationEngine> TranslationEngine::CreateFromConfig(const Json::Value& root, Direction direction)
{
	if(!root.isObject())
		throw TranslationError("The translation config has to be an object");
	TranslationSettings settings;
	ParseTranslationSettings(root, settings);
	if(root.isMember("DefaultChannel"))
		settings.DefaultChannel = root["DefaultChannel"].asString();

	PointTranslationMap ptm;
	if(root.isMember("PointTranslationMap"))
	{
		auto handler = [](const std::string& member, const Json::Value& entry, PointTranslationEntry& pte)
				   {
					   if(member != "Channel")
						   return false;
					   pte.Channel = entry["Channel"].asString();
					   return true;
				   };
		ParsePointTranslationMap(root["PointTranslationMap"], ptm, false, false, settings.Config.LogName, handler);
	}
	return Create(settings, ptm, direction);
}

TranslationEngine::~TranslationEngine()
{
	//no output after the engine's gone
	for(auto& [_, ser] : pImpl->SerialiserCache)
		ser->Shutdown();
	for(auto& [_, des] : pImpl->DeserialiserCache)
		des->Shutdown();
}

std::unique_ptr<TranslationEngine> TranslationEngine::Create(const TranslationSettings& settings, const PointTranslationMap& ptm, Direction direction)
{
	auto impl = std::make_shared<Impl>(settings);

	impl->ChannelSet.insert(settings.DefaultChannel);
	for(const auto& [tid, pte] : ptm)
		if(pte.Channel)
			impl->ChannelSet.insert(*pte.Channel);

	try
	{
		if(static_cast<uint8_t>(direction) & static_cast<uint8_t>(Direction::Forward))
			impl->BuildForward(ptm);
		if(static_cast<uint8_t>(direction) & static_cast<uint8_t>(Direction::Reverse))
		{
			impl->BuildReverse(ptm);
			//a codec that's named has to exist, even if no point uses it
			impl->Resolve(settings.DefaultPayloadCodec, TranslationRole::Payload, "the default payload codec");
		}
	}
	catch(...)
	{
		for(auto& [_, ser] : impl->SerialiserCache)
			ser->Shutdown();
		for(auto& [_, des] : impl->DeserialiserCache)
			des->Shutdown();
		throw;
	}

	return std::unique_ptr<TranslationEngine>(new TranslationEngine(std::move(impl)));
}

void TranslationEngine::SetOutputs(MessageHandler messages, EventHandler events, ErrorHandler errors)
{
	auto outputs = std::make_shared<Impl::Outputs>();
	outputs->OnMessage = std::move(messages);
	outputs->OnEvents = std::move(events);
	outputs->OnError = std::move(errors);
	std::atomic_store(&pImpl->CurrentOutputs, std::shared_ptr<const Impl::Outputs>(std::move(outputs)));
}

static TranslationID MakeTID(const TranslationSettings& settings, const std::shared_ptr<const EventInfo>& event, const std::string& SenderName)
{
	std::string Source = "";
	if(settings.PointTranslationSource == SourceLookupMethod::SenderName)
		Source = SenderName;
	else if(settings.PointTranslationSource == SourceLookupMethod::SourcePort)
		Source = event->GetSourcePort();
	return TranslationID(Source, event->GetIndex(), event->GetEventType());
}

bool TranslationEngine::AcceptsEvents() const
{
	return pImpl->DefaultPoint.Serialiser || !pImpl->Forward.empty() || !pImpl->Bidirectional.empty();
}

bool TranslationEngine::IsMapped(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName) const
{
	return pImpl->Forward.find(MakeTID(pImpl->settings, event, SenderName)) != pImpl->Forward.end();
}

void TranslationEngine::Feed(const std::shared_ptr<const EventInfo>& event, const std::string& SenderName, const DynamicFields& dynamic, const std::string& variant,
	std::shared_ptr<void> cookie, DoneCallback done)
{
	auto& impl = *pImpl;
	auto it = impl.Forward.find(MakeTID(impl.settings, event, SenderName));
	const auto& fp = it != impl.Forward.end() ? it->second : impl.DefaultPoint;
	if(!fp.Serialiser)
	{
		if(impl.Bidirectional.empty())
		{
			impl.EmitError("The engine was built to read messages only, so it can't write events");
			if(done)
				done(false);
			return;
		}
		//No serialiser for the point: the codecs that also deserialise are given the event, with no route (a message from them goes to the default channel, like one emitted later; a port with no message handler drops it)
		auto remaining = std::make_shared<std::atomic<size_t>>(impl.Bidirectional.size());
		auto all_ok = std::make_shared<std::atomic<bool>>(true);
		const auto extra = impl.PointExtra.find(MakeTID(impl.settings, event, SenderName));
		for(const auto& ser : impl.Bidirectional)
		{
			SerialiseContext ctx;
			ctx.Event = event;
			ctx.SenderName = SenderName;
			ctx.PointFields = ser->TypePointFields(extra != impl.PointExtra.end() ? *extra->second : ExtraPointFields());
			ctx.Dynamic = dynamic;
			ctx.Variant = variant;
			ctx.Cookie = cookie;
			ser->Feed(ctx, [remaining, all_ok, done](bool ok)
				{
					if(!ok)
						*all_ok = false;
					if(--*remaining == 0 && done)
						done(*all_ok);
				});
		}
		return;
	}

	SerialiseContext ctx;
	ctx.Event = event;
	ctx.SenderName = SenderName;
	ctx.PointFields = fp.Fields;
	ctx.Dynamic = dynamic;
	ctx.Variant = variant;
	ctx.Cookie = std::move(cookie);
	try
	{
		if(fp.StaticRoute && !(fp.KeySerialiser && fp.KeyVariants.count(variant)))
			ctx.MessageRoute = fp.StaticRoute;
		else
		{
			auto key_ctx = ctx;
			key_ctx.PointFields = fp.KeyFields;
			ctx.MessageRoute = std::make_shared<const Route>(Route{fp.Channel, fp.KeySerialiser->SerialiseNow(key_ctx)});
		}
	}
	catch(const std::exception& e)
	{
		impl.EmitError(e.what());
		if(done)
			done(false);
		return;
	}
	fp.Serialiser->Feed(ctx, std::move(done));
}

void TranslationEngine::FeedBatch(const std::vector<std::shared_ptr<const EventInfo>>& events, const std::string& SenderName, const DynamicFields& envelope,
	const std::string& variant, std::shared_ptr<void> cookie, DoneCallback done)
{
	auto& impl = *pImpl;
	if(events.empty())
	{
		if(done)
			done(true);
		return;
	}
	std::vector<SerialiseContext> contexts;
	const Impl::ForwardPoint* first = nullptr;
	for(const auto& event : events)
	{
		auto it = impl.Forward.find(MakeTID(impl.settings, event, SenderName));
		const auto& fp = it != impl.Forward.end() ? it->second : impl.DefaultPoint;
		if(!first)
			first = &fp;
		else if(fp.Serialiser != first->Serialiser)
		{
			impl.EmitError("The events of a batch have to use the same payload codec");
			if(done)
				done(false);
			return;
		}
		SerialiseContext ctx;
		ctx.Event = event;
		ctx.SenderName = SenderName;
		ctx.PointFields = fp.Fields;
		ctx.Variant = variant;
		contexts.push_back(std::move(ctx));
	}
	if(!first->Serialiser)
	{
		impl.EmitError("The engine was built to read messages only, so it can't write events");
		if(done)
			done(false);
		return;
	}
	try
	{
		std::shared_ptr<const Route> route = first->StaticRoute;
		if(!route || (first->KeySerialiser && first->KeyVariants.count(variant)))
		{
			auto key_ctx = contexts.front();
			key_ctx.PointFields = first->KeyFields;
			key_ctx.Dynamic = envelope;
			route = std::make_shared<const Route>(Route{first->Channel, first->KeySerialiser->SerialiseNow(key_ctx)});
		}
		for(auto& ctx : contexts)
		{
			ctx.MessageRoute = route;
			ctx.Cookie = cookie;
		}
	}
	catch(const std::exception& e)
	{
		impl.EmitError(e.what());
		if(done)
			done(false);
		return;
	}
	first->Serialiser->FeedBatch(contexts, envelope, variant, std::move(done));
}

void TranslationEngine::Flush()
{
	for(auto& [_, ser] : pImpl->SerialiserCache)
		ser->Flush();
	for(auto& [_, des] : pImpl->DeserialiserCache)
		des->Flush();
}

void TranslationEngine::Drain(DoneCallback done)
{
	//one count for each translator, and one for this function, so that done isn't called before all of them have been asked
	auto remaining = std::make_shared<std::atomic<size_t>>(1);
	auto finish = [remaining, done = std::move(done)]()
			  {
				  if(--*remaining == 0 && done)
					  done(true);
			  };
	for(auto& [_, ser] : pImpl->SerialiserCache)
	{
		++*remaining;
		ser->Drain([finish](bool){ finish(); });
	}
	for(auto& [_, des] : pImpl->DeserialiserCache)
	{
		++*remaining;
		des->Drain([finish](bool){ finish(); });
	}
	finish();
}

bool TranslationEngine::FeedPayload(const std::string& Channel, const uint8_t* key, size_t key_size, const uint8_t* value, size_t value_size,
	const std::string& variant, std::shared_ptr<void> cookie, DoneCallback done)
{
	KeyContext ctx;
	ctx.Key = key;
	ctx.KeySize = key_size;
	ctx.Cookie = std::move(cookie);

	IDeserialiser* pDes = nullptr;
	auto it = pImpl->Reverse.find(ReverseKey{Channel, key ? std::string(reinterpret_cast<const char*>(key), key_size) : std::string()});
	if(it != pImpl->Reverse.end())
	{
		pDes = it->second.Deserialiser.get();
		ctx.Hint = it->second.Hint;
		ctx.Resolver = it->second.Resolver;
	}
	else if(pImpl->FallbackDeserialiser)
	{
		pDes = pImpl->FallbackDeserialiser.get();
		ctx.Resolver = pImpl->FallbackResolver;
	}

	if(!pDes)
	{
		if(done)
			done(false);
		return false;
	}
	pDes->Feed(value, value_size, ctx, variant, std::move(done));
	return true;
}

const std::set<std::string>& TranslationEngine::Channels() const
{
	return pImpl->ChannelSet;
}

std::set<std::string> TranslationEngine::PayloadVariants(const TranslationID& tid) const
{
	auto it = pImpl->PointSerialisers.find(tid);
	const auto& ser = it != pImpl->PointSerialisers.end() ? it->second.first : pImpl->DefaultPoint.Serialiser;
	return ser ? ser->VariantNames() : std::set<std::string>();
}

std::set<std::string> TranslationEngine::KeyVariants(const TranslationID& tid) const
{
	auto it = pImpl->PointSerialisers.find(tid);
	const auto& ser = it != pImpl->PointSerialisers.end() ? it->second.second : pImpl->DefaultKeySerialiserForVariants;
	return ser ? ser->VariantNames() : std::set<std::string>();
}

} //namespace odc
