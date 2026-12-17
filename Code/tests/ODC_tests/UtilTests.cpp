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
 * UtilTests.cpp
 *
 *  Created on: 19/02/2023
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include <opendatacon/util.h>
#include <opendatacon/asio.h>
#include <opendatacon/MergeJsonConf.h>
#include <catch.hpp>
#include <string>
#include <sstream>
#include <vector>
#include <fstream>
#include <chrono>
#include <filesystem>

using namespace odc;

#define SUITE(name) "UtilTestSuite - " name

TEST_CASE(SUITE("DateTime"))
{
	std::string raw_date = "1984-04-19 07:53:30.951";
	auto since_epoch = datetime_to_since_epoch(raw_date);
	INFO("Milliseconds since epoch: " << since_epoch);
	auto parsed_date = since_epoch_to_datetime(since_epoch);
	CHECK(parsed_date == raw_date);

	since_epoch = datetime_to_since_epoch(raw_date,"%Y-%m-%d %H:%M:%S.%e",true);
	INFO("Milliseconds since epoch (UTC): " << since_epoch);
	parsed_date = since_epoch_to_datetime(since_epoch,"%Y-%m-%d %H:%M:%S.%e",true);
	CHECK(parsed_date == raw_date);
}

TEST_CASE(SUITE("DateTime - UTC"))
{
	std::string epoch_string = "1970-01-01 00:00:00.000";
	auto since_epoch = datetime_to_since_epoch(epoch_string,"%Y-%m-%d %H:%M:%S.%e",true);
	CHECK(since_epoch == 0);
	auto parsed_date = since_epoch_to_datetime(since_epoch,"%Y-%m-%d %H:%M:%S.%e",true);
	INFO("Parsed date: " << parsed_date);
	CHECK(parsed_date == epoch_string);
}

TEST_CASE(SUITE("DateTime options and offsets"))
{
	DateTimeOptions options;
	const auto instant = msSinceEpoch_t{1784118896123};

	CHECK(since_epoch_to_datetime(instant,options) == "2026-07-15T12:34:56.123+00:00");
	CHECK(datetime_to_since_epoch("2026-07-15T12:34:56.123Z",options) == instant);
	CHECK(datetime_to_since_epoch("2026-07-15T18:19:56.123+05:45",options) == instant);

	options.zone = "+05:45";
	CHECK(since_epoch_to_datetime(instant,options) == "2026-07-15T18:19:56.123+05:45");
	CHECK(datetime_to_since_epoch("2026-07-15T18:19:56.123+05:45",options) == instant);
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15T18:19:56.123+05:30",options));

	options.zone = "-05:00";
	CHECK(since_epoch_to_datetime(1,options) == "1969-12-31T19:00:00.001-05:00");
	CHECK(datetime_to_since_epoch("1969-12-31T19:00:00.001-05:00",options) == 1);

	CHECK_THROWS(datetime_to_since_epoch("2026-02-30T00:00:00.000+00:00",DateTimeOptions{}));
	//more than 3 fractional digits are accepted (and truncated to milliseconds), up to 9
	CHECK(datetime_to_since_epoch("2026-07-15T12:34:56.1239Z",DateTimeOptions{}) == datetime_to_since_epoch("2026-07-15T12:34:56.123Z",DateTimeOptions{}));
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15T12:34:56.1234567890Z",DateTimeOptions{}));
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15T12:34:56.123+05:60",DateTimeOptions{}));
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15T12:34:56.123Zjunk",DateTimeOptions{}));
	CHECK_THROWS(datetime_to_since_epoch("1969-12-31T23:59:59.999Z",DateTimeOptions{}));

	DateTimeOptions far_future;
	far_future.format = "%Y-%m-%d %T";
	CHECK_THROWS(datetime_to_since_epoch("12000-01-01 00:00:00.000",far_future));
	CHECK_THROWS(datetime_to_since_epoch("9999-12-31T23:59:59.999-01:00",DateTimeOptions{}));

	DateTimeOptions custom;
	custom.zone = "-04:00";
	custom.format = "%G-W%V-%u %T %z";
	const auto result = since_epoch_to_datetime(instant,custom);
	CHECK(result == "2026-W29-3 08:34:56.123 -0400");
	CHECK(datetime_to_since_epoch(result,custom) == instant);

	custom.format = "%F %T %e";
	CHECK(since_epoch_to_datetime(instant,custom) == "2026-07-15 08:34:56.123 15");

	custom.zone = "+25:00";
	CHECK_THROWS(since_epoch_to_datetime(instant,custom));
	custom.zone = "UTC";
	custom.style = static_cast<DateTimeFormatStyle>(99);
	CHECK_THROWS(since_epoch_to_datetime(instant,custom));
	custom.style = DateTimeFormatStyle::Chrono;
	custom.format.clear();
	custom.ambiguous = static_cast<AmbiguousTimePolicy>(99);
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15T12:34:56.123Z",custom));
}

TEST_CASE(SUITE("DateTime named zones and DST"))
{
	DateTimeOptions options;
	options.zone = "America/New_York";
	options.format = "%F %T";

	CHECK(since_epoch_to_datetime(1705320000123,options) == "2024-01-15 07:00:00.123");
	CHECK(since_epoch_to_datetime(1721044800123,options) == "2024-07-15 08:00:00.123");
	CHECK(since_epoch_to_datetime(2159012701000,options) == "2038-06-01 09:45:01.000");
	CHECK(since_epoch_to_datetime(2190548701000,options) == "2039-06-01 09:45:01.000");

	CHECK_THROWS(datetime_to_since_epoch("2024-03-10 02:30:00.000",options));
	CHECK_THROWS(datetime_to_since_epoch("2024-11-03 01:30:00.000",options));
	CHECK_THROWS(datetime_to_since_epoch("2039-03-13 02:30:00.000",options));
	CHECK_THROWS(datetime_to_since_epoch("2039-11-06 01:30:00.000",options));

	options.ambiguous = AmbiguousTimePolicy::Earliest;
	const auto earlier = datetime_to_since_epoch("2024-11-03 01:30:00.000",options);
	options.ambiguous = AmbiguousTimePolicy::Latest;
	const auto later = datetime_to_since_epoch("2024-11-03 01:30:00.000",options);
	CHECK(later - earlier == 3600000);
	CHECK_THROWS(datetime_to_since_epoch("2024-03-10 02:30:00.000",options));

	options.zone = "Australia/Sydney";
	options.format = "%FT%T%Ez";
	CHECK(since_epoch_to_datetime(2178705600000,options) == "2039-01-15T23:00:00.000+11:00");
	CHECK(since_epoch_to_datetime(2194344000000,options) == "2039-07-15T22:00:00.000+10:00");

	options.zone = "Invalid/Zone";
	CHECK_THROWS(since_epoch_to_datetime(0,options));
}

TEST_CASE(SUITE("DateTime format directives"))
{
	const auto instant = msSinceEpoch_t{1705320000123};
	DateTimeOptions options;
	options.format = "%%z %F %T %z %Ez %Z";

	CHECK(since_epoch_to_datetime(instant,options) == "%z 2024-01-15 12:00:00.123 +0000 +00:00 UTC");

	options.zone = "+05:45";
	CHECK(since_epoch_to_datetime(instant,options) == "%z 2024-01-15 17:45:00.123 +0545 +05:45 +05:45");

	options.zone = "America/New_York";
	options.format = "%Z";
	const auto abbreviation = since_epoch_to_datetime(instant,options);
	options.format = "%%z %F %T %z %Ez %Z";
	CHECK(since_epoch_to_datetime(instant,options) == "%z 2024-01-15 07:00:00.123 -0500 -05:00 " + abbreviation);

	options.format = "%F %T %z";
	CHECK(datetime_to_since_epoch("2024-01-15 07:00:00.123 -0500",options) == instant);
	CHECK_THROWS(datetime_to_since_epoch("2024-01-15 07:00:00.123 -0400",options));

	options.zone = "UTC";
	options.format = "%F %T %%z";
	CHECK(datetime_to_since_epoch("2024-01-15 12:00:00.123 %z",options) == instant);

	#ifndef _WIN32
	options.zone = "Africa/Monrovia";
	options.format = "%F %T %%z";
	CHECK(since_epoch_to_datetime(31536000000,options) == "1970-12-31 23:15:30.000 %z");
	options.format = "%F %T %z";
	CHECK_THROWS(since_epoch_to_datetime(31536000000,options));
	#endif
}

TEST_CASE(SUITE("DateTime parses up to 9 fractional digits, truncated to milliseconds"))
{
	const auto instant = msSinceEpoch_t{1700000000123}; //2023-11-14T22:13:20.123Z
	const auto whole = msSinceEpoch_t{1700000000000};

	DateTimeOptions options;
	options.zone = "UTC";
	options.format = "%Y-%m-%dT%H:%M:%SZ";

	//none, or any number up to 9 (so there's a literal Z after them, for a format that's written and read with the same pattern)
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20Z",options) == whole);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.5Z",options) == whole+500);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.12Z",options) == whole+120);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123Z",options) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.1234Z",options) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456Z",options) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456789Z",options) == instant);
	CHECK_THROWS(datetime_to_since_epoch("2023-11-14T22:13:20.1234567890Z",options));
	CHECK_THROWS(datetime_to_since_epoch("2023-11-14T22:13:20.12x4Z",options));

	//the years outside what a time in nanoseconds has (1677 to 2262) are read correctly, or are errors, and don't wrap
	CHECK(datetime_to_since_epoch("3000-01-01T00:00:00Z",options) == 32503680000000ULL);
	CHECK(datetime_to_since_epoch("9999-12-31T23:59:59.999999999Z",options) == 253402300799999ULL);
	CHECK_THROWS(datetime_to_since_epoch("1600-01-01T00:00:00Z",options));
	CHECK_THROWS(datetime_to_since_epoch("2023-13-14T22:13:20Z",options));

	//it truncates, it doesn't round
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.999999999Z",options) == whole+999);
	CHECK(datetime_to_since_epoch("1970-01-01T00:00:00.000999Z",options) == 0);
	//(and what's before the epoch still isn't allowed)
	CHECK_THROWS(datetime_to_since_epoch("1969-12-31T23:59:59.999999Z",options));

	//the same for %T, with an offset
	options.format = "%FT%T%Ez";
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456+00:00",options) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456789+00:00",options) == instant);
	options.zone = "+05:45"; //(an offset in the text has to match the zone)
	CHECK(datetime_to_since_epoch("2023-11-15T03:58:20.999999+05:45",options) == whole+999);
	options.zone = "-05:00";
	CHECK(datetime_to_since_epoch("2023-11-14T17:13:20.123456-05:00",options) == instant);

	//and for the default options (RFC 3339 in UTC, which also accepts Z)
	const DateTimeOptions defaults;
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456Z",defaults) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123456+00:00",defaults) == instant);
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20Z",defaults) == whole);

	//with a named zone
	options.zone = "America/New_York";
	options.format = "%F %T";
	CHECK(datetime_to_since_epoch("2023-11-14 17:13:20.123456",options) == instant);

	//formatting is unchanged: always milliseconds
	options.zone = "UTC";
	options.format = "%Y-%m-%dT%H:%M:%SZ";
	CHECK(since_epoch_to_datetime(instant,options) == "2023-11-14T22:13:20.123Z");
	//(A %S also reads a time that has no fraction. %OS isn't tested: whether it can be read depends on the C++ standard library)
	options.format = "%Y-%m-%dT%H:%M:%SZ";
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20Z",options) == whole);

	//the legacy style (%e) is a separate path, and still wants exactly 3 digits at the end
	const std::string legacy = "%Y-%m-%dT%H:%M:%S.%e";
	CHECK(datetime_to_since_epoch("2023-11-14T22:13:20.123",legacy,true) == instant);
	CHECK_THROWS(datetime_to_since_epoch("2023-11-14T22:13:20.123456",legacy,true));
}

TEST_CASE(SUITE("DateTime legacy formats"))
{
	const auto instant = msSinceEpoch_t{1784118896123};
	const std::string pattern = "%Y-%m-%d %H:%M:%S.%e";

	CHECK(since_epoch_to_datetime(instant,pattern,true) == "2026-07-15 12:34:56.123");
	CHECK(datetime_to_since_epoch("2026-07-15 12:34:56.123",pattern,true) == instant);
	CHECK(since_epoch_to_datetime(instant,"%T.%e %%e",true) == "12:34:56.123 %e");
	CHECK(since_epoch_to_datetime(instant,"prefix {%Y}",true) == "prefix {2026}");

	CHECK_THROWS(datetime_to_since_epoch("2026-02-30 12:34:56.123",pattern,true));
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15 12:34:56.1x3",pattern,true));
	CHECK_THROWS(datetime_to_since_epoch("2026-07-15 12:34:56.123junk",pattern,true));
	CHECK(datetime_to_since_epoch("2026-07-15 12:34:56 %e","%Y-%m-%d %H:%M:%S %%e",true) == instant-123);

	CHECK_THROWS(since_epoch_to_datetime(std::numeric_limits<msSinceEpoch_t>::max(),pattern,true));
	CHECK(since_epoch_to_datetime(253402300800000,pattern,true) == "10000-01-01 00:00:00.000");
	CHECK_THROWS(since_epoch_to_datetime(253402300800000,DateTimeOptions{}));

	DateTimeOptions edge;
	edge.zone = "+01:00";
	CHECK_THROWS(since_epoch_to_datetime(253402300799999,edge));
}

template<class Clock>
void CheckFileClockConversion(typename Clock::time_point value)
{
	if constexpr(requires { Clock::to_sys(value); Clock::from_sys(Clock::to_sys(value)); })
	{
		const auto sys = Clock::to_sys(value);
		CHECK(fs_to_sys_time_point(value) == std::chrono::time_point_cast<std::chrono::system_clock::duration>(sys));
		CHECK(sys_to_fs_time_point(std::chrono::time_point_cast<std::chrono::system_clock::duration>(sys)) ==
			std::chrono::time_point_cast<typename Clock::duration>(Clock::from_sys(std::chrono::time_point_cast<std::chrono::system_clock::duration>(sys))));
	}
}

TEST_CASE(SUITE("FileSystemTime - known instants"))
{
	using namespace std::chrono;
	using FileClock = std::filesystem::file_time_type::clock;

	const std::vector<system_clock::time_point> instants = {
		time_point_cast<system_clock::duration>(sys_days{year{1960}/January/1} + microseconds{123456}),
		time_point_cast<system_clock::duration>(sys_days{year{1970}/January/1}),
		time_point_cast<system_clock::duration>(sys_days{year{2016}/December/31} + 23h + 59min + 59s + 500ms),
		time_point_cast<system_clock::duration>(sys_days{year{2017}/January/1} + 500ms),
		time_point_cast<system_clock::duration>(sys_days{year{2039}/July/15} + microseconds{654321})
	};

	for(const auto& instant : instants)
	{
		const auto file_time = sys_to_fs_time_point(instant);
		CHECK(fs_to_sys_time_point(file_time) == instant);

		#ifdef ODC_TEST_CLOCK_CAST
		const auto expected_file = time_point_cast<FileClock::duration>(clock_cast<FileClock>(instant));
		const auto expected_sys = time_point_cast<system_clock::duration>(clock_cast<system_clock>(file_time));
		CHECK(file_time == expected_file);
		CHECK(fs_to_sys_time_point(file_time) == expected_sys);
		#else
		CheckFileClockConversion<FileClock>(file_time);
		#endif
	}
}

TEST_CASE(SUITE("FileSystemTime"))
{
	const std::string fname("fstimetestfile");
	std::ofstream fout(fname);
	fout<<'\0';

	auto sys_now = std::chrono::system_clock::now();
	auto fs_now = std::filesystem::last_write_time(std::filesystem::path(fname));
	CheckFileClockConversion<std::filesystem::file_time_type::clock>(fs_now);
	{
		auto fs_to_sys = fs_to_sys_time_point(fs_now);
		auto diff = std::chrono::round<std::chrono::milliseconds>(sys_now - fs_to_sys).count();

		INFO("System time: " << since_epoch_to_datetime(std::chrono::round<std::chrono::milliseconds>(sys_now).time_since_epoch().count()));
		INFO("Converted Filesystem time: " << since_epoch_to_datetime(std::chrono::round<std::chrono::milliseconds>(fs_to_sys).time_since_epoch().count()));

		CHECK(diff < 200);
	}
	{
		auto sys_to_fs = sys_to_fs_time_point(sys_now);
		auto diff = std::chrono::round<std::chrono::milliseconds>(fs_now - sys_to_fs).count();

		CHECK(diff < 200);
	}
}

TEST_CASE(SUITE("CRC16"))
{
	std::map<uint16_t,std::vector<uint8_t>> test_data =
	{
		{
			//result
			0x313E,
			//data
			{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}
		},
		{
			//result
			0x798A,
			//data
			{0x64,0x66,0x67,0x68,0x64,0x68,0x6b,0x6a,
			 0x64,0x67,0x68,0x6b,0x34,0x75,0x35,0x36,
			 0x75,0x23,0x24,0x5e,0x24,0x25,0x26,0x2a}
		},
		{
			//result
			0x453C,
			//data
			{0x33,0x34,0x77,0x65,0x72,0x67,0x65,0x23,
			 0x24,0x5e,0x2a,0x25,0x24,0x26,0x2a,0x67,
			 0x64,0x68,0x64,0x66,0x34,0x33,0x77,0x36,
			 0x24,0x25,0x5e,0x26,0x5e}
		},
		{
			//result
			0x91F3,
			//data
			{0x24,0x25,0x5e,0x64,0x68,0x74,0x37,0x34,
			 0x64,0x72,0x67,0x68}
		},
		{
			//result
			0x29B1,
			//data
			{0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,
			 0x39 }
		},
	};
	for(auto& [expected_result,data] : test_data)
	{
		auto result = crc_ccitt(data.data(),data.size());
		CAPTURE(data);
		CHECK(result == expected_result);
	}
	std::vector<uint8_t> data = {0x64,0x66,0x67,0x69,0x6a,0x23,0x24,0x5e,0x26,0x2a,0x29,0x40,0x2b,0x7c};
	auto result = crc_ccitt(data.data(),data.size(),0,0x8005);
	CAPTURE(data);
	CHECK(result == 0xAFC1);
}

TEST_CASE(SUITE("MergeJsonConf"))
{
	std::string inherits_json_str = R"001(
	{
		"MasterAddr" : 0,
		"OutstationAddr" : 1,
		"CommsPoint" : {"FailValue" : true}
		"Analogs" : {},
	})001";
	std::string base_json_str = R"001(
	{
		"ConfigVersion" : "1.0",
		"Binaries" : [{"Index": 0},{"Index": 1}],
		"Analogs" : [{"Range" : {"Start" : 0, "Stop" : 5}}],
		"CommsPoint" :
		{
			"Index" : 100,
			"FailValue" : false,
			"RideThroughTimems" : 10000
		}
	})001";
	std::string overrides_json_str = R"001(
	{
		"Binaries" : [{"Index": 0, "Name": "I have a name!"},{"Index": 3}],
		"Analogs" : [{"Index": 2}],
		"CommsPoint" : {"HeartBeatTimems" : 30000}
	})001";

	std::string expected_json_str = R"001(
	{
		"ConfigVersion" : "1.0",
		"MasterAddr" : 0,
		"OutstationAddr" : 1,
		"Binaries" : [{"Index": 0, "Name": "I have a name!"},{"Index": 1},{"Index": 3}],
		"Analogs" : [{"Range" : {"Start" : 0, "Stop" : 5}},{"Index": 2}],
		"CommsPoint" :
		{
			"Index" : 100,
			"FailValue" : false,
			"RideThroughTimems" : 10000,
			"HeartBeatTimems" : 30000
		}
	})001";

	//parse the string into Json::Values
	Json::CharReaderBuilder builder;
	Json::Value inherits_json, base_json, overrides_json, expected_json;
	std::istringstream inherits_iss(inherits_json_str);
	std::istringstream base_iss(base_json_str);
	std::istringstream overrides_iss(overrides_json_str);
	std::istringstream expected_iss(expected_json_str);
	Json::parseFromStream(builder, inherits_iss, &inherits_json, nullptr);
	Json::parseFromStream(builder, base_iss, &base_json, nullptr);
	Json::parseFromStream(builder, overrides_iss, &overrides_json, nullptr);
	Json::parseFromStream(builder, expected_iss, &expected_json, nullptr);

	Json::Value merged_json = inherits_json;
	MergeJsonConf(merged_json, base_json);
	MergeJsonConf(merged_json, overrides_json);

	// Check the merged result
	CHECK(merged_json == expected_json);
}

TEST_CASE(SUITE("extract_delimited_string(istream&,string&) - single delimiter char"))
{
	{
		std::stringstream ss("\"hello world\" trailing");
		std::string extracted;
		CHECK(extract_delimited_string(ss,extracted));
		CHECK(extracted == "hello world");
		std::string rest;
		ss >> rest;
		CHECK(rest == "trailing");
	}
	{
		//any repeated character can act as a delimiter pair, not just quote marks
		std::stringstream ss("XhelloX");
		std::string extracted;
		CHECK(extract_delimited_string(ss,extracted));
		CHECK(extracted == "hello");
	}
	{
		//no closing delimiter - should fail and leave the stream position unchanged
		std::stringstream ss("\"unterminated");
		std::string extracted;
		const auto pos_before = ss.tellg();
		CHECK_FALSE(extract_delimited_string(ss,extracted));
		CHECK(ss.tellg() == pos_before);
	}
	{
		//genuinely empty/exhausted stream
		std::stringstream ss("");
		std::string extracted;
		CHECK_FALSE(extract_delimited_string(ss,extracted));
	}
}

TEST_CASE(SUITE("extract_delimited_string(delims,istream&,string&) - words and quoted strings"))
{
	{
		//plain unquoted word
		std::stringstream ss("foo");
		std::string extracted;
		CHECK(extract_delimited_string("\"'`",ss,extracted));
		CHECK(extracted == "foo");
	}
	{
		//sequence of unquoted words
		std::stringstream ss("foo bar baz");
		std::vector<std::string> results;
		std::string val;
		while(extract_delimited_string("\"'`",ss,val))
		{
			results.push_back(val);
			REQUIRE(results.size() <= 10); //guard against a regression looping forever
		}
		REQUIRE(results.size() == 3);
		CHECK(results[0] == "foo");
		CHECK(results[1] == "bar");
		CHECK(results[2] == "baz");
	}
	{
		//each supported quote-style delimiter
		std::stringstream ss(R"("double quoted" 'single quoted' `backtick quoted`)");
		std::vector<std::string> results;
		std::string val;
		while(extract_delimited_string("\"'`",ss,val))
		{
			results.push_back(val);
			REQUIRE(results.size() <= 10);
		}
		REQUIRE(results.size() == 3);
		CHECK(results[0] == "double quoted");
		CHECK(results[1] == "single quoted");
		CHECK(results[2] == "backtick quoted");
	}
	{
		//mixed quoted and unquoted tokens, as used for WebUI/ConsoleUI command args
		std::stringstream ss("'abc' def \"ghi jkl\"");
		std::vector<std::string> results;
		std::string val;
		while(extract_delimited_string("\"'`",ss,val))
		{
			results.push_back(val);
			REQUIRE(results.size() <= 10);
		}
		REQUIRE(results.size() == 3);
		CHECK(results[0] == "abc");
		CHECK(results[1] == "def");
		CHECK(results[2] == "ghi jkl");
	}
	{
		//genuinely empty/exhausted stream
		std::stringstream ss("");
		std::string val;
		CHECK_FALSE(extract_delimited_string("\"'`",ss,val));
	}
	{
		//once exhausted, repeated calls must keep returning false forever -
		//never get stuck returning true with an empty string
		std::stringstream ss("onlyword");
		std::string val;
		CHECK(extract_delimited_string("\"'`",ss,val));
		CHECK(val == "onlyword");
		for(int i = 0; i < 5; ++i)
			CHECK_FALSE(extract_delimited_string("\"'`",ss,val));
	}
}

TEST_CASE(SUITE("extract_delimited_string - fail-but-not-eof"))
{
	std::stringstream empty_src("");
	std::stringstream args;
	args << empty_src.rdbuf();

	//Confirm the precondition this test is actually exercising: failbit set, eofbit NOT set.
	REQUIRE(args.fail());
	REQUIRE_FALSE(args.eof());

	std::string val;
	CHECK_FALSE(extract_delimited_string("\"'`",args,val));
	CHECK(val.empty());
}













TEST_CASE(SUITE("make_shared shares what every asio_service factory makes"))
{
	auto ios = odc::asio_service::Get();
	//(a link error here is a type that needs adding to the list in asio.cpp)
	CHECK(odc::make_shared(ios->make_strand()));
	CHECK(odc::make_shared(ios->make_work()));
	CHECK(odc::make_shared(ios->make_steady_timer()));
	CHECK(odc::make_shared(ios->make_tcp_resolver()));
	CHECK(odc::make_shared(ios->make_tcp_socket()));
	CHECK(odc::make_shared(ios->make_tcp_acceptor()));
	CHECK(odc::make_shared(ios->make_udp_resolver()));
	CHECK(odc::make_shared(ios->make_udp_socket()));
}
