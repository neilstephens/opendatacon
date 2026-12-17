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
 * FieldModel.cpp
 *
 *  Author: Neil Stephens
 */

#include <opendatacon/FieldModel.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <mutex>

namespace odc
{

/*********************************************************************/
/*  Placeholders                                                     */
/*********************************************************************/

namespace
{
struct KindName
{
	FieldKind Kind;
	const char* Name;
	bool HasArg;
};
const KindName kind_names[] =
{
	{FieldKind::EventType, "EVENTTYPE", false},
	{FieldKind::Index, "INDEX", false},
	{FieldKind::Payload, "PAYLOAD", false},
	{FieldKind::PayloadPart, "PAYLOAD", true},
	{FieldKind::Timestamp, "TIMESTAMP", false},
	{FieldKind::Quality, "QUALITY", false},
	{FieldKind::QualityFlag, "QUALITY", true},
	{FieldKind::SourcePort, "SOURCEPORT", false},
	{FieldKind::SenderName, "SENDERNAME", false},
	{FieldKind::PointField, "POINT", true},
	{FieldKind::Param, "PARAM", true},
	{FieldKind::Dyn, "DYN", true},
	{FieldKind::Now, "NOW", false},
	{FieldKind::Uuid, "UUID", false},
	{FieldKind::Items, "ITEMS", false},
	{FieldKind::ItemCount, "ITEMCOUNT", false},
};
}

std::string FieldRef::Text() const
{
	for(const auto& kn : kind_names)
		if(kn.Kind == Kind)
			return std::string("<") + kn.Name + (kn.HasArg ? ":" + Name : "") + ">";
	return "<?>";
}

bool FieldRef::IsStatic(SourceLookupMethod lookup) const
{
	switch(Kind)
	{
		case FieldKind::EventType:
		case FieldKind::Index:
		case FieldKind::PointField:
		case FieldKind::Param:
		case FieldKind::Items:
		case FieldKind::ItemCount:
			return true;
		case FieldKind::SenderName:
			return lookup == SourceLookupMethod::SenderName;
		case FieldKind::SourcePort:
			return lookup == SourceLookupMethod::SourcePort;
		default:
			return false;
	}
}

bool FieldRef::IsItemField() const
{
	switch(Kind)
	{
		case FieldKind::Param:
		case FieldKind::Dyn:
		case FieldKind::Now:
		case FieldKind::Uuid:
		case FieldKind::Items:
		case FieldKind::ItemCount:
			return false;
		default:
			return true;
	}
}

std::optional<FieldRef> ParsePlaceholder(const std::string& text)
{
	if(text.size() < 3 || text.front() != '<' || text.back() != '>')
		return std::nullopt;
	auto inner = text.substr(1, text.size()-2);
	auto colon = inner.find(':');
	auto name = inner.substr(0, colon);
	const bool has_arg = colon != std::string::npos;
	auto arg = has_arg ? inner.substr(colon+1) : std::string();
	if(name.find_first_of("<>") != std::string::npos || arg.find_first_of("<>") != std::string::npos)
		return std::nullopt;
	if(has_arg && arg.empty())
		return std::nullopt;
	for(const auto& kn : kind_names)
		if(name == kn.Name && has_arg == kn.HasArg)
			return FieldRef{kn.Kind, arg}
	;
	return std::nullopt;
}

bool IsBuiltInPlaceholderName(const std::string& name)
{
	return std::any_of(std::begin(kind_names), std::end(kind_names), [&](const KindName& kn){ return name == kn.Name; });
}

/*********************************************************************/
/*  Values                                                           */
/*********************************************************************/

namespace
{

std::string EnumName(const EnumValue& e)
{
	switch(e.Type)
	{
		case EnumValue::Kind::EventType: return ToString(static_cast<EventType>(e.Num));
		case EnumValue::Kind::ControlCode: return ToString(static_cast<ControlCode>(e.Num));
		case EnumValue::Kind::CommandStatus: return ToString(static_cast<CommandStatus>(e.Num));
		case EnumValue::Kind::ConnectState: return ToString(static_cast<ConnectState>(e.Num));
		case EnumValue::Kind::QualityFlags: return ToString(static_cast<QualityFlags>(e.Num));
	}
	return "";
}

std::optional<uint64_t> EnumFromName(EnumValue::Kind kind, const std::string& name)
{
	switch(kind)
	{
		case EnumValue::Kind::EventType:
		{
			auto et = EventTypeFromString(name);
			if(et >= EventType::AfterRange)
				return std::nullopt;
			return static_cast<uint64_t>(et);
		}
		case EnumValue::Kind::ControlCode:
		{
			auto cc = ControlCodeFromString(name);
			if(cc == ControlCode::UNDEFINED)
				return std::nullopt;
			return static_cast<uint64_t>(cc);
		}
		case EnumValue::Kind::CommandStatus:
		{
			auto cs = CommandStatusFromString(name);
			if(cs == CommandStatus::UNDEFINED && name != "UNDEFINED")
				return std::nullopt;
			return static_cast<uint64_t>(cs);
		}
		case EnumValue::Kind::ConnectState:
		{
			auto cs = ConnectStateFromString(name);
			if(cs == ConnectState::UNDEFINED && name != "UNDEFINED")
				return std::nullopt;
			return static_cast<uint64_t>(cs);
		}
		case EnumValue::Kind::QualityFlags:
		{
			auto q = QualityFlagsFromString(name);
			if(q == QualityFlags::NONE && name.find("NONE") == std::string::npos)
				return std::nullopt;
			return static_cast<uint64_t>(q);
		}
	}
	return std::nullopt;
}

bool EnumNumberValid(EnumValue::Kind kind, uint64_t n)
{
	switch(kind)
	{
		case EnumValue::Kind::EventType: return n > static_cast<uint64_t>(EventType::BeforeRange) && n < static_cast<uint64_t>(EventType::AfterRange);
		case EnumValue::Kind::ControlCode: return n <= 255;
		case EnumValue::Kind::CommandStatus: return n <= 255;
		case EnumValue::Kind::ConnectState: return n <= 255;
		case EnumValue::Kind::QualityFlags: return n <= 0xFFFF;
	}
	return false;
}

bool ParseInt(const std::string& s, int64_t& out)
{
	if(s.empty())
		return false;
	char* end = nullptr;
	errno = 0;
	auto v = std::strtoll(s.c_str(), &end, 10);
	if(*end != '\0' || errno == ERANGE)
		return false;
	out = v;
	return true;
}
bool ParseUInt(const std::string& s, uint64_t& out)
{
	if(s.empty() || s[0] == '-')
		return false;
	char* end = nullptr;
	errno = 0;
	auto v = std::strtoull(s.c_str(), &end, 10);
	if(*end != '\0' || errno == ERANGE)
		return false;
	out = v;
	return true;
}
bool ParseDouble(const std::string& s, double& out)
{
	return !s.empty() && StringToDouble(s, out, true);
}

//A number from a value
struct Number
{
	enum class K { I, U, D } Kind = K::I;
	int64_t I = 0;
	uint64_t U = 0;
	double D = 0;
};

bool ToNumber(const Value& v, Number& n)
{
	return std::visit([&](const auto& x)->bool
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,bool>)
			{
				n = {Number::K::I, x ? 1 : 0, 0, 0};
				return true;
			}
			else if constexpr (std::is_same_v<T,int64_t>)
			{
				n = {Number::K::I, x, 0, 0};
				return true;
			}
			else if constexpr (std::is_same_v<T,uint64_t>)
			{
				n = {Number::K::U, 0, x, 0};
				return true;
			}
			else if constexpr (std::is_same_v<T,double> || std::is_same_v<T,float>)
			{
				n = {Number::K::D, 0, 0, static_cast<double>(x)};
				return true;
			}
			else if constexpr (std::is_same_v<T,EnumValue>)
			{
				n = {Number::K::U, 0, x.Num, 0};
				return true;
			}
			else if constexpr (std::is_same_v<T,TimeValue>)
			{
				n = {Number::K::U, 0, x.Ms, 0};
				return true;
			}
			else if constexpr (std::is_same_v<T,std::string>)
			{
				int64_t i; uint64_t u; double d;
				if(ParseInt(x, i)) { n = {Number::K::I, i, 0, 0}; return true; }
				if(ParseUInt(x, u)) { n = {Number::K::U, 0, u, 0}; return true; }
				if(ParseDouble(x, d)) { n = {Number::K::D, 0, 0, d}; return true; }
				return false;
			}
			else
				return false;
		}, v);
}

//Converts (with range checks) to a signed or unsigned integer, or a double
ConvResult NumberToInt(const Number& n, int64_t& out, OnRangeError pol, std::string& warning)
{
	auto clamp_or_fail = [&](int64_t clamped, const char* why)->ConvResult
				   {
					   std::string msg = std::string("Value doesn't fit an integer: ") + why;
					   if(pol == OnRangeError::Error)
						   return ConvResult::Range(msg);
					   out = pol == OnRangeError::Clamp ? clamped : 0;
					   warning = msg + (pol == OnRangeError::Clamp ? ". Clamped." : ". Using the default.");
					   return {};
				   };
	switch(n.Kind)
	{
		case Number::K::I: out = n.I; return {};
		case Number::K::U:
			if(n.U > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
				return clamp_or_fail(std::numeric_limits<int64_t>::max(), "too big");
			out = static_cast<int64_t>(n.U);
			return {};
		case Number::K::D:
			if(std::isnan(n.D))
				return clamp_or_fail(0, "not a number");
			if(n.D >= 9223372036854775808.0)
				return clamp_or_fail(std::numeric_limits<int64_t>::max(), "too big");
			if(n.D < -9223372036854775808.0)
				return clamp_or_fail(std::numeric_limits<int64_t>::min(), "too small");
			out = static_cast<int64_t>(n.D);
			return {};
	}
	return {};
}

ConvResult NumberToUInt(const Number& n, uint64_t& out, OnRangeError pol, std::string& warning)
{
	auto clamp_or_fail = [&](uint64_t clamped, const char* why)->ConvResult
				   {
					   std::string msg = std::string("Value doesn't fit an unsigned integer: ") + why;
					   if(pol == OnRangeError::Error)
						   return ConvResult::Range(msg);
					   out = pol == OnRangeError::Clamp ? clamped : 0;
					   warning = msg + (pol == OnRangeError::Clamp ? ". Clamped." : ". Using the default.");
					   return {};
				   };
	switch(n.Kind)
	{
		case Number::K::U: out = n.U; return {};
		case Number::K::I:
			if(n.I < 0)
				return clamp_or_fail(0, "negative");
			out = static_cast<uint64_t>(n.I);
			return {};
		case Number::K::D:
			if(std::isnan(n.D))
				return clamp_or_fail(0, "not a number");
			if(n.D < 0)
				return clamp_or_fail(0, "negative");
			if(n.D >= 18446744073709551616.0)
				return clamp_or_fail(std::numeric_limits<uint64_t>::max(), "too big");
			out = static_cast<uint64_t>(n.D);
			return {};
	}
	return {};
}

double NumberToDouble(const Number& n)
{
	switch(n.Kind)
	{
		case Number::K::I: return static_cast<double>(n.I);
		case Number::K::U: return static_cast<double>(n.U);
		default: return n.D;
	}
}

std::string TypeName(const Value& v)
{
	static const char* names[] = {"absent", "boolean", "integer", "unsigned integer", "floating point number", "text", "bytes", "enumerated value", "time", "floating point number"};
	return names[v.index()];
}

ConvResult ToEnum(const Value& in, EnumValue::Kind kind, Value& out)
{
	if(auto e = std::get_if<EnumValue>(&in))
	{
		if(e->Type == kind)
		{
			out = in;
			return {};
		}
	}
	if(auto s = std::get_if<std::string>(&in))
	{
		if(auto n = EnumFromName(kind, *s))
		{
			out = EnumValue{kind, *n};
			return {};
		}
	}
	Number n;
	if(ToNumber(in, n))
	{
		uint64_t u = 0;
		std::string warning;
		if(NumberToUInt(n, u, OnRangeError::Error, warning).Ok() && EnumNumberValid(kind, u))
		{
			out = EnumValue{kind, u};
			return {};
		}
	}
	static const char* kinds[] = {"event type", "control code", "command status", "connect state", "quality"};
	return ConvResult::Fail("'" + ValueDescription(in) + "' isn't a valid " + kinds[static_cast<int>(kind)]);
}

}

std::string ValueToText(const Value& v, const ConvContext& cc)
{
	return std::visit([&](const auto& x)->std::string
		{
			using T = std::decay_t<decltype(x)>;
			if constexpr (std::is_same_v<T,std::monostate>)
				return "";
			else if constexpr (std::is_same_v<T,bool>)
				return x ? "1" : "0";
			else if constexpr (std::is_same_v<T,std::string>)
				return x;
			else if constexpr (std::is_same_v<T,Bytes>)
			{
				switch(cc.OctetStrings)
				{
					case DataToStringMethod::Raw: return std::string(x.begin(), x.end());
					case DataToStringMethod::Hex: return buf2hex(x.data(), x.size());
					default: return b64encode(x.data(), x.size());
				}
			}
			else if constexpr (std::is_same_v<T,EnumValue>)
				return EnumName(x);
			else if constexpr (std::is_same_v<T,TimeValue>)
				return std::to_string(x.Ms);
			else if constexpr (std::is_floating_point_v<T>)
				return NumberToString(x);
			else
				return std::to_string(x);
		}, v);
}

std::string ValueDescription(const Value& v)
{
	if(auto b = std::get_if<Bytes>(&v))
		return buf2hex(b->data(), b->size());
	return ValueToText(v, ConvContext{DataToStringMethod::Hex, {}
		});
}

ConvResult ConvertValue(const Value& in, FieldType to, Value& out, OnRangeError pol, const ConvContext& cc)
{
	if(to == FieldType::Any || IsAbsent(in))
	{
		out = in;
		return {};
	}
	auto bad = [&](const char* what)
		     {
			     return ConvResult::Fail("Can't convert " + TypeName(in) + " '" + ValueDescription(in) + "' to " + what);
		     };
	Number n;
	std::string warning;
	ConvResult res;
	switch(to)
	{
		case FieldType::Text:
			out = ValueToText(in, cc);
			return {};
		case FieldType::Bool:
		{
			if(auto s = std::get_if<std::string>(&in))
			{
				auto lower = *s;
				std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c){ return std::tolower(c); });
				if(lower == "1" || lower == "true") { out = true; return {}; }
				if(lower == "0" || lower == "false") { out = false; return {}; }
				return bad("a boolean");
			}
			if(!ToNumber(in, n) || std::holds_alternative<Bytes>(in))
				return bad("a boolean");
			out = NumberToDouble(n) != 0;
			return {};
		}
		case FieldType::Int:
		{
			if(!ToNumber(in, n))
				return bad("an integer");
			int64_t i = 0;
			res = NumberToInt(n, i, pol, warning);
			if(!res.Ok())
				return res;
			out = i;
			res.Message = warning;
			return res;
		}
		case FieldType::UInt:
		{
			if(!ToNumber(in, n))
				return bad("an unsigned integer");
			uint64_t u = 0;
			res = NumberToUInt(n, u, pol, warning);
			if(!res.Ok())
				return res;
			out = u;
			res.Message = warning;
			return res;
		}
		case FieldType::Double:
		case FieldType::Float:
		{
			if(!ToNumber(in, n))
				return bad("a number");
			auto d = NumberToDouble(n);
			if(to == FieldType::Double)
			{
				out = d;
				return {};
			}
			if(std::isfinite(d) && std::fabs(d) > std::numeric_limits<float>::max())
			{
				auto msg = "Value doesn't fit a 32 bit float: " + ValueDescription(in);
				if(pol == OnRangeError::Error)
					return ConvResult::Range(msg);
				out = pol == OnRangeError::Clamp ? static_cast<float>(std::copysign(static_cast<double>(std::numeric_limits<float>::max()), d)) : 0.0f;
				res.Message = msg + (pol == OnRangeError::Clamp ? ". Clamped." : ". Using the default.");
				return res;
			}
			out = static_cast<float>(d);
			return {};
		}
		case FieldType::Bytes:
		{
			if(std::holds_alternative<Bytes>(in))
				out = in;
			else if(auto s = std::get_if<std::string>(&in))
				out = Bytes(s->begin(), s->end());
			else
				return bad("bytes");
			return {};
		}
		case FieldType::Time:
		{
			if(std::holds_alternative<TimeValue>(in))
			{
				out = in;
				return {};
			}
			if(!ToNumber(in, n) || std::holds_alternative<bool>(in))
				return bad("a time");
			uint64_t u = 0;
			res = NumberToUInt(n, u, pol, warning);
			if(!res.Ok())
				return res;
			out = TimeValue{u};
			res.Message = warning;
			return res;
		}
		case FieldType::EventType: return ToEnum(in, EnumValue::Kind::EventType, out);
		case FieldType::ControlCode: return ToEnum(in, EnumValue::Kind::ControlCode, out);
		case FieldType::CommandStatus: return ToEnum(in, EnumValue::Kind::CommandStatus, out);
		case FieldType::ConnectState: return ToEnum(in, EnumValue::Kind::ConnectState, out);
		case FieldType::QualityFlags: return ToEnum(in, EnumValue::Kind::QualityFlags, out);
		default:
			break;
	}
	return bad("that type");
}

std::optional<EventType> EventTypeFromValue(const Value& v)
{
	Value out;
	if(!ConvertValue(v, FieldType::EventType, out, OnRangeError::Error, {}).Ok())
		return std::nullopt;
	return static_cast<EventType>(std::get<EnumValue>(out).Num);
}

/*********************************************************************/
/*  Payload parts                                                    */
/*********************************************************************/

const std::vector<std::string>& PayloadPartNames(EventType type)
{
	static const std::vector<std::string> none;
	static const std::vector<std::string> crob = {"Code", "Count", "OnTimeMs", "OffTimeMs", "Status"};
	static const std::vector<std::string> ao = {"Value", "Status"};
	static const std::vector<std::string> dbb = {"First", "Second"};
	static const std::vector<std::string> tai = {"Time", "Interval", "Units"};
	static const std::vector<std::string> ss = {"Id", "Value"};
	static const std::vector<std::string> tsync = {"Time", "SysOffset"};
	switch(type)
	{
		case EventType::ControlRelayOutputBlock: return crob;
		case EventType::AnalogOutputInt16:
		case EventType::AnalogOutputInt32:
		case EventType::AnalogOutputFloat32:
		case EventType::AnalogOutputDouble64: return ao;
		case EventType::DoubleBitBinary: return dbb;
		case EventType::TimeAndInterval: return tai;
		case EventType::SecurityStat: return ss;
		case EventType::TimeSync: return tsync;
		default: return none;
	}
}

void CheckFieldRef(const FieldRef& ref)
{
	if(ref.Kind == FieldKind::QualityFlag)
	{
		for(const auto& [name, flag] : QualityFlagNames())
			if(name == ref.Name)
				return;
		throw TranslationError(ref.Text() + " isn't a quality flag");
	}
	if(ref.Kind == FieldKind::PayloadPart)
	{
		for(auto type = static_cast<uint8_t>(EventType::BeforeRange) + 1; type < static_cast<uint8_t>(EventType::AfterRange); ++type)
		{
			const auto& parts = PayloadPartNames(static_cast<EventType>(type));
			if(std::find(parts.begin(), parts.end(), ref.Name) != parts.end())
				return;
		}
		throw TranslationError(ref.Text() + " isn't a part of any payload");
	}
}

const std::vector<std::pair<std::string,QualityFlags>>& QualityFlagNames()
{
	static const std::vector<std::pair<std::string,QualityFlags>> names =
	{
		{"ONLINE", QualityFlags::ONLINE}, {"RESTART", QualityFlags::RESTART}, {"COMM_LOST", QualityFlags::COMM_LOST},
		{"REMOTE_FORCED", QualityFlags::REMOTE_FORCED}, {"LOCAL_FORCED", QualityFlags::LOCAL_FORCED}, {"OVERRANGE", QualityFlags::OVERRANGE},
		{"REFERENCE_ERR", QualityFlags::REFERENCE_ERR}, {"ROLLOVER", QualityFlags::ROLLOVER}, {"DISCONTINUITY", QualityFlags::DISCONTINUITY},
		{"CHATTER_FILTER", QualityFlags::CHATTER_FILTER}
	};
	return names;
}

namespace
{
EnumValue CommandStatusValue(CommandStatus cs) { return {EnumValue::Kind::CommandStatus, static_cast<uint64_t>(cs)}; }
}

std::vector<std::pair<std::string,Value>> PayloadPartValues(const EventInfo& event)
{
	std::vector<std::pair<std::string,Value>> parts;
	if(!event.HasPayload())
		return parts;
	switch(event.GetEventType())
	{
		case EventType::ControlRelayOutputBlock:
		{
			const auto& p = event.GetPayload<EventType::ControlRelayOutputBlock>();
			parts = {
				{"Code", EnumValue{EnumValue::Kind::ControlCode, static_cast<uint64_t>(p.functionCode)}
				}, {"Count", uint64_t(p.count)},
				{"OnTimeMs", uint64_t(p.onTimeMS)}, {"OffTimeMs", uint64_t(p.offTimeMS)}, {"Status", CommandStatusValue(p.status)}
			};
			break;
		}
		case EventType::AnalogOutputInt16:
		{
			const auto& p = event.GetPayload<EventType::AnalogOutputInt16>();
			parts = {
				{"Value", int64_t(p.first)}, {"Status", CommandStatusValue(p.second)}
			};
			break;
		}
		case EventType::AnalogOutputInt32:
		{
			const auto& p = event.GetPayload<EventType::AnalogOutputInt32>();
			parts = {
				{"Value", int64_t(p.first)}, {"Status", CommandStatusValue(p.second)}
			};
			break;
		}
		case EventType::AnalogOutputFloat32:
		{
			const auto& p = event.GetPayload<EventType::AnalogOutputFloat32>();
			parts = {
				{"Value", p.first}, {"Status", CommandStatusValue(p.second)}
			};
			break;
		}
		case EventType::AnalogOutputDouble64:
		{
			const auto& p = event.GetPayload<EventType::AnalogOutputDouble64>();
			parts = {
				{"Value", p.first}, {"Status", CommandStatusValue(p.second)}
			};
			break;
		}
		case EventType::DoubleBitBinary:
		{
			const auto& p = event.GetPayload<EventType::DoubleBitBinary>();
			parts = {
				{"First", p.first}, {"Second", p.second}
			};
			break;
		}
		case EventType::TimeAndInterval:
		{
			const auto& p = event.GetPayload<EventType::TimeAndInterval>();
			parts = {
				{"Time", TimeValue{std::get<0>(p)}
				}, {"Interval", uint64_t(std::get<1>(p))}, {"Units", uint64_t(std::get<2>(p))}
			};
			break;
		}
		case EventType::SecurityStat:
		{
			const auto& p = event.GetPayload<EventType::SecurityStat>();
			parts = {
				{"Id", uint64_t(p.first)}, {"Value", uint64_t(p.second)}
			};
			break;
		}
		case EventType::TimeSync:
		{
			const auto& p = event.GetPayload<EventType::TimeSync>();
			parts = {
				{"Time", TimeValue{p.first}
				}, {"SysOffset", int64_t(p.second)}
			};
			break;
		}
		default:
			break;
	}
	return parts;
}

Value PayloadPartValue(const EventInfo& event, const std::string& part)
{
	for(auto& [name, value] : PayloadPartValues(event))
		if(name == part)
			return std::move(value);
	return {};
}

Value PayloadValue(const EventInfo& event)
{
	if(!event.HasPayload() || IsCompositePayload(event.GetEventType()))
		return {}
	;
	auto flags = [](QualityFlags q){ return Value(EnumValue{EnumValue::Kind::QualityFlags, static_cast<uint64_t>(q)}); };
	switch(event.GetEventType())
	{
		case EventType::Binary: return event.GetPayload<EventType::Binary>();
		case EventType::BinaryOutputStatus: return event.GetPayload<EventType::BinaryOutputStatus>();
		case EventType::Analog: return event.GetPayload<EventType::Analog>();
		case EventType::AnalogOutputStatus: return event.GetPayload<EventType::AnalogOutputStatus>();
		case EventType::Counter: return uint64_t(event.GetPayload<EventType::Counter>());
		case EventType::FrozenCounter: return uint64_t(event.GetPayload<EventType::FrozenCounter>());
		case EventType::BinaryCommandEvent: return Value(CommandStatusValue(event.GetPayload<EventType::BinaryCommandEvent>()));
		case EventType::AnalogCommandEvent: return Value(CommandStatusValue(event.GetPayload<EventType::AnalogCommandEvent>()));
		case EventType::OctetString:
		{
			const auto& osb = event.GetPayload<EventType::OctetString>();
			auto data = static_cast<const uint8_t*>(osb.data());
			return Bytes(data, data+osb.size());
		}
		case EventType::BinaryQuality: return flags(event.GetPayload<EventType::BinaryQuality>());
		case EventType::DoubleBitBinaryQuality: return flags(event.GetPayload<EventType::DoubleBitBinaryQuality>());
		case EventType::AnalogQuality: return flags(event.GetPayload<EventType::AnalogQuality>());
		case EventType::CounterQuality: return flags(event.GetPayload<EventType::CounterQuality>());
		case EventType::BinaryOutputStatusQuality: return flags(event.GetPayload<EventType::BinaryOutputStatusQuality>());
		case EventType::FrozenCounterQuality: return flags(event.GetPayload<EventType::FrozenCounterQuality>());
		case EventType::AnalogOutputStatusQuality: return flags(event.GetPayload<EventType::AnalogOutputStatusQuality>());
		case EventType::OctetStringQuality: return flags(event.GetPayload<EventType::OctetStringQuality>());
		case EventType::ConnectState: return Value(EnumValue{EnumValue::Kind::ConnectState, static_cast<uint64_t>(event.GetPayload<EventType::ConnectState>())});
		default:
			//the stub types have a single character
			return event.GetPayloadString().empty() ? Value() : Value(event.GetPayloadString());
	}
}

namespace
{
void Require(const ConvResult& res)
{
	if(!res.Ok())
		throw TranslationError(res.Message);
}

template <typename T>
T ConvertTo(const Value& v, FieldType type, const ConvContext& cc)
{
	Value out;
	Require(ConvertValue(v, type, out, OnRangeError::Error, cc));
	return std::get<T>(out);
}

template <typename T>
T Part(const std::map<std::string,Value>& parts, const char* name, FieldType type, const ConvContext& cc, T default_value)
{
	auto it = parts.find(name);
	if(it == parts.end() || IsAbsent(it->second))
		return default_value;
	return ConvertTo<T>(it->second, type, cc);
}

template <typename E>
E EnumPart(const std::map<std::string,Value>& parts, const char* name, FieldType type, const ConvContext& cc, E default_value)
{
	auto it = parts.find(name);
	if(it == parts.end() || IsAbsent(it->second))
		return default_value;
	return static_cast<E>(ConvertTo<EnumValue>(it->second, type, cc).Num);
}

template <typename Int>
Int IntPart(const std::map<std::string,Value>& parts, const char* name, const ConvContext& cc, Int default_value)
{
	auto it = parts.find(name);
	if(it == parts.end() || IsAbsent(it->second))
		return default_value;
	Value out;
	Require(ConvertValue(it->second, std::is_signed_v<Int> ? FieldType::Int : FieldType::UInt, out, OnRangeError::Error, cc));
	if constexpr (std::is_signed_v<Int>)
	{
		auto i = std::get<int64_t>(out);
		if(i < std::numeric_limits<Int>::min() || i > std::numeric_limits<Int>::max())
			throw TranslationError(std::string("Part '") + name + "' is out of range: " + std::to_string(i));
		return static_cast<Int>(i);
	}
	else
	{
		auto u = std::get<uint64_t>(out);
		if(u > std::numeric_limits<Int>::max())
			throw TranslationError(std::string("Part '") + name + "' is out of range: " + std::to_string(u));
		return static_cast<Int>(u);
	}
}
}

void SetPayloadFromParts(EventInfo& event, const std::map<std::string,Value>& parts, const ConvContext& cc)
{
	for(const auto& [name, _] : parts)
	{
		const auto& names = PayloadPartNames(event.GetEventType());
		if(std::find(names.begin(), names.end(), name) == names.end())
			throw TranslationError("'" + name + "' isn't a part of a " + ToString(event.GetEventType()) + " payload");
	}
	switch(event.GetEventType())
	{
		case EventType::ControlRelayOutputBlock:
		{
			ControlRelayOutputBlock p;
			p.functionCode = EnumPart<ControlCode>(parts, "Code", FieldType::ControlCode, cc, p.functionCode);
			p.count = IntPart<uint8_t>(parts, "Count", cc, p.count);
			p.onTimeMS = IntPart<uint32_t>(parts, "OnTimeMs", cc, p.onTimeMS);
			p.offTimeMS = IntPart<uint32_t>(parts, "OffTimeMs", cc, p.offTimeMS);
			p.status = EnumPart<CommandStatus>(parts, "Status", FieldType::CommandStatus, cc, p.status);
			event.SetPayload<EventType::ControlRelayOutputBlock>(std::move(p));
			break;
		}
		case EventType::AnalogOutputInt16:
			event.SetPayload<EventType::AnalogOutputInt16>(AO16(IntPart<int16_t>(parts, "Value", cc, 0), EnumPart<CommandStatus>(parts, "Status", FieldType::CommandStatus, cc, CommandStatus::SUCCESS)));
			break;
		case EventType::AnalogOutputInt32:
			event.SetPayload<EventType::AnalogOutputInt32>(AO32(IntPart<int32_t>(parts, "Value", cc, 0), EnumPart<CommandStatus>(parts, "Status", FieldType::CommandStatus, cc, CommandStatus::SUCCESS)));
			break;
		case EventType::AnalogOutputFloat32:
			event.SetPayload<EventType::AnalogOutputFloat32>(AOF(Part<float>(parts, "Value", FieldType::Float, cc, 0.0f), EnumPart<CommandStatus>(parts, "Status", FieldType::CommandStatus, cc, CommandStatus::SUCCESS)));
			break;
		case EventType::AnalogOutputDouble64:
			event.SetPayload<EventType::AnalogOutputDouble64>(AOD(Part<double>(parts, "Value", FieldType::Double, cc, 0.0), EnumPart<CommandStatus>(parts, "Status", FieldType::CommandStatus, cc, CommandStatus::SUCCESS)));
			break;
		case EventType::DoubleBitBinary:
			event.SetPayload<EventType::DoubleBitBinary>(DBB(Part<bool>(parts, "First", FieldType::Bool, cc, false), Part<bool>(parts, "Second", FieldType::Bool, cc, false)));
			break;
		case EventType::TimeAndInterval:
			event.SetPayload<EventType::TimeAndInterval>(TAI(IntPart<uint64_t>(parts, "Time", cc, 0), IntPart<uint32_t>(parts, "Interval", cc, 0), IntPart<uint8_t>(parts, "Units", cc, 0)));
			break;
		case EventType::SecurityStat:
			event.SetPayload<EventType::SecurityStat>(SS(IntPart<uint16_t>(parts, "Id", cc, 0), IntPart<uint32_t>(parts, "Value", cc, 0)));
			break;
		case EventType::TimeSync:
			event.SetPayload<EventType::TimeSync>(AbsTime_n_SysOffs(IntPart<uint64_t>(parts, "Time", cc, 0), IntPart<int64_t>(parts, "SysOffset", cc, 0)));
			break;
		default:
			throw TranslationError(ToString(event.GetEventType()) + " payloads don't have parts");
	}
}

void SetPayloadFromValue(EventInfo& event, const Value& v, const ConvContext& cc)
{
	if(IsAbsent(v))
		return;
	//text is parsed by the event type, as a template does
	if(auto s = std::get_if<std::string>(&v))
	{
		try
		{
			event.SetPayload(*s, cc.OctetStrings);
		}
		catch(const std::exception& e)
		{
			throw TranslationError(std::string("Failed to set the payload from '") + *s + "': " + e.what());
		}
		return;
	}
	const auto type = event.GetEventType();
	switch(type)
	{
		case EventType::Binary: event.SetPayload<EventType::Binary>(ConvertTo<bool>(v, FieldType::Bool, cc)); return;
		case EventType::BinaryOutputStatus: event.SetPayload<EventType::BinaryOutputStatus>(ConvertTo<bool>(v, FieldType::Bool, cc)); return;
		case EventType::Analog: event.SetPayload<EventType::Analog>(ConvertTo<double>(v, FieldType::Double, cc)); return;
		case EventType::AnalogOutputStatus: event.SetPayload<EventType::AnalogOutputStatus>(ConvertTo<double>(v, FieldType::Double, cc)); return;
		case EventType::Counter:
		case EventType::FrozenCounter:
		{
			auto u = ConvertTo<uint64_t>(v, FieldType::UInt, cc);
			if(u > std::numeric_limits<uint32_t>::max())
				throw TranslationError("Counter value out of range: " + std::to_string(u));
			if(type == EventType::Counter)
				event.SetPayload<EventType::Counter>(static_cast<uint32_t>(u));
			else
				event.SetPayload<EventType::FrozenCounter>(static_cast<uint32_t>(u));
			return;
		}
		case EventType::BinaryCommandEvent: event.SetPayload<EventType::BinaryCommandEvent>(static_cast<CommandStatus>(ConvertTo<EnumValue>(v, FieldType::CommandStatus, cc).Num)); return;
		case EventType::AnalogCommandEvent: event.SetPayload<EventType::AnalogCommandEvent>(static_cast<CommandStatus>(ConvertTo<EnumValue>(v, FieldType::CommandStatus, cc).Num)); return;
		case EventType::ConnectState: event.SetPayload<EventType::ConnectState>(static_cast<ConnectState>(ConvertTo<EnumValue>(v, FieldType::ConnectState, cc).Num)); return;
		case EventType::OctetString:
			if(!std::holds_alternative<Bytes>(v))
				throw TranslationError("An octet string payload needs bytes or text, not " + TypeName(v));
			event.SetPayload<EventType::OctetString>(OctetStringBuffer(Bytes(std::get<Bytes>(v))));
			return;
		default:
			break;
	}
	auto q = [&](){ return static_cast<QualityFlags>(ConvertTo<EnumValue>(v, FieldType::QualityFlags, cc).Num); };
	switch(type)
	{
		case EventType::BinaryQuality: event.SetPayload<EventType::BinaryQuality>(q()); return;
		case EventType::DoubleBitBinaryQuality: event.SetPayload<EventType::DoubleBitBinaryQuality>(q()); return;
		case EventType::AnalogQuality: event.SetPayload<EventType::AnalogQuality>(q()); return;
		case EventType::CounterQuality: event.SetPayload<EventType::CounterQuality>(q()); return;
		case EventType::BinaryOutputStatusQuality: event.SetPayload<EventType::BinaryOutputStatusQuality>(q()); return;
		case EventType::FrozenCounterQuality: event.SetPayload<EventType::FrozenCounterQuality>(q()); return;
		case EventType::AnalogOutputStatusQuality: event.SetPayload<EventType::AnalogOutputStatusQuality>(q()); return;
		case EventType::OctetStringQuality: event.SetPayload<EventType::OctetStringQuality>(q()); return;
		default:
			break;
	}
	throw TranslationError("Can't set the payload of a " + ToString(type) + " from " + TypeName(v));
}

} //namespace odc
