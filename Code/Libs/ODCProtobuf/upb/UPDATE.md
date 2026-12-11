# upb

The runtime for the Protobuf codec (Code/Libs/ODCProtobuf), vendored as the single file "php-upb" amalgamation of
[protobuf](https://github.com/protocolbuffers/protobuf) **v36.2** (BSD-3-Clause, `LICENSE.protobuf`) and its `utf8_range`
(MIT, `LICENSE.utf8_range`). They're plain C, built as a static library with warnings off.

To update to another release, run `./fetch.sh v36.3` (needs git), build, and run ODCProtobuf_tests.
