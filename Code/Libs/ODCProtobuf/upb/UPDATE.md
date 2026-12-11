# upb

The runtime for the Protobuf codec (Code/Libs/ODCProtobuf), vendored as the single file "php-upb" amalgamation of
[protobuf](https://github.com/protocolbuffers/protobuf) **v36.2** (BSD-3-Clause, `LICENSE.protobuf`) and its `utf8_range`
(MIT, `LICENSE.utf8_range`). They're plain C, built as a static library with warnings off.

To update to another release, run `./fetch.sh v36.3` (needs git), build, and run ODCProtobuf_tests.

## Local patch

`msvc-cplusplus-atomics.patch` changes `php-upb.h` only. It wraps the file in `*INDENT-OFF*`/`*INDENT-ON*` comments (the pre-commit uncrustify check can't parse upb), and in its MSVC atomics section (`UPB_USE_MSC_ATOMICS`) it adds the casts that
`_Interlocked*` need (`long volatile*`, `__int64 volatile*`). C converts the pointers implicitly, C++ doesn't, and ProtobufCodec.cpp includes the
header as C++ (error C2665). The casts change nothing for C, so `php-upb.c` is unaffected. `fetch.sh` re-applies it; if it fails to apply
after an update, redo it by hand. Upstream still has the problem as of v36.2.
