# Code review: 1.12.0 → temp/serialisation-backup

The net diff `1.12.0..temp/serialisation-backup`, plus the fixes made during this review (uncommitted, listed under each area as **Fixed**). Excluding submodules: 112 files, +21.7k / −4.0k lines. Of that, the libraries and public headers are +11.4k/−3.0k, the ports +0.2k, the tests +7.9k/−0.8k, and the docs (mostly `TranslationConfig.md` and the design docs) +3.5k.

All suites pass after the fixes, on the main build and on a `FULL` build: ODC (267 cases), C_API (23), libLua (26), LuaPort (93 main / 132 full), KafkaPort (14), Reload (4), the Integration wiring tests (18), and Sparkplug (run twice). I couldn't check Windows, macOS or ARM here.

## Verdict

The design holds up. One layout model and one `Data` tree serve JSON, CBOR and Protobuf. Codecs are named, typed and composable, and work is posted with an explicit `Drain`. Swapping upb for `pb.h` removed most of the platform risk. Coverage is strong (golden bytes from Google's Python protobuf, fuzzing, sanitizers, an end-to-end Sparkplug test).

The remaining risk is concentrated in three places:
1. **Lifetimes across async boundaries:** Kafka clients and translation engines that outlive their ports, and output callbacks during engine destruction.
2. **The C↔Lua boundary:** no single rule for raising Lua errors, so stack balance is managed call by call.
3. **The engine's forward/reverse wiring:** it builds the same things twice, which is where the worst engine bug came from.

Most of the high-severity findings are fixed below. The open items are design questions, or changes too large to make inside a review.

## Top open items (recommended before release)

1. **`Drain` can wait indefinitely under steady input on the io pool** (`Translation.cpp` `PostedWork::Drain`). It fires when the pending count reaches 0, so new input keeps postponing it. That contradicts "inputs fed later aren't waited for". Fix: use a ticket per post, and fire the waiter once all tickets up to the drain's have finished.
2. **"No output after the engine's gone" isn't guaranteed** (`~TranslationEngine`). A pool thread already in `FeedNow` can still call the outputs, which usually capture the port's `this`. `SetOutputs` also races with readers. Fix: guard the output functions with a mutex and clear them in the destructor (as the C API wrapper already does), or document "drain, then destroy".
3. **(Fixed: now one list per layout, switch-only fields left out.) The default point identity merged every variant's `<POINT:>` fields into one list** (`Layout.cpp` ~385, `StructuredCodecs.cpp` ~372). A Sparkplug-like `data` message (alias only) can't resolve when `birth` adds `Name`. The built-in Sparkplug codec avoids this only because it sets `PointIdentities` explicitly. This needs a decision: one identity per variant, or one list per variant.
4. **A `$OnRangeError` override on a field that inherits from `Fields` is silently ignored** (`Layout.cpp` `BuildSpec`). The conversion was compiled with the old policy. Fix: recompile it, or reject the override.
5. **Number ↔ text depends on the locale and loses precision** (`FieldModel.cpp` `ValueToText` with `std::to_string(double)`, and `ParseInt`/`ParseDouble` with `strtod`). Use `std::to_chars`/`from_chars` (or `fmt`), keeping `%f` only where 1.12 output has to stay byte for byte (`<PAYLOAD>` in templates).
6. **Kafka consumer state has several owners** (the strand, the poll timer and the codec threads). The worst races are fixed below. A single owner (everything on the strand) plus an Up/Down session counter would close the rest. For example, `FedOffsets` can be repopulated by a poll that was in flight during `PortDown`.
7. **Sparkplug `bdSeq` datatype:** the built-in codec writes `datatype: 8` (UInt64). Sparkplug 3.0's normative statements say Int64 (4), although an example in chapter 6 shows UInt64. Check the spec, and change it if Int64 is right (`Translation.cpp`, the `nbirth` and `death` variants).
8. **Template deserialisation uses `std::regex`**, which is recursive on libstdc++ (stack overflow on payloads of several KB) and slow on MSVC. `MatchPieces` already does the same matching without regex; use it when `RegexEscapeTemplates` is true. It needs whitespace tolerance added.

## Findings by area

Severity: **H**igh, **M**edium, **L**ow. "Fixed" means fixed in this review.

### Engine, layouts, conversions (`Code/Libs/ODC`, public headers)

| | Finding | Status |
|---|---|---|
| H | `Direction::Both`: the reverse build overwrote each mapped point's payload serialiser with null, so `PayloadVariants()` was empty for mapped points | **Fixed**, with a test |
| H | `<ITEMS>` in an Item layout dereferenced null when written | **Fixed**: `<ITEMS>`/`<ITEMCOUNT>` outside an envelope is a config error. Test added. |
| H | `Feed`/`FeedBatch` on a `Reverse`-only engine dereferenced null | **Fixed**: an error to the output, and `done(false)`. Test added. |
| M | `Range` with `Increment: 0` looped forever; `Stop` at the largest index wrapped (pre-existing in 1.12) | **Fixed**: 0 is skipped with an error, and the loop is counted. Test added. |
| M | `Drain` waits for the count to reach 0 (open item 1) | Open |
| M | Outputs can be called during/after engine destruction (open item 2) | Open |
| M | Envelope-only variants still evaluate the Item layout; an `Envelope` with no `Item` is rejected; `LayoutHasItems` walks the tree for each message | **Fixed**: `EnvelopeHasItems` is computed once for each layout set |
| M | Default identity across variants (open item 3) | Open: needs a decision |
| M | `$OnRangeError` override ignored (open item 4) | Open |
| M | Locale and precision in number text (open item 5) | Open |
| M | Regex template matching (open item 8) | Open |
| L | `Scale` read multiplied by `1/Factor` (rounding: `3 * (1/10)` isn't `0.3`) | **Fixed** |
| L | `Float32` clamp cast an out-of-range double to float (undefined behaviour) | **Fixed** |
| L | A key with `<DYN:>` in a batch didn't see the envelope's values | **Fixed** |
| L | Dates are parsed into nanoseconds, so years outside 1677–2262 overflow instead of failing | Open: range-check, or parse into microseconds |
| L | Port-level option errors are logged and defaulted; codec-level ones throw | Open: make them consistent (throw) |
| L | UUIDs come from an `mt19937_64` seeded with 32 bits | Open: seed with a `seed_seq` |
| L | `uint64` index → `size_t` truncates on 32-bit; `ReverseKeyHash` 64-bit constant on 32-bit | Open |
| L | `<QUALITY:x>` and `<PAYLOAD:part>` names are only checked per event | Open: check them at compile time |
| Nit | Identical ternary, unused `allow_override`, dead `Value v`, unused `JsonKeyText`, missing `<cerrno>`/`<cctype>`/`<cstdio>`, duplicated header comment in `Codecs.h`, `PublishSequenceGuarantee` missing from the documented member list | **Fixed** |
| Nit | `CodecCommon::Variants`/`Origin` and `FieldSpec::ConversionName` were written but never read: **removed** (`FieldSpec::Policy` is read when a field inherits, so it stays); `DynamicOf` lives in `TemplateCodec.cpp`; uncrustify leaves a lone `;` in a few places; `FeedPayload(…, done, cookie)` vs `Feed(…, cookie, done)` argument order | Open |

### Protobuf (`ProtoSchema`, `ProtobufCodec`)

The use of `pb.h` is correct: tag reading, `pb_addlength` with a 1-byte placeholder, `pb_Name` text, 1-based `oneof_idx`, the proto3 `packed` default, `is_proto3` per file, and no clash between `pb_impl.c` (libODC) and `pb.c` (LuaWrappers).

| | Finding | Status |
|---|---|---|
| H | A fragment that refers to itself (`"a": {"$Ref": "a"}`) recursed until the stack overflowed; the oneof path also reset the depth | **Fixed**, with a test |
| L | A Timestamp's `seconds * 1000` overflowed (undefined behaviour) on hostile input; negative seconds wrapped | **Fixed**: out of range is an error |
| L | A descriptor set that stops part way through a tag loaded what came before it | **Fixed**: all of it has to be read. Test added. |
| L | `"MessageIndexes": []` wrote a header that read back as `[0]` | **Fixed**: rejected. Test added. |
| L | Enum aliases: `pb.h` keeps one name per number, so another alias's name can't be written | Open: iterate `field_names` |
| L | A descriptor set made without `--include_imports` gives empty placeholder types instead of an error. `pb.h` loads declared extensions as fields. Editions files are read as proto2. A synthetic oneof is detected by its `_name` only. | Open: document these, or guard them |
| L | A group field that's in the schema fails the whole message (unknown groups are skipped) | Open: skip it |
| Nit | Decoding checks `msg.Proto3` instead of `field.Utf8`; a singular message that appears twice is replaced, not merged; `std::bad_alloc` can leave `Encode`; expired schema cache entries stay | Open |

### KafkaPort

| | Finding | Status |
|---|---|---|
| H | `Subscribe()` dereferenced the consumer unchecked: null if building it failed, or after `PortDown`. `BuildConsumer` wrote the pointer without `atomic_store`. | **Fixed** |
| M | In `Poll`, records were destroyed after the consumer (modern-cpp-kafka requires the reverse) | **Fixed**: declaration order |
| M | The rebalance callback and the producer's delivery callback captured a raw `this`, and the clients can outlive the port (they're held until the drain) | **Fixed**: they check a weak pointer |
| M | An old producer drain could drop the producer of a later session (Down → Up → Down) | **Fixed**: close epoch |
| M | A poll error stopped polling until the next enable (pre-existing); a consumer that failed to build left the poll timer, so `PortUp` refused to run again | **Fixed** |
| L | A quick Down → Up published `DISCONNECTED` and not `CONNECTED` | **Fixed** |
| L | `MaxRecordsInFlight: 0` would never poll | **Fixed**: treated as 1, with an error |
| L | Offsets are committed twice: librdkafka auto-commit, as well as the port's `commitAsync` | Open: set `enable.auto.commit=false` for consumers, or drop the manual commit |
| L | While the codecs are behind, `poll()` isn't called, so a long stall can get the consumer evicted (`max.poll.interval.ms`) | Open: `pause()`/`resume()` instead |
| L | At trace level, dummy events are fed through real (possibly stateful) codecs | Open |
| — | With no broker, shutdown takes about 15 s and logs "shutdown timed out". **1.12.0 does the same** (measured: 17 s), so it isn't a regression. | Pre-existing |
| Nit | `std::atomic_load/store` on `shared_ptr` is deprecated in C++20 (MSVC C4996); use `std::atomic<std::shared_ptr>` where the standard library has it | Open |

### C API and Lua

| | Finding | Status |
|---|---|---|
| H | `translation_drain`'s header said "destroy the engine in `done`", but `done` runs with the callback lock held, so that deadlocks | **Fixed** (docs, in the header, guide and README): signal your own thread from `done`. The lock stays: it's what guarantees no callback after `translation_destroy()`. |
| H | Lua conversions leaked a stack slot for each compile (every `$As` field, every engine build, reload or `odc.Translation{}`), heading for a stack overrun | **Fixed** |
| H | `LuaToJson` (the `odc.Translation` config) didn't grow the Lua stack for deep configs | **Fixed** |
| M | The Lua codec dropped the `FeedPayload` cookie | **Fixed** |
| M | Lua errors raised with C++ objects alive (the `odc.Translation` methods, `FillTemplate`/`CBOREncode`, `emit_events`) skipped their destructors (Lua is built as C, so this is a `longjmp`) | **Fixed** for those; argument checks now report instead of raising |
| M | The Lua codec's docs (`Translation.h`, guide) described signatures the code doesn't have (`dyn` as the 4th argument of `deserialise`, a table of strings from `serialise`/`flush`, a `nil` key) | **Fixed** (docs follow the code) |
| M | Translation libraries skipped the C API version check that ports, transforms and UIs do | **Fixed**: checked whenever a library has `odc_library_init` or `odc_c_api_version` |
| M | A number as a conversion `Name` broke `lua_next` and aborted the process | **Fixed** |
| M | An exception could escape a Lua conversion's `Write`/`Read` (the first call on a thread loads the script) | **Fixed** |
| M | `odc_TranslationFlush`/`Drain` (`extern "C"`) and the Lua `flush`/`drain` had no `try` | **Fixed** |
| M | `CloseTranslationObjects` (and `CloseNetObjects`) are never called, so `TransCtx::dead` is unused. Teardown relies on `__gc` at `lua_close`, which works but isn't what the header describes. | Open: call it from the hosts' destructors, or delete it |
| L | `translation_feed_payload` accepted a null key with a size | **Fixed** |
| L | A Lua key codec's state is used from two threads (`SerialiseNow` locks; strand work doesn't) | Open |
| L | The Lua codec ignores a batch's envelope values, and can't produce an envelope-only result | Open: document, or implement |
| L | `__odc_states` entries for Lua conversions are never removed (they grow with reloads) | Open |
| L | Metamethods on script tables can raise outside protected mode (`lua_getfield` in `EventInfoFromLua` and others) | Open |
| L | `pb.unsafe` is in every Lua host. Scripts already have `io` and `os`, so it adds little risk, but it's raw pointer access. | Open: consider leaving it out |
| Nit | "added in 1.1" comments in `odc_c_api.h`; `register_conversion` -1 means more than "name taken"; `C_VALUE_TEXT` NUL vs size; `TranslationLastError` never cleared; "Author: C API auto-generated" header; no traceback handler on Lua callbacks; `PushJson` truncates at NULs and wraps big uint64s | Open |

### Build, licences, tests

| | Finding | Status |
|---|---|---|
| H | Sparkplug B (EPL-2.0) compiled into libODC had no NOTICE entry; lua-protobuf (MIT) and jsoncons (BSL-1.0, pre-existing) weren't in `NOTICE.txt` | **Fixed**: entries added, plus `3rdPartyLicenses/EPL-2.0.txt` |
| M | `SparkplugBDescriptor.h` had the Apache header for EPL content, and `generate.sh` didn't write any header (or used `/tmp`) | **Fixed**: `generate.sh` writes the EPL header; the bytes are unchanged |
| H | The Sparkplug integration test used TCP ports 20810/20811, the same as the HTTP server tests, so `ctest --parallel` could clash | **Fixed**: 20870/20871 |
| M | "A translator is quiet once the engine is gone" (libLua) couldn't fail: its counter was never incremented | **Fixed** |
| M | "C API translation callbacks stop when the engine is destroyed" couldn't fail (one event, already delivered) | **Fixed**: 500 events in flight |
| M | A message's envelope `<DYN:>` values were never asserted through the C API | **Fixed**: test added |
| M | `PublishSequenceGuarantee` has no test; the test harnesses push into vectors from several threads without a lock, so a `false` test would race | Open |
| L | Drain and cookies aren't tested at engine level (only through the C API, Lua and Sparkplug); Kafka drain on Disable has no test without a broker | Open |
| L | The `CTimes` test conversion pointed at a stack variable through a global registration | **Fixed** (static) |
| L | `ProtobufModuleTest` used `os.tmpname()` and had a misleading name | **Fixed** |
| L | `KafkaPort_tests` `TryBuild` swallows every exception, so `CHECK_FALSE` passes for any failure; fixed temp-file names in the shared temp directory | Open |
| L | Missing licence headers (`Translation_bench/CMakeLists.txt`, `ProtocLua.cpp.in`); `Bench.cpp` pointed at an uncommitted README; a stale comment in `KafkaPort.cpp`; the "synchronous" description of the test helpers; a needless `RawBytes(...) ?` in `ProtobufTests.cpp` | **Fixed** |
| L | `ReloadTests.cpp` and `CatchTestStart.cpp` lack the author block; `level_str` is parsed and unused | Open |
| Nit | On MSVC, `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` exports the `pb_*` symbols from `ODC.dll` (harmless, but the CMake comment only covers non-MSVC); the submodule-init block is duplicated in two CMake files; `TRANSLATION_BENCH` does nothing without `TESTS` | Open |

## Simplifications

- **Engine:** have `BuildReverse` reuse the forward map instead of re-resolving every point's key codec. That rework is what caused the high-severity `Direction::Both` bug. Merge parameters in one place: they're merged in the engine's `Resolve` and again in `CodecCommon::Parse`.
- **Public headers:** move `PostedWork` (which has a mutex and a `once_flag`) and the `Layout.h` structs out of `include/`. They're implementation details, and they make ABI changes costly.
- **CBOR:** `EncodeCBOR` builds a jsoncons `ojson` tree only to get definite lengths. A `cbor_stream_encoder` with `begin_array(size)`/`begin_object(size)` writes the same bytes without the copy (the CBOR path is 5x slower than 1.12). `ShortestFloat` can be `std::to_chars(float)`.
- **Protobuf:** (done: `Framing` uses `pb.h`'s varints and writes its header straight into the `Writer`; the `$Ref`/`$Switch` handling of the checks is one helper.) Index `Collect` by field position to remove the O(n²) lookup and the sort. 
- **Lua:**
  - two `LuaToJson` (network objects and `odc.Translation`, with different depth limits and empty-table handling);
  - three Lua ↔ `odc::Value` converters (they disagree on enums);
  - two JSON → Lua converters.

  One each would do. `EventInfoFromLua` should restore the stack itself, rather than three callers doing it. A non-raising argument helper for all the wrappers would remove most of the Lua error-handling bugs for good.
- **C API:** `ToCValue`/`DynamicToC` and `FromCValue`/the switch in `odc_TranslationFeed` look alike, but `C_DynamicValue` and `C_Value` have different unions and the dynamic one is text only, so merging them wouldn't save code. Left as they are.
- **Tests:** (partly done: the translation helpers are in `Code/tests/TranslationTestHelpers.h`, shared by ODC_tests and libLua_tests, with `IoThreads`/the bench/libLua pools built on `ThreadPool`; `ReloadTests.cpp` has one `Watch`/`WaitFor`.) Still copied: shared helpers are copied across executables (`IoThreads`/`Threads`, `TestEngine`/`AsyncEngine`, `MakeAnalog`, `WaitFor`, `StartupDatacon` in two places, the `Watch`/`WaitFor` lambdas written four times in `ReloadTests.cpp`). A `Code/tests/common` header would remove most of this. A port allocator, or a ctest `RESOURCE_LOCK`, would stop TCP port clashes for good.

## Tech debt vs functionality

**What the work buys.** It's a lot of functionality for the size:
- Kafka (and C, and now Lua) ports can speak arbitrary JSON, CBOR, Protobuf (including Sparkplug B, with node births, deaths and rebirths) or text protocols, described in config rather than code.
- It batches, uses variants and port-supplied values, and finds points by alternative identities.
- Conversions are pluggable, from C or Lua.
- The async model removes the old lock-per-message, and makes stateful (Lua) codecs possible.
- The Protobuf runtime is about 1.3k lines of our own code on a 1.7k-line MIT header, after a 40k-line generated amalgamation that didn't build as C++ on MSVC.

**What it costs:**
- **Performance:** a Template serialise is about 10% slower than 1.12, and CBOR about 5x (1.7 µs an event), because of the layout → `Data` → `ojson` → bytes pipeline. Memory per point is about 2x, and building 60,000 points takes 0.4 s. That's acceptable for the rates involved, and the CBOR item above recovers most of it.
- **Surface area:**
  - the public headers expose internals;
  - C API 2.0 has about 40 entry points;
  - a 1.3k-line config guide, and old options that are ignored rather than rejected (D17d).

  That last one is a deliberate trade: no compatibility layer, at the cost of silent misconfiguration. The TLDR at the top of the guide mitigates it. A config schema would catch it.
- **Concurrency debt:** most of the bugs found here are lifetime and ownership ones: objects that outlive their owner while work drains, raw `this` captures, mixed atomic and plain access. They're the price of the async model. The fixes are local, but the pattern needs a rule (weak captures in every callback, a single owner per port's state). Otherwise the next port repeats them.
- **Duplication:** converters, matchers, registries and test helpers each exist in two or three copies. Small, but it's how semantics drift (enums as numbers in one place and text in another).

**On balance** the functionality justifies the debt. Before more codec features, the best investments are the eight open items, the Lua argument/stack rule, a smaller public header surface, and shared test helpers.

## Docs and examples (done in this review)

- **`TranslationConfig.md`:**
  - a TLDR for moving a 1.12 Kafka config, at the top;
  - corrected "old options stop with an error": they're ignored (D17d);
  - removed `_RAW` placeholders it still recommended;
  - "current"/"as now" now say 1.12;
  - `PublishSequenceGuarantee` marked as new;
  - templates now match the whole message;
  - the Lua function table and the drain advice follow the code.
- **`README.md`:**
  - the C API section described standalone `odc_*` helpers that don't exist; now it describes the `C_ODC_HostAPI` table, including translation;
  - `TranslationLibraries` added to the main config keys;
  - the datetime defaults sentence corrected.
- **Lua:**
  - `LuaPortDoco.lua` has a translation section (`FillTemplate`, `CBOREncode`, `odc.Translation`, `pb`/`protoc`), checked by running it;
  - the LuaWrappers README and `Translation.h` corrected.
- **Examples:**
  - every example config that uses translation loads with no errors other than the missing broker: `Sim-Kafka-JSON`, the three `Kafka-Route-By-Id`, `Kafka-Template-PointFields`, `EverythingInOne` and `SelfDocumentingLuaPort`;
  - `Kafka-DOE-DNP3` has no main config to run;
  - corrected a log message quoted in the `Kafka-Template-PointFields` README.
- **`RELEASE_NOTES`:** a 1.13.0 draft. **Source comments** now point at the shipped guide, not the design draft.
