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
 * ProtoWireTests.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  The wire format of the Protobuf codec, without layouts: Data written to bytes and read back, for every kind of field, with what Google's Python protobuf makes
 *  (protobuf/generate.sh) as the expected bytes. Also what the wire allows (a packed or unpacked repeated field, fields in any order, unknown fields),
 *  malformed input, nesting, mutated messages, and a schema shared by threads.
 */
#include "Codecs.h"
#include "../TranslationTestHelpers.h"
#include "protobuf/fixtures.h"
#include <catch.hpp>
#include <atomic>
#include <thread>

using namespace odc;
using namespace odctest;

#define SUITE(name) "ProtoWireTestSuite - " name

namespace
{
const std::string DIR = ODC_PROTOBUF_TEST_DIR;
const char* const SPB = "builtin:sparkplug_b";

template<size_t N>
std::string Str(const unsigned char (&a)[N]) { return std::string(reinterpret_cast<const char*>(a), N); }

std::string Raw(std::initializer_list<int> l)
{
	std::string s;
	for(int c : l)
		s += static_cast<char>(c);
	return s;
}

std::string Hex(const std::string& s) { return odctest::Hex(std::vector<uint8_t>(s.begin(), s.end())); }

Data I(int64_t v) { return Data::FromValue(v); }
Data U(uint64_t v) { return Data::FromValue(v); }
Data F(double v) { return Data::FromValue(v); }
Data B(bool v) { return Data::FromValue(v); }
Data S(const std::string& v) { return Data::FromValue(v); }
Data Blob(const std::string& v) { return Data::FromValue(Bytes(v.begin(), v.end())); }
Data Obj() { return Data::NewMap(); }
Data List() { return Data::NewArray(); }
Data& Set(Data& d, const std::string& name, Data v) { d.Entries.emplace_back(Value(name), std::move(v)); return d; }
Data& Push(Data& d, Data v) { d.Elements.push_back(std::move(v)); return d; }

std::string Dump(const Data& d)
{
	switch(d.Type)
	{
		case Data::Kind::Null: return "null";
		case Data::Kind::Scalar:
			if(std::holds_alternative<Bytes>(d.Scalar))
			{
				const auto& b = std::get<Bytes>(d.Scalar);
				return "h\"" + odctest::Hex(b) + "\"";
			}
			if(std::holds_alternative<std::string>(d.Scalar))
				return "\"" + std::get<std::string>(d.Scalar) + "\"";
			if(std::holds_alternative<double>(d.Scalar))
			{
				char buf[40];
				snprintf(buf, sizeof buf, "%.17g", std::get<double>(d.Scalar));
				return buf;
			}
			return ValueToText(d.Scalar, ConvContext{});
		case Data::Kind::Array:
		{
			std::string s = "[";
			for(size_t i = 0; i < d.Elements.size(); ++i)
				s += (i ? "," : "") + Dump(d.Elements[i]);
			return s + "]";
		}
		case Data::Kind::Map:
		{
			std::string s = "{";
			for(size_t i = 0; i < d.Entries.size(); ++i)
				s += (i ? "," : "") + ValueToText(d.Entries[i].first, ConvContext{}) + ":" + Dump(d.Entries[i].second);
			return s + "}";
		}
	}
	return "";
}

//one member of a decoded message, as text
std::string Get(const Data& d, const std::string& name)
{
	const auto* m = d.Find(Value(name));
	return m ? Dump(*m) : "<none>";
}

std::shared_ptr<const IWireFormat> Format(const std::string& set, const std::string& message, const std::string& item)
{
	return CreateProtobufFormat(ParseJSON(R"({"Type": "Protobuf", "DescriptorSet": ")" + set + R"(", "Message": ")" + message + R"(", "Item": )" + item + "}"), CodecEnv());
}
std::shared_ptr<const IWireFormat> Kitchen() { return Format(DIR + "/kitchen.desc", "lpb.test.Kitchen", R"({"d": "<PAYLOAD>"})"); }
std::shared_ptr<const IWireFormat> Payload() { return Format(SPB, "org.eclipse.tahu.protobuf.Payload", R"({"seq": 1})"); }

std::string Enc(const IWireFormat& f, const Data& d)
{
	auto b = f.Encode(d, ConvContext{});
	return std::string(b.begin(), b.end());
}
Data Dec(const IWireFormat& f, const std::string& bytes)
{
	return f.Decode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

Data Inner(const char* label, int64_t offset)
{
	auto d = Obj();
	Set(d, "label", S(label));
	Set(d, "offset", I(offset));
	return d;
}

Data BuildKitchen()
{
	auto v = Obj();
	Set(v, "d", F(1.5));
	Set(v, "f", F(2.5));
	Set(v, "i32", I(-3));
	Set(v, "i64", I(-4000000000LL));
	Set(v, "u32", U(4000000000U));
	Set(v, "u64", U(18000000000000000000ULL));
	Set(v, "s32", I(-5));
	Set(v, "s64", I(-6000000000LL));
	Set(v, "fx32", U(7));
	Set(v, "fx64", U(8));
	Set(v, "sfx32", I(-9));
	Set(v, "sfx64", I(-10));
	Set(v, "flag", B(true));
	Set(v, "text", S("h\xc3\xa9llo"));
	Set(v, "blob", Blob(Raw({0x00, 0xff, 'z'})));
	Set(v, "colour", S("GREEN"));
	Set(v, "inner", Inner("in", -11));
	auto ints = List();
	Push(ints, I(1)); Push(ints, I(-2)); Push(ints, I(300));
	Set(v, "packed_ints", ints);
	auto doubles = List();
	Push(doubles, F(0.5)); Push(doubles, F(1.5));
	Set(v, "packed_doubles", doubles);
	auto flags = List();
	Push(flags, B(true)); Push(flags, B(false)); Push(flags, B(true));
	Set(v, "packed_flags", flags);
	auto unpacked = List();
	Push(unpacked, I(4)); Push(unpacked, I(5));
	Set(v, "unpacked_ints", unpacked);
	auto inners = List();
	Push(inners, Inner("a", 1)); Push(inners, Inner("b", -1));
	Set(v, "inners", inners);
	auto names = List();
	Push(names, S("x")); Push(names, S("yy"));
	Set(v, "names", names);
	auto colours = List();
	Push(colours, S("RED")); Push(colours, S("GREEN"));
	Set(v, "colours", colours);
	Set(v, "pick_text", S("chosen"));
	Set(v, "opt", I(0));
	return v;
}

//a decoded message has the oneofs by name as well, at the end
Data WithoutOneofHolders(Data d)
{
	while(!d.Entries.empty() && d.Entries.back().second.Type == Data::Kind::Map && d.Entries.back().first == Value(std::string("choice")))
		d.Entries.pop_back();
	return d;
}
}

TEST_CASE(SUITE("Every kind of field is the bytes that Google's library makes, and reads back"))
{
	auto f = Kitchen();
	const auto tree = BuildKitchen();
	CHECK(Hex(Enc(*f, tree)) == Hex(Str(kitchen_bytes)));

	auto decoded = Dec(*f, Str(kitchen_bytes));
	CHECK(Get(decoded, "choice") == R"({pick_text:"chosen"})"); //a oneof is there by its name too
	CHECK(Dump(WithoutOneofHolders(decoded)) == Dump(tree));
	CHECK(Get(decoded, "opt") == "0"); //explicit presence: there, although zero
	CHECK(Get(decoded, "pick_u32") == "<none>");
	CHECK(Get(decoded, "u64") == "18000000000000000000");
	CHECK(Get(decoded, "colour") == "\"GREEN\"");
	CHECK(Hex(Enc(*f, decoded)) == Hex(Str(kitchen_bytes)));

	//a map is skipped when reading
	CHECK(Dump(WithoutOneofHolders(Dec(*f, Str(kitchen_map_bytes)))) == Dump(tree));
}

TEST_CASE(SUITE("A field without presence has its default if the message hasn't got it, and isn't written when it has it"))
{
	auto f = Kitchen();
	auto empty = Dec(*f, "");
	CHECK(Get(empty, "d") == "0");
	CHECK(Get(empty, "text") == "\"\"");
	CHECK(Get(empty, "flag") == "0");
	CHECK(Get(empty, "colour") == "\"COLOUR_NONE\"");
	CHECK(Get(empty, "u32") == "0");
	CHECK(Get(empty, "blob") == "h\"\"");
	//presence: a message, a oneof member, 'optional'; and a repeated field is there if it has elements
	for(const char* name : {"inner", "opt", "pick_u32", "pick_text", "pick_inner", "packed_ints", "names", "choice"})
		CHECK(Get(empty, name) == "<none>");

	auto defaults = Obj();
	Set(defaults, "d", F(0)); Set(defaults, "text", S("")); Set(defaults, "i32", I(0)); Set(defaults, "flag", B(false)); Set(defaults, "colour", S("COLOUR_NONE"));
	Set(defaults, "blob", Blob("")); Set(defaults, "s32", I(0)); Set(defaults, "fx64", U(0));
	CHECK(Enc(*f, defaults).empty());
	auto opt = Obj();
	Set(opt, "opt", I(0));
	CHECK(Hex(Enc(*f, opt)) == "e80100");
	auto member = Obj();
	Set(member, "pick_u32", U(0));
	CHECK(Hex(Enc(*f, member)) == "d00100"); //a member of a oneof has presence
	CHECK(Hex(Enc(*f, Obj())).empty());
}

TEST_CASE(SUITE("A oneof is written by its name, or by its member, and one member only"))
{
	auto f = Kitchen();
	auto holder = Obj();
	auto choice = Obj();
	Set(choice, "pick_text", S("z"));
	Set(holder, "choice", choice);
	CHECK(Hex(Enc(*f, holder)) == Hex(Raw({0xDA, 0x01, 1, 'z'})));
	auto two = Obj();
	Set(two, "pick_u32", U(1));
	Set(two, "pick_text", S("x"));
	CHECK_THROWS(Enc(*f, two));
	//the same one twice is the last
	auto twice = Obj();
	Set(twice, "pick_text", S("x"));
	Set(twice, "pick_text", S("y"));
	CHECK(Hex(Enc(*f, twice)) == Hex(Raw({0xDA, 0x01, 1, 'y'})));
}

TEST_CASE(SUITE("What the wire allows"))
{
	auto f = Kitchen();
	auto dump = [&](const std::string& bytes, const std::string& member) { return Get(Dec(*f, bytes), member); };
	CHECK(dump(Raw({0x90, 0x01, 1, 0x90, 0x01, 2}), "packed_ints") == "[1,2]");                     //packed, sent unpacked
	CHECK(dump(Raw({0xAA, 0x01, 2, 3, 4}), "unpacked_ints") == "[3,4]");                            //unpacked, sent packed
	CHECK(dump(Raw({0x90, 0x01, 1, 0x92, 0x01, 1, 9, 0x90, 0x01, 2}), "packed_ints") == "[1,9,2]"); //runs of both
	//unknown fields of every wire type are skipped
	CHECK(dump(Raw({0x98, 0x06, 5, 0xA2, 0x06, 2, 'h', 'i', 0xAD, 0x06, 1, 2, 3, 4, 0xB1, 0x06, 1, 2, 3, 4, 5, 6, 7, 8, 0x68, 1}), "flag") == "1");
	//any order, and the last member of a oneof is the one that's set
	CHECK(dump(Raw({0x68, 1, 0x18, 2}), "flag") == "1");
	CHECK(dump(Raw({0x68, 1, 0x18, 2}), "i32") == "2");
	auto last = Dec(*f, Raw({0xD0, 0x01, 5, 0xDA, 0x01, 1, 'z'}));
	CHECK(Get(last, "pick_text") == "\"z\"");
	CHECK(Get(last, "pick_u32") == "<none>");
	CHECK(Get(last, "choice") == R"({pick_text:"z"})");
	last = Dec(*f, Raw({0xDA, 0x01, 1, 'z', 0xD0, 0x01, 5}));
	CHECK(Get(last, "pick_u32") == "5");
	CHECK(Get(last, "pick_text") == "<none>");
	//negative int32 in 10 bytes, or in 5
	CHECK(dump(Raw({0x18, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01}), "i32") == "-1");
	CHECK(dump(Raw({0x18, 0xff, 0xff, 0xff, 0xff, 0x0f}), "i32") == "-1");
	//an enum number that isn't known stays a number
	CHECK(dump(Raw({0x80, 0x01, 0x03}), "colour") == "3");
}

TEST_CASE(SUITE("Malformed messages are errors"))
{
	auto f = Kitchen();
	auto bad = [&](const std::string& bytes) { return Dec(*f, bytes); };
	CHECK_THROWS(bad(Raw({0x00, 0x00})));                   //field 0
	CHECK_THROWS(bad(Raw({0x68})));                         //a tag and no value
	CHECK_THROWS(bad(Raw({0x68, 0x80})));                   //a varint that doesn't end
	CHECK_THROWS(bad(Raw({0x72, 0x05, 'a'})));              //longer than the message
	CHECK_THROWS(bad(Raw({0x72, 0x01, 0xFF})));             //not UTF-8
	CHECK_THROWS(bad(Raw({0x72, 0x02, 0xC0, 0x80})));       //overlong
	CHECK_THROWS(bad(Raw({0x72, 0x03, 0xED, 0xA0, 0x80}))); //a surrogate
	CHECK_THROWS(bad(Raw({0x6A, 0x00})));                   //a bool, length delimited
	CHECK_THROWS(bad(Raw({0x09, 1, 2, 3})));                //a double, cut short
	CHECK_THROWS(bad(Raw({0x98, 0x06})));                   //an unknown field, cut short
	CHECK_THROWS(bad(Raw({0x8a, 0x01, 0x05, 0x0a})));       //a message, longer than its parent
	//every prefix: an error or a message, never anything else
	const auto good = Str(kitchen_bytes);
	for(size_t n = 0; n < good.size(); ++n)
	{
		try
		{
			bad(good.substr(0, n));
		}
		catch(const TranslationError&)
		{}
	}
}

TEST_CASE(SUITE("What can't be written"))
{
	auto f = Kitchen();
	auto one = [&](const std::string& name, Data v) { auto d = Obj(); Set(d, name, std::move(v)); return Enc(*f, d); };
	CHECK_THROWS(one("nope", I(1)));
	CHECK_THROWS(one("i32", I(2147483648LL)));
	CHECK_THROWS(one("u32", I(-1)));
	CHECK_THROWS(one("flag", S("maybe")));
	CHECK_THROWS(one("colour", S("PURPLE")));
	CHECK_THROWS(one("text", S("\xff")));
	CHECK_THROWS(one("names", S("x"))); //not a list
	CHECK_THROWS(one("inner", I(1)));   //not members
	CHECK_THROWS(one("choice", I(1)));  //a oneof needs the member
	CHECK_THROWS(f->Encode(I(1), ConvContext{}));
	//what's converted: a number for an enum, a double for an integer that it is
	CHECK(Hex(one("colour", I(2))) == "800102");
	CHECK(Hex(one("i32", F(7.0))) == "1807");
}

TEST_CASE(SUITE("A message that's nested too deeply is an error"))
{
	auto f = Payload();
	//Payload.metrics -> Metric.template_value -> Template.metrics -> ...
	auto nest = [](int n)
			{
				auto m = Obj();
				for(int i = 0; i < n; ++i)
				{
					auto list = List();
					Push(list, m);
					auto tmpl = Obj();
					Set(tmpl, "metrics", list);
					m = Obj();
					Set(m, "template_value", tmpl);
				}
				auto metrics = List();
				Push(metrics, m);
				auto payload = Obj();
				Set(payload, "metrics", metrics);
				return payload;
			};
	const auto ok = Enc(*f, nest(10));
	CHECK(Hex(Enc(*f, Dec(*f, ok))) == Hex(ok));
	CHECK_THROWS(Enc(*f, nest(100)));
	//(a message nested in oneofs is in the Data twice for each level, so this has to be stopped before it's 2^30 nodes)
	CHECK_THROWS_WITH(Dec(*f, Enc(*f, nest(30))), Catch::Contains("nested too deeply"));

	std::string wire; //hand made: 300 levels
	for(int i = 0; i < 300; ++i)
	{
		std::string len, pre = (i % 2 == 1) ? Raw({0x12}) : Raw({0x92, 0x01});
		size_t n = wire.size();
		do
		{
			len += static_cast<char>((n & 0x7f) | (n > 0x7f ? 0x80 : 0)); n >>= 7;
		} while(n);
		wire = pre + len + wire;
	}
	CHECK_THROWS(Dec(*f, wire));
}

TEST_CASE(SUITE("Mutated messages are errors or messages"))
{
	auto kitchen = Kitchen();
	auto payload = Payload();
	const std::vector<std::pair<const IWireFormat*,std::string>> seeds =
	{
		{kitchen.get(), Str(kitchen_bytes)},
		{payload.get(), Str(spb_ndata_bytes)},
	};
	uint64_t rng = 0x9E3779B97F4A7C15ULL;
	auto next = [&] { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
	size_t ok = 0, rejected = 0;
	for(int i = 0; i < 20000; ++i)
	{
		const auto& [format, original] = seeds[static_cast<size_t>(i) % seeds.size()];
		auto m = original;
		for(int edits = 1 + static_cast<int>(next() % 3); edits > 0 && !m.empty(); --edits)
		{
			const auto pos = next() % m.size();
			switch(next() % 4)
			{
				case 0: m[pos] = static_cast<char>(next()); break;
				case 1: m[pos] = static_cast<char>(m[pos] ^ (1 << (next() % 8))); break;
				case 2: m.erase(pos, 1 + next() % 4); break;
				default: m.insert(pos, 1, static_cast<char>(next())); break;
			}
		}
		try
		{
			Enc(*format, Dec(*format, m));
			++ok;
		}
		catch(const TranslationError&)
		{
			++rejected;
		}
	}
	CHECK(ok > 0);
	CHECK(rejected > 0);
}

TEST_CASE(SUITE("A descriptor set is shared by the codecs that use it, from any thread"))
{
	auto f = Kitchen();
	auto g = Kitchen();
	const auto expected = Dump(WithoutOneofHolders(Dec(*f, Str(kitchen_bytes))));
	std::atomic<int> wrong{0};
	std::vector<std::thread> threads;
	for(int t = 0; t < 8; ++t)
		threads.emplace_back([&, t]
			{
				auto& format = t % 2 ? *f : *g;
				for(int i = 0; i < 1000; ++i)
				{
					auto d = Dec(format, Str(kitchen_bytes));
					if(Dump(WithoutOneofHolders(d)) != expected || Enc(format, d) != Str(kitchen_bytes))
						++wrong;
				}
			});
	for(auto& t : threads)
		t.join();
	CHECK(wrong == 0);
}

TEST_CASE(SUITE("Descriptor set errors"))
{
	CHECK_THROWS(Format("/no/such/file.desc", "lpb.test.Kitchen", "{}"));
	CHECK_THROWS(Format("builtin:nothing", "x", "{}"));
	CHECK_THROWS(Format(DIR + "/kitchen.proto", "lpb.test.Kitchen", "{}")); //a .proto isn't a descriptor set
	CHECK_THROWS(Format(DIR + "/kitchen.desc", "lpb.test.Nope", R"({"d": "<PAYLOAD>"})"));
	CHECK_THROWS(Format(DIR + "/kitchen.desc", "lpb.test.Kitchen", R"({"nope": "<PAYLOAD>"})"));
	CHECK_THROWS(Format(DIR + "/kitchen.desc", "lpb.test.Kitchen", R"({"counts": "<PAYLOAD>"})")); //a map
}

TEST_CASE(SUITE("A singular message that comes twice is merged, as the wire format says"))
{
	auto f = Payload();
	//a metric with its metadata twice: one has the content type, and the other has the file name
	const auto wire = Raw({0x12, 0x0a, 0x42, 0x03, 0x12, 0x01, 0x61, 0x42, 0x03, 0x2a, 0x01, 0x62});
	const auto merged = Raw({0x12, 0x08, 0x42, 0x06, 0x12, 0x01, 0x61, 0x2a, 0x01, 0x62});
	CHECK(Hex(Enc(*f, Dec(*f, wire))) == Hex(merged));
}
