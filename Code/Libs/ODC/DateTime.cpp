#include <opendatacon/util.h>
#include <json/json.h>
#include <chrono>
#include <cctype>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef ODC_USE_NATIVE_TIME_ZONE
#include <date/date.h>
namespace tz = std::chrono;
#else
#include <date/tz.h>
namespace tz = date;
#endif

namespace dt = date;

namespace odc
{
namespace
{
using namespace std::chrono;
using Instant = dt::sys_time<milliseconds>;
using WallTime = dt::local_time<milliseconds>;
using ZoneWallTime = tz::local_time<milliseconds>;
constexpr auto legacy_format = "%Y-%m-%d %H:%M:%S.%e";
constexpr auto iso_format = "%FT%T%Ez";

struct Zone
{
	const tz::time_zone* named = nullptr;
	seconds offset{};
	std::string abbreviation = "UTC";
};

Zone GetZone(const std::string& name)
{
	if(name.empty() || name == "UTC" || name == "Z")
		return Zone();

	if(name == "local")
	{
		Zone zone;
		zone.named = tz::current_zone();
		return zone;
	}

	if(name[0] == '+' || name[0] == '-')
	{
		if(name.size() != 6 || name[3] != ':' ||
		   !std::isdigit(static_cast<unsigned char>(name[1])) ||
		   !std::isdigit(static_cast<unsigned char>(name[2])) ||
		   !std::isdigit(static_cast<unsigned char>(name[4])) ||
		   !std::isdigit(static_cast<unsigned char>(name[5])))
			throw std::runtime_error("Invalid timezone offset");

		const int hours_part = (name[1] - '0') * 10 + name[2] - '0';
		const int minutes_part = (name[4] - '0') * 10 + name[5] - '0';
		if(hours_part > 23 || minutes_part > 59)
			throw std::runtime_error("Invalid timezone offset");

		const auto sign = name[0] == '-' ? -1 : 1;
		return {nullptr,sign * (hours{hours_part} + minutes{minutes_part}),name};
	}

	Zone zone;
	zone.named = tz::locate_zone(name);
	return zone;
}

bool HasOffsetDirective(const std::string& format)
{
	for(size_t i = 0; i < format.size(); ++i)
	{
		if(format[i] != '%' || ++i == format.size())
			continue;
		if(format[i] == '%')
			continue;
		if((format[i] == 'E' || format[i] == 'O') && i + 1 < format.size())
			++i;

		if(format[i] == 'z')
			return true;
	}

	return false;
}

std::string LegacyFormat(const std::string& format, milliseconds fraction)
{
	std::ostringstream result;

	for(size_t i = 0; i < format.size(); ++i)
	{
		if(format[i] == '%' && i + 1 < format.size())
		{
			const auto directive = format[++i];
			if(directive == 'e')
				result << std::setfill('0') << std::setw(3) << fraction.count();
			else
				result << '%' << directive;
		}
		else
			result << format[i];
	}

	return result.str();
}

template<class Duration>
std::string Format(const std::string& pattern, dt::local_time<Duration> wall,
	const std::string& abbreviation, seconds offset)
{
	if(offset.count() % 60 != 0 && HasOffsetDirective(pattern))
		throw std::runtime_error("Timezone offset has sub-minute precision");

	std::ostringstream output;
	output.imbue(std::locale::classic());
	dt::to_stream(output,pattern.c_str(),wall,&abbreviation,&offset);
	if(output.fail())
		throw std::runtime_error("Error formatting datetime");

	return output.str();
}

dt::sys_days CalendarLimit(const DateTimeOptions& options)
{
	const bool rfc3339 = options.style == DateTimeFormatStyle::Chrono && options.format.empty();
	const int last_year = rfc3339 ? 9999 : 32767;
	return dt::sys_days(dt::year{last_year}/dt::December/31) + days{1};
}

Instant ToInstant(msSinceEpoch_t ms, const DateTimeOptions& options)
{
	if(ms > static_cast<msSinceEpoch_t>(std::numeric_limits<milliseconds::rep>::max()))
		throw std::out_of_range("Timestamp out of range");

	const auto duration = milliseconds{static_cast<milliseconds::rep>(ms)};
	const Instant value{duration};
	if(floor<days>(value) >= CalendarLimit(options))
		throw std::out_of_range("Timestamp out of calendar range");

	return value;
}

Instant ToSystem(WallTime wall, const Zone& zone, AmbiguousTimePolicy policy)
{
	if(!zone.named)
		return Instant(wall.time_since_epoch() - zone.offset);

	const ZoneWallTime zone_wall{wall.time_since_epoch()};
	const auto info = zone.named->get_info(zone_wall);
	if(info.result == tz::local_info::nonexistent)
		throw std::runtime_error("Nonexistent local time");

	if(info.result == tz::local_info::ambiguous)
	{
		if(policy == AmbiguousTimePolicy::Reject)
			throw std::runtime_error("Ambiguous local time");

		const auto choice = policy == AmbiguousTimePolicy::Earliest ? tz::choose::earliest : tz::choose::latest;
		return zone.named->to_sys(zone_wall,choice);
	}

	return zone.named->to_sys(zone_wall);
}

std::string DateTimePattern(const DateTimeOptions& options)
{
	if(options.style != DateTimeFormatStyle::Chrono && options.style != DateTimeFormatStyle::Legacy)
		throw std::invalid_argument("Invalid datetime style");
	if(options.ambiguous != AmbiguousTimePolicy::Reject &&
	   options.ambiguous != AmbiguousTimePolicy::Earliest &&
	   options.ambiguous != AmbiguousTimePolicy::Latest)
		throw std::invalid_argument("Invalid ambiguity policy");

	if(!options.format.empty())
		return options.format;
	return options.style == DateTimeFormatStyle::Legacy ? legacy_format : iso_format;
}

std::string FormatDate(msSinceEpoch_t ms, const DateTimeOptions& options)
{
	const auto instant = ToInstant(ms,options);
	const auto zone = GetZone(options.zone);
	const auto info = zone.named ? zone.named->get_info(instant) : tz::sys_info{};
	const auto offset = zone.named ? info.offset : zone.offset;
	const auto abbreviation = zone.named ? info.abbrev : zone.abbreviation;
	const WallTime wall{instant.time_since_epoch() + offset};

	const dt::local_days limit{CalendarLimit(options).time_since_epoch()};
	if(floor<days>(wall) >= limit)
		throw std::out_of_range("Datetime out of calendar range");

	const auto pattern = DateTimePattern(options);
	if(options.style == DateTimeFormatStyle::Legacy)
	{
		const auto fraction = duration_cast<milliseconds>(wall - floor<seconds>(wall));
		return Format(LegacyFormat(pattern,fraction),floor<seconds>(wall),abbreviation,offset);
	}

	return Format(pattern,wall,abbreviation,offset);
}

msSinceEpoch_t ParseDate(std::string text, const DateTimeOptions& options)
{
	std::string pattern = DateTimePattern(options);
	milliseconds fraction{};

	if(options.style == DateTimeFormatStyle::Legacy)
	{
		auto pos = std::string::npos;
		for(size_t i = 0; i + 1 < pattern.size(); ++i)
		{
			if(pattern[i] != '%')
				continue;
			if(pattern[i+1] == '%')
			{
				++i;
				continue;
			}
			if(pattern[i+1] == 'e')
			{
				pos = i;
				break;
			}
		}

		if(pos != std::string::npos)
		{
			if(pos != pattern.size()-2 || text.size() < 3)
				throw std::runtime_error("Invalid legacy milliseconds");

			const auto digits = text.substr(text.size()-3);
			for(const auto c : digits)
				if(!std::isdigit(static_cast<unsigned char>(c)))
					throw std::runtime_error("Invalid legacy milliseconds");

			fraction = milliseconds{std::stoi(digits)};
			pattern.resize(pos);
			text.resize(text.size()-3);

			if(!pattern.empty() && pattern.back() == '.' && !text.empty() && text.back() == '.')
			{
				pattern.back() = '#';
				text.back() = '#';
			}
		}
	}

	if(options.style == DateTimeFormatStyle::Chrono && options.format.empty())
	{
		if(!text.empty() && text.back() == 'Z')
			text.replace(text.size()-1,1,"+00:00");
		if(text.size() < 6 || (text[text.size()-6] != '+' && text[text.size()-6] != '-'))
			throw std::runtime_error("Invalid timezone offset");
		GetZone(text.substr(text.size()-6));
	}

	//Parse with nanosecond precision, so that %S and %T accept up to 9 fractional digits (or none),
	//	then truncate to the millisecond resolution of timestamps. (Parsing straight into milliseconds only accepts 3 digits)
	//	The date and the time of day are read separately, as a time in nanoseconds only has the years 1677 to 2262.
	dt::fields<nanoseconds> parsed;
	parsed.has_tod = true;
	minutes offset = minutes::min();
	std::istringstream input(text);
	input.imbue(std::locale::classic());
	input >> dt::parse(pattern,parsed,offset);

	if(input.fail() || !parsed.ymd.ok() || !parsed.tod.in_conventional_range())
		throw std::runtime_error("Invalid datetime");
	input >> std::ws;
	if(!input.eof())
		throw std::runtime_error("Trailing datetime input");

	WallTime wall = dt::local_days(parsed.ymd) + dt::floor<milliseconds>(parsed.tod.to_duration());
	wall += fraction;
	Instant instant;
	if(offset != minutes::min())
	{
		instant = Instant{wall.time_since_epoch() - offset};

		if(!options.zone.empty())
		{
			const auto zone = GetZone(options.zone);
			const auto expected = zone.named ? zone.named->get_info(instant).offset : zone.offset;
			if(expected != offset)
				throw std::runtime_error("Datetime offset does not match timezone");
		}
	}
	else
		instant = ToSystem(wall,GetZone(options.zone),options.ambiguous);

	const auto count = instant.time_since_epoch().count();
	if(count < 0)
		throw std::out_of_range("Datetime precedes Unix epoch");

	const auto result = static_cast<msSinceEpoch_t>(count);
	ToInstant(result,options);
	return result;
}
} // namespace

DateTimeOptions datetime_options_from_json(const Json::Value& config)
{
	if(!config.isObject())
		throw std::invalid_argument("DateTimeOptions must be an object");

	DateTimeOptions options;
	auto read_string = [&](const char* name, std::string& value)
				 {
					 if(!config.isMember(name))
						 return;
					 if(!config[name].isString())
						 throw std::invalid_argument(std::string("DateTimeOptions.") + name + " must be a string");
					 value = config[name].asString();
				 };

	read_string("Zone",options.zone);
	read_string("Format",options.format);

	std::string style;
	read_string("Style",style);
	if(style == "legacy")
		options.style = DateTimeFormatStyle::Legacy;
	else if(!style.empty() && style != "chrono")
		throw std::invalid_argument("DateTimeOptions.Style must be 'chrono' or 'legacy'");

	std::string ambiguous;
	read_string("Ambiguous",ambiguous);
	if(ambiguous == "earliest")
		options.ambiguous = AmbiguousTimePolicy::Earliest;
	else if(ambiguous == "latest")
		options.ambiguous = AmbiguousTimePolicy::Latest;
	else if(!ambiguous.empty() && ambiguous != "reject")
		throw std::invalid_argument("DateTimeOptions.Ambiguous must be 'reject', 'earliest' or 'latest'");

	return options;
}

std::string since_epoch_to_datetime(msSinceEpoch_t ms, const DateTimeOptions& options)
{
	return FormatDate(ms,options);
}

msSinceEpoch_t datetime_to_since_epoch(std::string text, const DateTimeOptions& options)
{
	return ParseDate(std::move(text),options);
}

std::string since_epoch_to_datetime(msSinceEpoch_t ms, std::string format, bool UTC)
{
	return FormatDate(ms,{UTC ? "UTC" : "local",std::move(format),DateTimeFormatStyle::Legacy});
}

msSinceEpoch_t datetime_to_since_epoch(std::string text, std::string format, bool UTC)
{
	return ParseDate(std::move(text),{UTC ? "UTC" : "local",std::move(format),DateTimeFormatStyle::Legacy});
}

std::string since_epoch_to_datetime(msSinceEpoch_t ms, const std::optional<DateTimeOptions>& options)
{
	return options ? since_epoch_to_datetime(ms,*options) : since_epoch_to_datetime(ms);
}

msSinceEpoch_t datetime_to_since_epoch(std::string text, const std::optional<DateTimeOptions>& options)
{
	return options ? datetime_to_since_epoch(std::move(text),*options) : datetime_to_since_epoch(std::move(text));
}
} // namespace odc
