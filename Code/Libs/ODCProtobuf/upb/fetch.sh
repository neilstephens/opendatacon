#!/bin/sh
# Usage: fetch.sh <protobuf release tag, eg. v36.2>
# Copies the php-upb amalgamation and utf8_range, and their licences, from that release of protobuf to this directory.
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
echo "Updated to $TAG: update UPDATE.md, build, and run ODCProtobuf_tests"
