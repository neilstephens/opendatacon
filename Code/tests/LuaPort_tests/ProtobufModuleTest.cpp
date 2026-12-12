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
 * ProtobufModuleTest.cpp
 *
 *  Author: Neil Stephens
 */

/*
 *  The lua-protobuf modules in the Lua hosts: pb, pb.io, pb.buffer, protoc (which parses .proto text). Real scripts in a LuaPort.
 */
#include "NetTestHelpers.h"

#define SUITE(name) "LuaProtobufTestSuite - " name

using namespace nettest;

TEST_CASE(SUITE("pb and protoc: load .proto text, encode and decode"))
{
	LuaHarness h(R"lua(
function Enable()
	local pb, protoc = require "pb", require "protoc"
	assert(protoc.new():load([[
		syntax = "proto3";
		package t;
		enum Colour { NONE = 0; RED = 1; }
		message Inner { string label = 1; }
		message M { int32 a = 1; repeated string s = 2; sint32 z = 3; Colour c = 4; Inner inner = 5; repeated int32 ns = 6; }
	]], "t.proto"))
	-- (the order of the members that a table makes isn't fixed, so only one for the bytes)
	report("one", pb.tohex(assert(pb.encode("t.M", { a = 5 }))))
	local bytes = assert(pb.encode("t.M", { a = 5, s = { "x", "y" }, z = -3, c = "RED", inner = { label = "i" }, ns = { 1, 2, 300 } }))
	local m = assert(pb.decode("t.M", bytes))
	report("decoded", m.a..","..#m.s..","..m.s[2]..","..m.z..","..m.c..","..m.inner.label..","..#m.ns..","..m.ns[3])
	report("bad", tostring((pcall(pb.decode, "t.Nope", ""))))
end
)lua");
	h.Enable();
	CHECK(h.Expect("one") == "08 05");
	CHECK(h.Expect("decoded") == "5,2,y,-3,RED,i,3,300");
	CHECK(h.Expect("bad") == "false");
}

TEST_CASE(SUITE("pb.io, pb.buffer and pb.conv"))
{
	LuaHarness h(R"lua(
function Enable()
	local pb = require "pb"
	local io_, buffer, conv = require "pb.io", require "pb.buffer", require "pb.conv"
	local b = buffer.new()
	b:pack("v", 150)
	local bytes = b:result()
	report("buffer", pb.tohex(bytes))
	local name = "ProtobufModuleTest.bin"
	assert(io_.dump(name, bytes))
	report("io", tostring(io_.read(name) == bytes))
	os.remove(name)
	report("conv", conv.encode_sint32(-3)..","..conv.decode_sint32(5))
end
)lua");
	h.Enable();
	CHECK(h.Expect("buffer") == "96 01");
	CHECK(h.Expect("io") == "true");
	CHECK(h.Expect("conv") == "5,-3");
}

TEST_CASE(SUITE("The modules are only there when a script asks, and a new script starts with no descriptors"))
{
	LuaHarness h(R"lua(
function Enable()
	report("not_loaded", tostring(package.loaded["pb"]))
	local pb = require "pb"
	report("none", tostring((pb.type("t.M"))))
	assert(require("protoc").new():load('syntax = "proto3"; package t; message M { int32 a = 1; }'))
	report("loaded", tostring(pb.type("t.M") ~= nil))
end
)lua");
	h.Enable();
	CHECK(h.Expect("not_loaded") == "nil");
	CHECK(h.Expect("none") == "nil");
	CHECK(h.Expect("loaded") == "true");
}
