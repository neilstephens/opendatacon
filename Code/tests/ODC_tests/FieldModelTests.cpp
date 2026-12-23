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
 * FieldModelTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * FieldModelTests.cpp
 *
 *  Placeholders, value conversions, the conversion registry, and the parts of payloads and quality.
 */

#include "../TranslationTestHelpers.h"
#include <opendatacon/FieldModel.h>
#include <catch.hpp>
#include <clocale>
#include <cmath>
#include <limits>

using namespace odc;
using namespace odctest;

#define SUITE(name) "FieldModelTestSuite - " name

namespace
{
Value Convert(const Value& in, FieldType to, OnRangeError pol = OnRangeError::Error)
{
	Value out;
	auto res = ConvertValue(in, to, out, pol, ConvContext{});
	INFO(res.Message);
	REQUIRE(res.Ok());
	return out;
}

ConvResult TryConvert(const Value& in, FieldType to, OnRangeError pol = OnRangeError::Error)
{
	Value out;
	return ConvertValue(in, to, out, pol, ConvContext{});
}

std::shared_ptr<const ICompiledConversion> Compile(const std::string& name, const std::string& options, OnRangeError pol = OnRangeError::Error, std::string* error = nullptr)
{
	auto type = ConversionRegistry::Find(name);
	REQUIRE(type);
	ConversionSpec spec;
	spec.Options = ParseJSON(options);
	spec.Policy = pol;
	std::string err;
	auto conv = type->Compile(spec, err);
	if(error)
		*error = err;
	else
		INFO(err);
	if(!error)
		REQUIRE(conv);
	return conv;
}

Value Write(const std::shared_ptr<const ICompiledConversion>& c, const Value& in)
{
	Value out;
	auto res = c->Write(in, out);
	INFO(res.Message);
	REQUIRE(res.Ok());
	return out;
}
Value Read(const std::shared_ptr<const ICompiledConversion>& c, const Value& in)
{
	Value out;
	auto res = c->Read(in, out);
	INFO(res.Message);
	REQUIRE(res.Ok());
	return out;
}
}

TEST_CASE(SUITE("placeholders"))
{
	auto p = ParsePlaceholder("<INDEX>");
	REQUIRE(p);
	CHECK(p->Kind == FieldKind::Index);
	CHECK(p->Text() == "<INDEX>");

	p = ParsePlaceholder("<PAYLOAD:OnTimeMs>");
	REQUIRE(p);
	CHECK(p->Kind == FieldKind::PayloadPart);
	CHECK(p->Name == "OnTimeMs");
	CHECK(p->Text() == "<PAYLOAD:OnTimeMs>");

	for(const char* text : {"<EVENTTYPE>", "<PAYLOAD>", "<TIMESTAMP>", "<QUALITY>", "<QUALITY:ONLINE>", "<SOURCEPORT>", "<SENDERNAME>",
	                        "<POINT:Name>", "<PARAM:Site>", "<DYN:seq>", "<NOW>", "<UUID>", "<ITEMS>", "<ITEMCOUNT>"})
	{
		auto ref = ParsePlaceholder(text);
		REQUIRE(ref);
		CHECK(ref->Text() == text);
	}

	//not placeholders
	for(const char* text : {"INDEX", "<index>", "<INDEX:x>", "<POINT>", "<POINT:>", "<>", "<html>", "<EVENTTYPE_RAW>", "<DATETIME>", "<PAYLOAD_STRING>", "<INDEX", "x<INDEX>"})
		CHECK_FALSE(ParsePlaceholder(text));

	CHECK(IsBuiltInPlaceholderName("INDEX"));
	CHECK(IsBuiltInPlaceholderName("PAYLOAD"));
	CHECK_FALSE(IsBuiltInPlaceholderName("DATETIME"));
	CHECK_FALSE(IsBuiltInPlaceholderName("MYALIAS"));
}

TEST_CASE(SUITE("static fields and scope"))
{
	auto ref = [](const char* text){ return *ParsePlaceholder(text); };
	for(auto lookup : {SourceLookupMethod::None, SourceLookupMethod::SenderName, SourceLookupMethod::SourcePort})
	{
		for(const char* st : {"<EVENTTYPE>", "<INDEX>", "<POINT:x>", "<PARAM:x>"})
			CHECK(ref(st).IsStatic(lookup));
		for(const char* dyn : {"<TIMESTAMP>", "<PAYLOAD>", "<PAYLOAD:Code>", "<QUALITY>", "<QUALITY:ONLINE>", "<DYN:x>", "<NOW>", "<UUID>"})
			CHECK_FALSE(ref(dyn).IsStatic(lookup));
	}
	CHECK(ref("<SENDERNAME>").IsStatic(SourceLookupMethod::SenderName));
	CHECK_FALSE(ref("<SENDERNAME>").IsStatic(SourceLookupMethod::SourcePort));
	CHECK(ref("<SOURCEPORT>").IsStatic(SourceLookupMethod::SourcePort));
	CHECK_FALSE(ref("<SOURCEPORT>").IsStatic(SourceLookupMethod::None));

	for(const char* item : {"<EVENTTYPE>", "<INDEX>", "<PAYLOAD>", "<PAYLOAD:Code>", "<TIMESTAMP>", "<QUALITY>", "<POINT:x>", "<SOURCEPORT>", "<SENDERNAME>"})
		CHECK(ref(item).IsItemField());
	for(const char* envelope : {"<PARAM:x>", "<DYN:x>", "<NOW>", "<UUID>", "<ITEMS>", "<ITEMCOUNT>"})
		CHECK_FALSE(ref(envelope).IsItemField());
}

TEST_CASE(SUITE("converting numbers"))
{
	CHECK(Convert(int64_t(5), FieldType::UInt) == Value(uint64_t(5)));
	CHECK(Convert(uint64_t(5), FieldType::Int) == Value(int64_t(5)));
	CHECK(Convert(2.0, FieldType::Int) == Value(int64_t(2)));
	CHECK(Convert(2.9, FieldType::Int) == Value(int64_t(2))); //truncated
	CHECK(Convert(int64_t(3), FieldType::Double) == Value(3.0));
	CHECK(Convert(true, FieldType::Int) == Value(int64_t(1)));
	CHECK(Convert(false, FieldType::UInt) == Value(uint64_t(0)));
	CHECK(Convert(0.25, FieldType::Float) == Value(0.25f));

	//text is parsed
	CHECK(Convert(std::string("42"), FieldType::Int) == Value(int64_t(42)));
	CHECK(Convert(std::string("-42"), FieldType::Int) == Value(int64_t(-42)));
	CHECK(Convert(std::string("2.5"), FieldType::Double) == Value(2.5));
	CHECK(Convert(std::string("17"), FieldType::Double) == Value(17.0));
	CHECK_FALSE(TryConvert(std::string("abc"), FieldType::Int).Ok());
	CHECK_FALSE(TryConvert(std::string("12abc"), FieldType::Int).Ok());
	CHECK_FALSE(TryConvert(std::string(""), FieldType::Int).Ok());
	CHECK_FALSE(TryConvert(std::string("-1"), FieldType::UInt).Ok());

	//absent stays absent
	CHECK(IsAbsent(Convert(Value(), FieldType::Int)));
	//anything stays as it is
	CHECK(Convert(std::string("x"), FieldType::Any) == Value(std::string("x")));
}

TEST_CASE(SUITE("numbers as text are the shortest that read back the same, in any locale"))
{
	ConvContext cc;
	CHECK(ValueToText(0.1 + 0.2, cc) == "0.30000000000000004");
	CHECK(ValueToText(1.0, cc) == "1");
	CHECK(ValueToText(-123456789.125, cc) == "-123456789.125");
	CHECK(ValueToText(0.1f, cc) == "0.1");
	CHECK(ValueToText(int64_t(-5), cc) == "-5");
	//(a small number isn't rounded to 0, as it was with 6 decimal places)
	CHECK(ValueToText(1e-7, cc).find("e-07") != std::string::npos);

	auto check_all = [&]
			     {
				     for(const double d : {0.1, 1.0 / 3.0, 1e-7, 123456789.123456789, -2.5e300, 2.2250738585072014e-308})
					     CHECK(Convert(ValueToText(d, cc), FieldType::Double) == Value(d));
			     };
	check_all();
	//(text in the subnormal range, below 2.2e-308, is out of range for the stream that reads it)
	CHECK_FALSE(TryConvert(std::string("5e-324"), FieldType::Double).Ok());
	//a locale where the decimal point is a comma, if the system has one
	const std::string saved = setlocale(LC_NUMERIC, nullptr);
	for(const char* name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8"})
		if(setlocale(LC_NUMERIC, name))
		{
			INFO(name);
			CHECK(ValueToText(2.5, cc) == "2.5");
			check_all();
			CHECK(Convert(std::string("2.5"), FieldType::Double) == Value(2.5));
			break;
		}
	setlocale(LC_NUMERIC, saved.c_str());
}

TEST_CASE(SUITE("converting out of range numbers"))
{
	const Value big = uint64_t(std::numeric_limits<uint64_t>::max());
	const Value negative = int64_t(-5);
	const Value nan = std::nan("");

	SECTION("Error")
	{
		auto res = TryConvert(big, FieldType::Int);
		CHECK(res.Code == ConvResult::Status::RangeError);
		CHECK(TryConvert(negative, FieldType::UInt).Code == ConvResult::Status::RangeError);
		CHECK(TryConvert(nan, FieldType::Int).Code == ConvResult::Status::RangeError);
		CHECK(TryConvert(1e30, FieldType::Int).Code == ConvResult::Status::RangeError);
		CHECK(TryConvert(1e300, FieldType::Float).Code == ConvResult::Status::RangeError);
		CHECK(TryConvert(-1.0, FieldType::UInt).Code == ConvResult::Status::RangeError);
		//a double can have NaN and infinity
		CHECK(TryConvert(nan, FieldType::Double).Ok());
		CHECK(TryConvert(std::numeric_limits<double>::infinity(), FieldType::Double).Ok());
	}
	SECTION("Clamp")
	{
		auto res = TryConvert(big, FieldType::Int, OnRangeError::Clamp);
		CHECK(res.Ok());
		CHECK_FALSE(res.Message.empty()); //a warning
		CHECK(Convert(big, FieldType::Int, OnRangeError::Clamp) == Value(std::numeric_limits<int64_t>::max()));
		CHECK(Convert(negative, FieldType::UInt, OnRangeError::Clamp) == Value(uint64_t(0)));
		CHECK(Convert(-1e30, FieldType::Int, OnRangeError::Clamp) == Value(std::numeric_limits<int64_t>::min()));
		CHECK(Convert(1e300, FieldType::Float, OnRangeError::Clamp) == Value(std::numeric_limits<float>::max()));
	}
	SECTION("Default")
	{
		auto res = TryConvert(big, FieldType::Int, OnRangeError::Default);
		CHECK(res.Ok());
		CHECK_FALSE(res.Message.empty());
		CHECK(Convert(big, FieldType::Int, OnRangeError::Default) == Value(int64_t(0)));
	}
}

TEST_CASE(SUITE("converting booleans, text and bytes"))
{
	CHECK(Convert(std::string("true"), FieldType::Bool) == Value(true));
	CHECK(Convert(std::string("TRUE"), FieldType::Bool) == Value(true));
	CHECK(Convert(std::string("0"), FieldType::Bool) == Value(false));
	CHECK_FALSE(TryConvert(std::string("maybe"), FieldType::Bool).Ok());
	CHECK(Convert(int64_t(7), FieldType::Bool) == Value(true));
	CHECK(Convert(0.0, FieldType::Bool) == Value(false));

	ConvContext cc;
	CHECK(ValueToText(true, cc) == "1");
	CHECK(ValueToText(false, cc) == "0");
	CHECK(ValueToText(int64_t(-3), cc) == "-3");
	CHECK(ValueToText(uint64_t(3), cc) == "3");
	CHECK(ValueToText(230.5, cc) == "230.5"); //the shortest text that reads back the same
	CHECK(ValueToText(std::string("abc"), cc) == "abc");
	CHECK(ValueToText(Value(), cc) == "");
	CHECK(ValueToText(TimeValue{1700000000123}, cc) == "1700000000123");

	Bytes bytes = {0x01, 0xAB, 0xFF};
	cc.OctetStrings = DataToStringMethod::Hex;
	CHECK(ValueToText(bytes, cc) == "01abff");
	cc.OctetStrings = DataToStringMethod::Base64;
	CHECK(ValueToText(bytes, cc) == "Aav/");
	cc.OctetStrings = DataToStringMethod::Raw;
	CHECK(ValueToText(bytes, cc) == std::string("\x01\xAB\xFF"));

	CHECK(Convert(std::string("ab"), FieldType::Bytes) == Value(Bytes{'a', 'b'}));
	CHECK_FALSE(TryConvert(int64_t(1), FieldType::Bytes).Ok());
	CHECK(Convert(int64_t(5), FieldType::Text) == Value(std::string("5")));
}

TEST_CASE(SUITE("converting enumerated values and times"))
{
	auto name = [](const Value& v){ return ValueToText(v, ConvContext{}); };

	auto et = Convert(std::string("Analog"), FieldType::EventType);
	CHECK(std::get<EnumValue>(et).Num == static_cast<uint64_t>(EventType::Analog));
	CHECK(name(et) == "Analog");
	CHECK(std::get<EnumValue>(Convert(int64_t(3), FieldType::EventType)).Num == 3);
	CHECK(std::get<EnumValue>(Convert(std::string("3"), FieldType::EventType)).Num == 3);
	CHECK_FALSE(TryConvert(std::string("Nonsense"), FieldType::EventType).Ok());
	CHECK_FALSE(TryConvert(int64_t(0), FieldType::EventType).Ok());
	CHECK_FALSE(TryConvert(int64_t(500), FieldType::EventType).Ok());

	CHECK(name(Convert(std::string("LATCH_ON"), FieldType::ControlCode)) == "LATCH_ON");
	CHECK(name(Convert(int64_t(3), FieldType::ControlCode)) == "PULSE_ON");
	CHECK_FALSE(TryConvert(std::string("TOGGLE"), FieldType::ControlCode).Ok());
	CHECK(name(Convert(std::string("SUCCESS"), FieldType::CommandStatus)) == "SUCCESS");
	CHECK(name(Convert(int64_t(4), FieldType::CommandStatus)) == "NOT_SUPPORTED");
	CHECK(name(Convert(std::string("CONNECTED"), FieldType::ConnectState)) == "CONNECTED");

	auto q = Convert(std::string("|ONLINE|RESTART|"), FieldType::QualityFlags);
	CHECK(std::get<EnumValue>(q).Num == 3);
	CHECK(name(q) == "|ONLINE|RESTART|");
	CHECK(std::get<EnumValue>(Convert(int64_t(5), FieldType::QualityFlags)).Num == 5);

	//an enumerated value is a number to a number
	CHECK(Convert(q, FieldType::Int) == Value(int64_t(3)));
	CHECK(Convert(et, FieldType::UInt) == Value(uint64_t(3)));

	auto t = Convert(int64_t(1700000000123), FieldType::Time);
	CHECK(std::get<TimeValue>(t).Ms == 1700000000123);
	CHECK(Convert(TimeValue{5}, FieldType::Int) == Value(int64_t(5)));
	CHECK_FALSE(TryConvert(true, FieldType::Time).Ok());

	CHECK(EventTypeFromValue(std::string("Binary")) == EventType::Binary);
	CHECK(EventTypeFromValue(int64_t(1)) == EventType::Binary);
	CHECK_FALSE(EventTypeFromValue(std::string("x")));
}

TEST_CASE(SUITE("the registry"))
{
	for(const char* name : {"Number", "Integer", "Boolean", "Text", "Bytes", "Float32", "Float64", "Int32Bits", "DateTime", "Scale", "Map", "google.protobuf.Timestamp"})
		CHECK(ConversionRegistry::Find(name));
	CHECK_FALSE(ConversionRegistry::Find("Nothing"));
	CHECK_FALSE(ConversionRegistry::Find("DATETIME"));

	//a conversion that a library adds, by name. A name that's taken is an error.
	auto type = ConversionRegistry::FromFunctions("Test.Negate", [](const ConversionSpec&, std::string&)
		{
			struct Negate: ICompiledConversion
			{
				ConvResult Write(const Value& in, Value& out) const override { return ConvertValue(in, FieldType::Double, out, OnRangeError::Error, {}).Ok() ? (out = -std::get<double>(out), ConvResult()) : ConvResult::Fail("not a number"); }
				ConvResult Read(const Value& in, Value& out) const override { return Write(in, out); }
			};
			return std::make_shared<Negate>();
		});
	ConversionRegistry::Register(type);
	CHECK(ConversionRegistry::Find("Test.Negate"));
	CHECK_THROWS(ConversionRegistry::Register(type));
	CHECK_THROWS(ConversionRegistry::Register(ConversionRegistry::Find("Scale")));

	//and it's used like the built in ones
	SerialiserHarness ser(R"({"Type": "JSON", "Item": {"v": {"$Field": "<PAYLOAD>", "$As": "Test.Negate"}}})");
	CHECK(ser.Serialise(MakeAnalog(1, 2.5)) == R"({"v":-2.5})");
	CHECK_THROWS_WITH(SerialiserHarness(R"({"Type": "JSON", "Item": {"v": {"$Field": "<PAYLOAD>", "$As": "Test.Nothing"}}})"), Catch::Contains("Test.Nothing"));
}

TEST_CASE(SUITE("conversion: types"))
{
	auto integer = Compile("Integer", "{}");
	CHECK(Write(integer, 2.9) == Value(int64_t(2)));
	CHECK(Write(integer, EnumValue{EnumValue::Kind::EventType, 3}) == Value(int64_t(3)));
	CHECK(Read(integer, std::string("12")) == Value(int64_t(12)));
	CHECK(Read(integer, int64_t(12)) == Value(int64_t(12)));
	CHECK(IsAbsent(Write(integer, Value())));

	auto text = Compile("Text", "{}");
	CHECK(Write(text, 5.5) == Value(std::string("5.5")));
	CHECK(Write(text, EnumValue{EnumValue::Kind::EventType, 3}) == Value(std::string("Analog")));

	auto number = Compile("Number", "{}");
	CHECK(Write(number, true) == Value(uint64_t(1)));
	CHECK(Write(number, EnumValue{EnumValue::Kind::QualityFlags, 5}) == Value(uint64_t(5)));
	CHECK(Write(number, 1.5) == Value(1.5));
	CHECK(Write(number, int64_t(-1)) == Value(int64_t(-1)));
	CHECK(Write(number, std::string("7")) == Value(int64_t(7)));
	CHECK(Write(number, std::string("7.5")) == Value(7.5));

	auto f32 = Compile("Float32", "{}");
	CHECK(Write(f32, 0.5) == Value(0.5f));
	auto f64 = Compile("Float64", "{}");
	CHECK(Write(f64, int64_t(2)) == Value(2.0));
	auto boolean = Compile("Boolean", "{}");
	CHECK(Write(boolean, 1.0) == Value(true));

	//out of range, by the policy of the field
	auto clamp = Compile("Integer", "{}", OnRangeError::Clamp);
	CHECK(Write(clamp, 1e30) == Value(std::numeric_limits<int64_t>::max()));
	Value out;
	CHECK(integer->Write(Value(1e30), out).Code == ConvResult::Status::RangeError);
}

TEST_CASE(SUITE("conversion: Int32Bits"))
{
	auto c = Compile("Int32Bits", "{}");
	CHECK(Write(c, int64_t(5)) == Value(uint64_t(5)));
	CHECK(Write(c, int64_t(-1)) == Value(uint64_t(0xFFFFFFFFu)));
	CHECK(Write(c, -2.0) == Value(uint64_t(0xFFFFFFFEu)));
	CHECK(Write(c, int64_t(std::numeric_limits<int32_t>::min())) == Value(uint64_t(0x80000000u)));
	Value out;
	CHECK(c->Write(Value(int64_t(1) << 40), out).Code == ConvResult::Status::RangeError);

	//and back
	CHECK(Read(c, uint64_t(0xFFFFFFFFu)) == Value(int64_t(-1)));
	CHECK(Read(c, uint64_t(5)) == Value(int64_t(5)));
	CHECK(Read(c, int64_t(0x80000000u)) == Value(int64_t(std::numeric_limits<int32_t>::min())));

	auto clamp = Compile("Int32Bits", "{}", OnRangeError::Clamp);
	CHECK(Write(clamp, int64_t(1) << 40) == Value(uint64_t(0x7FFFFFFFu)));
}

TEST_CASE(SUITE("conversion: Scale"))
{
	auto c = Compile("Scale", R"({"Factor": 0.001})");
	CHECK(std::get<double>(Write(c, uint64_t(1500))) == Approx(1.5));
	CHECK(std::get<double>(Read(c, 1.5)) == Approx(1500.0));
	CHECK(IsAbsent(Write(c, Value())));

	std::string error;
	CHECK_FALSE(Compile("Scale", "{}", OnRangeError::Error, &error));
	CHECK(error.find("Factor") != std::string::npos);
	CHECK_FALSE(Compile("Scale", R"({"Factor": 0})", OnRangeError::Error, &error));
	CHECK_FALSE(Compile("Scale", R"({"Factor": "x"})", OnRangeError::Error, &error));
}

TEST_CASE(SUITE("conversion: Map"))
{
	auto c = Compile("Map", R"({"Map": {"LATCH_ON": "CLOSE", "LATCH_OFF": "OPEN", "PULSE_ON": "PULSE"}})");
	auto code = [](const char* n){ return Value(Convert(std::string(n), FieldType::ControlCode)); };
	CHECK(Write(c, code("LATCH_ON")) == Value(std::string("CLOSE")));
	CHECK(Write(c, code("PULSE_ON")) == Value(std::string("PULSE")));
	//reading is the reverse
	CHECK(Read(c, std::string("OPEN")) == Value(std::string("LATCH_OFF")));
	CHECK(Read(c, std::string("CLOSE")) == Value(std::string("LATCH_ON")));
	//an unmapped value is an error, with the policy that says so
	Value out;
	CHECK(c->Write(code("TRIP_PULSE_ON"), out).Code == ConvResult::Status::RangeError);
	CHECK(c->Read(std::string("TOGGLE"), out).Code == ConvResult::Status::RangeError);
	auto dflt = Compile("Map", R"({"Map": {"A": "x"}})", OnRangeError::Default);
	auto res = dflt->Write(std::string("B"), out);
	CHECK(res.Ok());
	CHECK(IsAbsent(out));
	CHECK_FALSE(res.Message.empty());

	//booleans, numbers and text on either side
	auto b = Compile("Map", R"({"Map": {"LATCH_ON": true, "LATCH_OFF": false}})");
	CHECK(Write(b, code("LATCH_ON")) == Value(true));
	CHECK(Write(b, code("LATCH_OFF")) == Value(false));
	CHECK(Read(b, true) == Value(std::string("LATCH_ON")));
	CHECK(Read(b, false) == Value(std::string("LATCH_OFF")));
	auto n = Compile("Map", R"({"Map": {"Float": 9, "Int32": 3, "Half": 1.5}})");
	CHECK(Write(n, std::string("Float")) == Value(int64_t(9)));
	CHECK(Write(n, std::string("Half")) == Value(1.5));
	CHECK(Read(n, int64_t(3)) == Value(std::string("Int32")));
	//a number from a message is text in the table, whatever the type that it has
	CHECK(Read(n, 9.0) == Value(std::string("Float")));

	//when several keys have the same value, an object doesn't say which one to read: it's an error, unless there's a MapRead
	std::string error;
	CHECK_FALSE(Compile("Map", R"({"Map": {"LATCH_ON": "CLOSE", "CLOSE_PULSE_ON": "CLOSE"}})", OnRangeError::Error, &error));
	CHECK(error.find("MapRead") != std::string::npos);
	auto chosen = Compile("Map", R"({"Map": {"LATCH_ON": "CLOSE", "CLOSE_PULSE_ON": "CLOSE"}, "MapRead": {"CLOSE": "LATCH_ON", "true": "LATCH_ON"}})");
	CHECK(Read(chosen, std::string("CLOSE")) == Value(std::string("LATCH_ON")));
	CHECK(Read(chosen, true) == Value(std::string("LATCH_ON")));
	CHECK(Write(chosen, std::string("CLOSE_PULSE_ON")) == Value(std::string("CLOSE")));

	//or a list of pairs, where the order counts: the first is read
	auto pairs = Compile("Map", R"({"Map": [["LATCH_ON", "CLOSE"], ["CLOSE_PULSE_ON", "CLOSE"], ["LATCH_OFF", "OPEN"]]})");
	REQUIRE(pairs);
	CHECK(Read(pairs, std::string("CLOSE")) == Value(std::string("LATCH_ON")));
	CHECK(Write(pairs, std::string("CLOSE_PULSE_ON")) == Value(std::string("CLOSE")));
	CHECK(Read(pairs, std::string("OPEN")) == Value(std::string("LATCH_OFF")));
	//a list for MapRead too, and a key can be a number
	auto numbers = Compile("Map", R"({"Map": [[1, "one"], [2, "two"]], "MapRead": [["one", 1], ["uno", 1]]})");
	REQUIRE(numbers);
	CHECK(Write(numbers, int64_t(2)) == Value(std::string("two")));
	CHECK(Read(numbers, std::string("uno")) == Value(int64_t(1)));
	CHECK_FALSE(Compile("Map", R"({"Map": [["A"]]})", OnRangeError::Error, &error));
	CHECK_FALSE(Compile("Map", R"({"Map": [["A", [1]]]})", OnRangeError::Error, &error));

	CHECK_FALSE(Compile("Map", "{}", OnRangeError::Error, &error));
	CHECK_FALSE(Compile("Map", R"({"Map": {"A": [1]}})", OnRangeError::Error, &error));
	CHECK_FALSE(Compile("Map", R"({"Map": {"A": 1}, "MapRead": 5})", OnRangeError::Error, &error));
}

TEST_CASE(SUITE("conversion: DateTime"))
{
	ConversionSpec spec;
	spec.Options = ParseJSON("{}");
	auto type = ConversionRegistry::Find("DateTime");
	std::string error;

	//the default is RFC 3339, in UTC
	auto c = type->Compile(spec, error);
	REQUIRE(c);
	CHECK(Write(c, TimeValue{1700000000123}) == Value(std::string("2023-11-14T22:13:20.123+00:00")));
	CHECK(Read(c, std::string("2023-11-14T22:13:20.123+00:00")) == Value(TimeValue{1700000000123}));
	CHECK(Read(c, std::string("2023-11-14T22:13:20+00:00")) == Value(TimeValue{1700000000000}));
	CHECK(Read(c, std::string("2023-11-14T23:13:20.5+01:00")) == Value(TimeValue{1700000000500}));
	//a number is a time
	CHECK(Write(c, uint64_t(1700000000123)) == Value(std::string("2023-11-14T22:13:20.123+00:00")));
	CHECK(IsAbsent(Write(c, Value())));

	//options of the field, over the codec's
	spec.Context.DateTime = DateTimeOptions{"UTC", "%FT%TZ", DateTimeFormatStyle::Chrono};
	c = type->Compile(spec, error);
	CHECK(Write(c, TimeValue{1700000000123}) == Value(std::string("2023-11-14T22:13:20.123Z")));
	spec.Options = ParseJSON(R"({"Zone": "America/New_York", "Format": "%FT%T%Ez"})");
	c = type->Compile(spec, error);
	CHECK(Write(c, TimeValue{1705320000123}) == Value(std::string("2024-01-15T07:00:00.123-05:00")));
	//only what the field says is overridden
	spec.Options = ParseJSON(R"({"Zone": "+05:45"})");
	c = type->Compile(spec, error);
	CHECK(Write(c, TimeValue{1700000000123}) == Value(std::string("2023-11-15T03:58:20.123Z")));

	//errors: text that isn't a date and time, and options that don't work
	Value out;
	CHECK(c->Read(std::string("yesterday"), out).Code == ConvResult::Status::Failed);
	spec.Options = ParseJSON(R"({"Format": "%S.%e"})");
	CHECK_FALSE(type->Compile(spec, error));
	CHECK(error.find("%S") != std::string::npos);
	spec.Options = ParseJSON(R"({"Style": "legacy"})");
	CHECK_FALSE(type->Compile(spec, error));
	spec.Options = ParseJSON(R"({"Zone": "Nowhere/Land"})");
	CHECK_FALSE(type->Compile(spec, error));
}

TEST_CASE(SUITE("date and time options"))
{
	DateTimeOptions base;
	auto o = TranslationDateTimeOptions(ParseJSON(R"({"Zone": "UTC", "Format": "%Y-%m-%dT%H:%M:%SZ"})"), base);
	CHECK(o.zone == "UTC");
	CHECK(o.style == DateTimeFormatStyle::Chrono);
	CHECK(since_epoch_to_datetime(1700000000123, o) == "2023-11-14T22:13:20.123Z");

	//members that aren't given are the base's
	DateTimeOptions zoned{"Asia/Tokyo", "%FT%T", DateTimeFormatStyle::Chrono};
	o = TranslationDateTimeOptions(ParseJSON(R"({"Format": "%T"})"), zoned);
	CHECK(o.zone == "Asia/Tokyo");
	CHECK(o.format == "%T");

	CHECK_THROWS(TranslationDateTimeOptions(ParseJSON("[]"), base));
	CHECK_THROWS(TranslationDateTimeOptions(ParseJSON(R"({"Style": "legacy"})"), base));
	CHECK_NOTHROW(TranslationDateTimeOptions(ParseJSON(R"({"Style": "chrono"})"), base));
	for(const char* legacy : {"%S.%e", "%T.%e", "%OS.%e", "%Y-%m-%d %H:%M:%S.%eZ"})
		CHECK_THROWS_WITH(TranslationDateTimeOptions(ParseJSON(std::string(R"({"Format": ")") + legacy + R"("})"), base), Catch::Contains("legacy"));
	//%e is a day of the month in chrono
	CHECK_NOTHROW(TranslationDateTimeOptions(ParseJSON(R"({"Format": "%e/%m/%Y"})"), base));
}

TEST_CASE(SUITE("parts of payloads"))
{
	CHECK(PayloadPartNames(EventType::ControlRelayOutputBlock) == std::vector<std::string>{"Code", "Count", "OnTimeMs", "OffTimeMs", "Status"});
	CHECK(PayloadPartNames(EventType::AnalogOutputDouble64) == std::vector<std::string>{"Value", "Status"});
	CHECK(PayloadPartNames(EventType::AnalogOutputInt16) == std::vector<std::string>{"Value", "Status"});
	CHECK(PayloadPartNames(EventType::DoubleBitBinary) == std::vector<std::string>{"First", "Second"});
	CHECK(PayloadPartNames(EventType::TimeAndInterval) == std::vector<std::string>{"Time", "Interval", "Units"});
	CHECK(PayloadPartNames(EventType::SecurityStat) == std::vector<std::string>{"Id", "Value"});
	CHECK(PayloadPartNames(EventType::TimeSync) == std::vector<std::string>{"Time", "SysOffset"});
	for(auto type : {EventType::Binary, EventType::Analog, EventType::Counter, EventType::OctetString, EventType::BinaryQuality, EventType::ConnectState, EventType::BinaryCommandEvent})
	{
		CHECK(PayloadPartNames(type).empty());
		CHECK_FALSE(IsCompositePayload(type));
	}
	CHECK(IsCompositePayload(EventType::ControlRelayOutputBlock));

	auto crob = MakeCROB(1, ControlCode::PULSE_ON, 2, 500, 250);
	auto parts = PayloadPartValues(*crob);
	REQUIRE(parts.size() == 5);
	CHECK(ValueToText(parts[0].second, {}) == "PULSE_ON");
	CHECK(parts[1].second == Value(uint64_t(2)));
	CHECK(parts[2].second == Value(uint64_t(500)));
	CHECK(parts[3].second == Value(uint64_t(250)));
	CHECK(ValueToText(parts[4].second, {}) == "SUCCESS");
	CHECK(PayloadPartValue(*crob, "OnTimeMs") == Value(uint64_t(500)));
	CHECK(IsAbsent(PayloadPartValue(*crob, "Nothing")));
	//a composite payload isn't a scalar
	CHECK(IsAbsent(PayloadValue(*crob)));

	//no payload, no parts
	EventInfo bare(EventType::ControlRelayOutputBlock, 1);
	CHECK(PayloadPartValues(bare).empty());
	CHECK(IsAbsent(PayloadValue(bare)));

	auto ao = std::make_shared<EventInfo>(EventType::AnalogOutputInt32, 2);
	ao->SetPayload<EventType::AnalogOutputInt32>(AO32(-7, CommandStatus::TIMEOUT));
	CHECK(PayloadPartValue(*ao, "Value") == Value(int64_t(-7)));
	CHECK(ValueToText(PayloadPartValue(*ao, "Status"), {}) == "TIMEOUT");
}

TEST_CASE(SUITE("setting payloads from parts"))
{
	ConvContext cc;
	EventInfo crob(EventType::ControlRelayOutputBlock, 1);
	SetPayloadFromParts(crob, {
		{"Code", std::string("LATCH_OFF")}, {"OnTimeMs", int64_t(1500)}
	}, cc);
	auto p = crob.GetPayload<EventType::ControlRelayOutputBlock>();
	CHECK(p.functionCode == ControlCode::LATCH_OFF);
	CHECK(p.onTimeMS == 1500);
	//what isn't given is the type's default
	CHECK(p.count == 1);
	CHECK(p.offTimeMS == 100);
	CHECK(p.status == CommandStatus::SUCCESS);

	EventInfo ao(EventType::AnalogOutputDouble64, 1);
	SetPayloadFromParts(ao, {
		{"Value", 5.5}, {"Status", std::string("TIMEOUT")}
	}, cc);
	CHECK(ao.GetPayload<EventType::AnalogOutputDouble64>() == AOD(5.5, CommandStatus::TIMEOUT));
	EventInfo ao16(EventType::AnalogOutputInt16, 1);
	SetPayloadFromParts(ao16, {
		{"Value", int64_t(-5)}
	}, cc);
	CHECK(ao16.GetPayload<EventType::AnalogOutputInt16>().first == -5);
	EventInfo dbb(EventType::DoubleBitBinary, 1);
	SetPayloadFromParts(dbb, {
		{"First", true}, {"Second", false}
	}, cc);
	CHECK(dbb.GetPayload<EventType::DoubleBitBinary>() == DBB(true, false));
	EventInfo tai(EventType::TimeAndInterval, 1);
	SetPayloadFromParts(tai, {
		{"Time", TimeValue{5}
		}, {"Interval", uint64_t(6)}, {"Units", uint64_t(7)}
	}, cc);
	CHECK(tai.GetPayload<EventType::TimeAndInterval>() == TAI(5, 6, 7));

	//errors
	EventInfo bad(EventType::ControlRelayOutputBlock, 1);
	CHECK_THROWS_AS(SetPayloadFromParts(bad, {
		{"Nothing", int64_t(1)}
	}, cc), TranslationError);
	CHECK_THROWS_AS(SetPayloadFromParts(bad, {
		{"Code", std::string("TOGGLE")}
	}, cc), TranslationError);
	CHECK_THROWS_AS(SetPayloadFromParts(bad, {
		{"Count", int64_t(300)}
	}, cc), TranslationError); //doesn't fit a uint8
	CHECK_THROWS_AS(SetPayloadFromParts(bad, {
		{"OnTimeMs", int64_t(-1)}
	}, cc), TranslationError);
	EventInfo scalar(EventType::Analog, 1);
	CHECK_THROWS_AS(SetPayloadFromParts(scalar, {
		{"Value", 1.0}
	}, cc), TranslationError);
}

TEST_CASE(SUITE("setting scalar payloads from values"))
{
	ConvContext cc;
	EventInfo analog(EventType::Analog, 1);
	SetPayloadFromValue(analog, 2.5, cc);
	CHECK(analog.GetPayload<EventType::Analog>() == 2.5);
	SetPayloadFromValue(analog, int64_t(3), cc);
	CHECK(analog.GetPayload<EventType::Analog>() == 3.0);
	SetPayloadFromValue(analog, std::string("4.5"), cc);
	CHECK(analog.GetPayload<EventType::Analog>() == 4.5);
	CHECK_THROWS_AS(SetPayloadFromValue(analog, std::string("x"), cc), TranslationError);

	EventInfo binary(EventType::Binary, 1);
	SetPayloadFromValue(binary, true, cc);
	CHECK(binary.GetPayload<EventType::Binary>());
	SetPayloadFromValue(binary, uint64_t(0), cc);
	CHECK_FALSE(binary.GetPayload<EventType::Binary>());

	EventInfo counter(EventType::Counter, 1);
	SetPayloadFromValue(counter, int64_t(99), cc);
	CHECK(counter.GetPayload<EventType::Counter>() == 99);
	CHECK_THROWS_AS(SetPayloadFromValue(counter, int64_t(1) << 40, cc), TranslationError);
	CHECK_THROWS_AS(SetPayloadFromValue(counter, int64_t(-1), cc), TranslationError);

	EventInfo octets(EventType::OctetString, 1);
	SetPayloadFromValue(octets, Bytes{1, 2, 3}, cc);
	CHECK(octets.GetPayload<EventType::OctetString>().size() == 3);
	SetPayloadFromValue(octets, std::string("AQID"), ConvContext{DataToStringMethod::Base64, {}
		});
	CHECK(octets.GetPayload<EventType::OctetString>().size() == 3);
	CHECK_THROWS_AS(SetPayloadFromValue(octets, int64_t(5), cc), TranslationError);

	EventInfo quality(EventType::BinaryQuality, 1);
	SetPayloadFromValue(quality, std::string("|ONLINE|COMM_LOST|"), cc);
	CHECK(quality.GetPayload<EventType::BinaryQuality>() == (QualityFlags::ONLINE | QualityFlags::COMM_LOST));
	SetPayloadFromValue(quality, int64_t(1), cc);
	CHECK(quality.GetPayload<EventType::BinaryQuality>() == QualityFlags::ONLINE);

	EventInfo status(EventType::BinaryCommandEvent, 1);
	SetPayloadFromValue(status, std::string("TIMEOUT"), cc);
	CHECK(status.GetPayload<EventType::BinaryCommandEvent>() == CommandStatus::TIMEOUT);
	EventInfo state(EventType::ConnectState, 1);
	SetPayloadFromValue(state, std::string("CONNECTED"), cc);
	CHECK(state.GetPayload<EventType::ConnectState>() == ConnectState::CONNECTED);

	//absent leaves it alone
	EventInfo untouched(EventType::Analog, 1);
	SetPayloadFromValue(untouched, Value(), cc);
	CHECK_FALSE(untouched.HasPayload());
}

TEST_CASE(SUITE("scalar payloads as values"))
{
	CHECK(PayloadValue(*MakeAnalog(1, 2.5)) == Value(2.5));
	CHECK(PayloadValue(*MakeBinary(1, true)) == Value(true));
	CHECK(PayloadValue(*MakeOctets(1, "ab")) == Value(Bytes{'a', 'b'}));
	auto counter = std::make_shared<EventInfo>(EventType::Counter, 1);
	counter->SetPayload<EventType::Counter>(7);
	CHECK(PayloadValue(*counter) == Value(uint64_t(7)));
	auto quality = std::make_shared<EventInfo>(EventType::AnalogQuality, 1);
	quality->SetPayload<EventType::AnalogQuality>(QualityFlags::ONLINE | QualityFlags::RESTART);
	CHECK(ValueToText(PayloadValue(*quality), {}) == "|ONLINE|RESTART|");
	auto status = std::make_shared<EventInfo>(EventType::AnalogCommandEvent, 1);
	status->SetPayload<EventType::AnalogCommandEvent>(CommandStatus::BLOCKED);
	CHECK(ValueToText(PayloadValue(*status), {}) == "BLOCKED");
	auto state = std::make_shared<EventInfo>(EventType::ConnectState, 1);
	state->SetPayload<EventType::ConnectState>(ConnectState::DISCONNECTED);
	CHECK(ValueToText(PayloadValue(*state), {}) == "DISCONNECTED");
	CHECK(IsAbsent(PayloadValue(EventInfo(EventType::Analog, 1))));
}

TEST_CASE(SUITE("quality flag names"))
{
	const auto& names = QualityFlagNames();
	CHECK(names.size() == 10);
	CHECK(names.front().first == "ONLINE");
	CHECK(names.front().second == QualityFlags::ONLINE);
	QualityFlags all = QualityFlags::NONE;
	for(const auto& [name, flag] : names)
		all |= flag;
	CHECK(static_cast<uint16_t>(all) == 0x3FF);
}
