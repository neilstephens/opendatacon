#!/bin/sh
# opendatacon
#
#	Copyright (c) 2014:
#
#		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
#		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
#
#	Licensed under the Apache License, Version 2.0 (the "License");
#	you may not use this file except in compliance with the License.
#	You may obtain a copy of the License at
#
#		http://www.apache.org/licenses/LICENSE-2.0
#
#	Unless required by applicable law or agreed to in writing, software
#	distributed under the License is distributed on an "AS IS" BASIS,
#	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
#	See the License for the specific language governing permissions and
#	limitations under the License.
# fetch.sh
#
#  Author: Neil Stephens

# Usage: fetch.sh <protobuf release tag, eg. v36.2>
# Copies the php-upb amalgamation and utf8_range, and their licences, from that release of protobuf to this directory,
# then applies msvc-cplusplus-atomics.patch to php-upb.h (see UPDATE.md).
set -e
TAG=${1:?usage: fetch.sh <protobuf tag>}
cd "$(dirname "$0")"
TMP=$(mktemp -d)
git clone --quiet --depth 1 --branch "$TAG" https://github.com/protocolbuffers/protobuf.git "$TMP/protobuf"
P="$TMP/protobuf"
cp "$P/php/ext/google/protobuf/php-upb.c" "$P/php/ext/google/protobuf/php-upb.h" .
cp "$P/third_party/utf8_range/"utf8_range.[ch] "$P/third_party/utf8_range/"utf8_range_*.inc .
cp "$P/LICENSE" LICENSE.protobuf
cp "$P/third_party/utf8_range/LICENSE" LICENSE.utf8_range
rm -rf "$TMP"
patch -p1 < msvc-cplusplus-atomics.patch
echo "Updated to $TAG: update UPDATE.md, build, and run ODCProtobuf_tests"
