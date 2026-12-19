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

1. **(Documented.) `Drain` waits for nothing to be pending**, so input that keeps arriving can postpone it. That's by design: stop the input, drain, then destroy. The headers, the guide and the Lua README say so.
2. **(Fixed, with an atomic shared pointer.) Outputs and the engine's lifetime.** The ports, the C API and the Lua object already call outputs through weak references. The engine now swaps its outputs as a whole (`std::atomic_load`/`atomic_store`), so `SetOutputs` is safe at any time, and an output that holds the last reference to the engine hands it to an io thread, so it's never destroyed inside its own output (that deadlocked a Lua translator).
3. **(Fixed: now one list per layout, switch-only fields left out.) The default point identity merged every variant's `<POINT:>` fields into one list** (`Layout.cpp` ~385, `StructuredCodecs.cpp` ~372). A Sparkplug-like `data` message (alias only) can't resolve when `birth` adds `Name`. The built-in Sparkplug codec avoids this only because it sets `PointIdentities` explicitly. This needs a decision: one identity per variant, or one list per variant.
4. **(Fixed.) A `$OnRangeError` override on a field that inherits from `Fields`** now makes the conversion again with the new policy (the field keeps its conversion name and options). Test added.
5. **(Fixed.) Number ↔ text:** text is the shortest that reads back the same (`fmt`), and parsing is in the C locale (`strtod_l`). `EventInfo::GetPayloadString()` uses the same helper (`NumberToString`) for the analog types, so the text is the same everywhere (translation, logs, UIs): expect `230.5` where 1.12 had `230.500000`.
6. **(Fixed.) Kafka consumer state** is owned by the state strand: polling, `PortUp`/`PortDown` and the offsets all run there, and the consumer's rebalance callback only gets a weak reference to it. The mutex and the atomic shared pointer are gone.
7. **(Fixed.) Sparkplug `bdSeq`** is an `Int64` (datatype 4): the 3.0 specification says so in `tck-id-message-flow-edge-node-birth-publish-nbirth-payload-bdSeq` and the NDEATH requirement, and in its examples.
8. **(Done, differently.) Regex matching:** regex stays (production builds use libc++). The hand-written `MatchPieces` is gone: Template and Text layouts share one `PlaceholderPattern` that builds the regex from the pieces.

## Findings by area

Severity: **H**igh, **M**edium, **L**ow. "Fixed" means fixed in this review.

### Engine, layouts, conversions (`Code/Libs/ODC`, public headers)

| | Finding | Status |
|---|---|---|
| H | `Direction::Both`: the reverse build overwrote each mapped point's payload serialiser with null, so `PayloadVariants()` was empty for mapped points | **Fixed**, with a test |
| H | `<ITEMS>` in an Item layout dereferenced null when written | **Fixed**: `<ITEMS>`/`<ITEMCOUNT>` outside an envelope is a config error. Test added. |
| H | `Serialise`/`SerialiseBatch` on a `Reverse`-only engine dereferenced null | **Fixed**: an error to the output, and `done(false)`. Test added. |
| M | `Range` with `Increment: 0` looped forever; `Stop` at the largest index wrapped (pre-existing in 1.12) | **Fixed**: 0 is skipped with an error, and the loop is counted. Test added. |
| M | `Drain` waits for the count to reach 0 (open item 1) | **Documented** (stop the input first) |
| M | Outputs can be called during/after engine destruction (open item 2) | **Fixed** |
| M | Envelope-only variants still evaluate the Item layout; an `Envelope` with no `Item` is rejected; `LayoutHasItems` walks the tree for each message | **Fixed**: `EnvelopeHasItems` is computed once for each layout set |
| M | Default identity across variants (open item 3) | **Fixed**: one list for each layout, and fields that only switch left out |
| M | `$OnRangeError` override ignored (open item 4) | **Fixed** |
| M | Locale and precision in number text (open item 5) | **Fixed** |
| M | Regex template matching (open item 8) | **Done**: one regex path for Template and Text layouts |
| L | `Scale` read multiplied by `1/Factor` (rounding: `3 * (1/10)` isn't `0.3`) | **Fixed** |
| L | `Float32` clamp cast an out-of-range double to float (undefined behaviour) | **Fixed** |
| L | A key with `<DYN:>` in a batch didn't see the envelope's values | **Fixed** |
| L | Dates are parsed into nanoseconds, so years outside 1677–2262 overflow instead of failing | **Fixed**: the date and the time of day are read separately (`date::fields`), and the milliseconds are made from them, so any year is right and the 9 fractional digits stay. Test added. |
| L | Port-level option errors are logged and defaulted; codec-level ones throw | **Fixed**: an unknown `KeyClashDetection`, `PointTranslationSource`, `OctetStringFormat`, `OnRangeError` or `ServerType`, a `MaxRecordsInFlight` of 0 and a `NativeKafkaProperties` member that isn't a simple value stop the port being made (the application makes a null port, as for any bad config). Entries of a point map are still skipped with an error. |
| L | UUIDs come from an `mt19937_64` seeded with 32 bits | **Fixed**: seeded from a `seed_seq` of 8 random numbers |
| L | `uint64` index → `size_t` truncates on 32-bit; `ReverseKeyHash` 64-bit constant on 32-bit | **Fixed**: an index that's too big is an error, and the hash constant is a `size_t` |
| L | `<QUALITY:x>` and `<PAYLOAD:part>` names are only checked per event | **Fixed**: checked when the codec is made (`CheckFieldRef`) |
| Nit | Identical ternary, unused `allow_override`, dead `Value v`, unused `JsonKeyText`, missing `<cerrno>`/`<cctype>`/`<cstdio>`, duplicated header comment in `Codecs.h`, `PublishSequenceGuarantee` missing from the documented member list | **Fixed** |
| Nit | The unused members were removed (`FieldSpec::Policy` is read when a field inherits, so it stays) | **Fixed**: `DynamicOf` is in `Layout.cpp`; the lone `;` that uncrustify left is gone (braces); `Deserialise` takes `(variant, cookie, done)`, as `Serialise` does |

### Protobuf (`ProtoSchema`, `ProtobufCodec`)

The use of `pb.h` is correct: tag reading, `pb_addlength` with a 1-byte placeholder, `pb_Name` text, 1-based `oneof_idx`, the proto3 `packed` default, `is_proto3` per file, and no clash between `pb_impl.c` (libODC) and `pb.c` (LuaWrappers).

| | Finding | Status |
|---|---|---|
| H | A fragment that refers to itself (`"a": {"$Ref": "a"}`) recursed until the stack overflowed; the oneof path also reset the depth | **Fixed**, with a test |
| L | A Timestamp's `seconds * 1000` overflowed (undefined behaviour) on hostile input; negative seconds wrapped | **Fixed**: out of range is an error |
| L | A descriptor set that stops part way through a tag loaded what came before it | **Fixed**: all of it has to be read. Test added. |
| L | `"MessageIndexes": []` wrote a header that read back as `[0]` | **Fixed**: rejected. Test added. |
| L | Enum aliases: `pb.h` keeps one name per number, so another alias's name couldn't be written | **Fixed**: the names table is read as well |
| L | A descriptor set made without `--include_imports` gives empty placeholder types instead of an error. `pb.h` loads declared extensions as fields. Editions files are read as proto2. A synthetic oneof is detected by its `_name` only. | **Documented** in the guide |
| L | A group field that's in the schema fails the whole message (unknown groups are skipped) | **Fixed**: it's skipped, as a field that isn't known is |
| Nit | Decoding checks `msg.Proto3` instead of `field.Utf8`; a singular message that appears twice is replaced, not merged; `std::bad_alloc` can leave `Encode`; expired schema cache entries stay | **Fixed**: `field.Utf8`; a message that comes twice is merged (read as one, after the other); `bad_alloc` is a `TranslationError`; expired cache entries are dropped |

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
| L | Offsets are committed twice: librdkafka auto-commit, as well as the port's `commitAsync` | **Fixed**: the consumer port sets `enable.auto.commit` to `false` itself (and warns if the config says `true`) |
| L | While the codecs are behind, `poll()` isn't called, so a long stall can get the consumer evicted (`max.poll.interval.ms`) | Left: the client rejoins at the next poll, so it recovers |
| L | At trace level, dummy events are fed through real (possibly stateful) codecs | Left: it's the trace-level check of what each point would send (as in 1.12) |
| — | With no broker, shutdown takes about 15 s and logs "shutdown timed out". **1.12.0 does the same** (measured: 17 s), so it isn't a regression. | Pre-existing |
| Nit | `std::atomic_load/store` on `shared_ptr` is deprecated in C++20 (MSVC C4996); use `std::atomic<std::shared_ptr>` where the standard library has it | Open |

### C API and Lua

| | Finding | Status |
|---|---|---|
| H | `translation_drain`'s header said "destroy the engine in `done`", but `done` runs with the callback lock held, so that deadlocks | **Fixed** (docs, in the header, guide and README): signal your own thread from `done`. The lock stays: it's what guarantees no callback after `translation_destroy()`. |
| H | Lua conversions leaked a stack slot for each compile (every `$As` field, every engine build, reload or `odc.Translation{}`), heading for a stack overrun | **Fixed** |
| H | `LuaToJson` (the `odc.Translation` config) didn't grow the Lua stack for deep configs | **Fixed** |
| M | The Lua codec dropped the `Deserialise` cookie | **Fixed** |
| M | Lua errors raised with C++ objects alive (the `odc.Translation` methods, `FillTemplate`/`CBOREncode`, `emit_events`) skipped their destructors (Lua is built as C, so this is a `longjmp`) | **Fixed** for those; argument checks now report instead of raising |
| M | The Lua codec's docs (`Translation.h`, guide) described signatures the code doesn't have (`dyn` as the 4th argument of `deserialise`, a table of strings from `serialise`/`flush`, a `nil` key) | **Fixed** (docs follow the code) |
| M | Translation libraries skipped the C API version check that ports, transforms and UIs do | **Fixed**: checked whenever a library has `odc_library_init` or `odc_c_api_version` |
| M | A number as a conversion `Name` broke `lua_next` and aborted the process | **Fixed** |
| M | An exception could escape a Lua conversion's `Write`/`Read` (the first call on a thread loads the script) | **Fixed** |
| M | `odc_TranslationFlush`/`Drain` (`extern "C"`) and the Lua `flush`/`drain` had no `try` | **Fixed** |
| M | `CloseTranslationObjects` (and `CloseNetObjects`) are never called | **Removed**, with `CloseHttpObjects`, `HttpClientObj::CloseForPort` and the contexts' `dead` flags: closing is up to the script, and what's left is torn down with the Lua state by `__gc` |
| L | `translation_deserialise` accepted a null key with a size | **Fixed** |
| L | A Lua key codec's state is used from two threads (`SerialiseNow` locks; strand work doesn't) | **Fixed**: a key script can't use the things that call back on the strand (`odc.msTimerCallback`, `odc.msCoroutineLoop`, `odc.Translation`), so only the locked `key()` ever uses its state |
| L | The Lua codec ignores a batch's envelope values, and can't produce an envelope-only result | **Fixed**: the codec functions were redesigned (`serialise_batch(items, envelope, ...)`, `odc.emit_events{envelope=, items=}`); envelope-only results are `items = {}` |
| L | `__odc_states` entries for Lua conversions are never removed (they grow with reloads) | **Fixed**: each thread drops the state of a conversion that's gone, and closes the Lua state of a script that's gone, when it next runs a conversion |
| L | Metamethods on script tables can raise outside protected mode (`lua_getfield` in `EventInfoFromLua` and others) | **Fixed where it matters**: the tables that the codec reads after the script's call has returned (`deserialise()`'s events) are read with `GetFieldRaw` (no metamethods). Everywhere else the read is inside a C function that the script called, so an error goes to the script's own `pcall`. Tables that get fields through a metatable don't work as returned events. |
| L | `pb.unsafe` is in every Lua host. Scripts already have `io` and `os`, so it adds little risk, but it's raw pointer access. | Open: consider leaving it out |
| Nit | C API nits: "added in 1.1", `register_conversion`'s -1, `C_VALUE_TEXT` NUL vs size, `TranslationLastError` never cleared, the "auto-generated" author, no traceback on Lua callbacks, `PushJson` | **Fixed**: the comments say what's true, the last error is cleared by each call, the author is Neil Stephens, errors from the codec's Lua callbacks have a traceback (`PCallTraceback`), `PushJson` keeps NULs and doesn't wrap big unsigned numbers |

### Build, licences, tests

| | Finding | Status |
|---|---|---|
| H | Sparkplug B (EPL-2.0) compiled into libODC had no NOTICE entry; lua-protobuf (MIT) and jsoncons (BSL-1.0, pre-existing) weren't in `NOTICE.txt` | **Fixed**: entries added, plus `3rdPartyLicenses/EPL-2.0.txt` |
| M | `SparkplugBDescriptor.h` had the Apache header for EPL content, and `generate.sh` didn't write any header (or used `/tmp`) | **Fixed**: `generate.sh` writes the EPL header; the bytes are unchanged |
| H | The Sparkplug integration test used TCP ports 20810/20811, the same as the HTTP server tests, so `ctest --parallel` could clash | **Fixed**: 20870/20871 |
| M | "A translator is quiet once the engine is gone" (libLua) couldn't fail: its counter was never incremented | **Fixed** |
| M | "C API translation callbacks stop when the engine is destroyed" couldn't fail (one event, already delivered) | **Fixed**: 500 events in flight |
| M | A message's envelope `<DYN:>` values were never asserted through the C API | **Fixed**: test added |
| M | `PublishSequenceGuarantee` has no test; the test harnesses push into vectors from several threads without a lock | **Fixed**: the harnesses lock, and there's a test |
| L | Drain and cookies aren't tested at engine level (only through the C API, Lua and Sparkplug); Kafka drain on Disable has no test without a broker | **Fixed** for the engine (a direct test). Kafka drain still has no test without a broker. |
| L | The `CTimes` test conversion pointed at a stack variable through a global registration | **Fixed** (static) |
| L | `ProtobufModuleTest` used `os.tmpname()` and had a misleading name | **Fixed** |
| L | `KafkaPort_tests` `TryBuild` swallows every exception; fixed temp-file names in the shared temp directory | **Fixed**: a failure has to say what the test expects, and the files are in a directory of their own |
| L | Missing licence headers (`Translation_bench/CMakeLists.txt`, `ProtocLua.cpp.in`); `Bench.cpp` pointed at an uncommitted README; a stale comment in `KafkaPort.cpp`; the "synchronous" description of the test helpers; a needless `RawBytes(...) ?` in `ProtobufTests.cpp` | **Fixed** |
| L | `ReloadTests.cpp` and `CatchTestStart.cpp` lack the author block; `level_str` is parsed and unused | **Fixed** |
| Nit | MSVC exports the `pb_*` symbols; the submodule-init block is duplicated; `TRANSLATION_BENCH` does nothing without `TESTS` | **Fixed**: the CMake comment says so for MSVC, LuaWrappers relies on libODC's init, and CMake warns about `TRANSLATION_BENCH` without `TESTS` |

## Simplifications

Done:
- **Engine:** `BuildReverse` reuses a point's forward resolution in a `Both` engine (`ForwardPoint::LiteralKey`; `ResolvePoint` has no out-parameters). Codec parameters are merged in one place, `ResolveCodecParams()`, which also checks `RequiredParams` (a Lua codec used to skip that check).
- **Public headers:** `Layout.h` is in `Code/Libs/ODC` and `PostedWork` is in `Codecs.h` (`SyncSerialiser`/`SyncDeserialiser` have out-of-line constructors and drains).
- **CBOR:** `EncodeCBOR` writes through `cbor_bytes_encoder` with definite lengths (the sizes are given to `begin_array`/`begin_object`), with no `ojson` tree: about 20% faster and 10 fewer allocations an event (the rest of the cost is the layout pipeline). `ShortestFloat` is left: `std::to_chars(float)` isn't there on every CI target.
- **Protobuf:** `Collect` fills a slot for each field (the fields are in the order of their numbers), so there's no `find_if` and no sort.
- **Lua:** one `LuaToJson` (`UtilWrappers`; the TLS config uses a depth of 3), one `PushJSON` (null as text or nil), one `PushFieldValue`/`FieldValueFromLua` (an enumerated value is its `odc.*` integer everywhere, conversions included). `EventInfoFromLua` restores the stack itself (`StackGuard` is in `LuaHelpers.h`). `JSONFromLua` is a different thing (a printable form of any value, for `odc.EncodeJSON`) and stays.
- **C API:** `ToCValue`/`DynamicToC` and `FromCValue`/the switch in `odc_TranslationFeed` look alike, but `C_DynamicValue` and `C_Value` have different unions and the dynamic one is text only, so merging them wouldn't save code. Left as they are.
- **Tests:** (partly done: the translation helpers are in `Code/tests/TranslationTestHelpers.h`, shared by ODC_tests and libLua_tests, with `IoThreads`/the bench/libLua pools built on `ThreadPool`; `ReloadTests.cpp` has one `Watch`/`WaitFor`.)

Left:
- **Lua:** a non-raising argument helper for all the wrappers would remove most of the Lua error-handling bugs for good, but it's a rewrite of every wrapper. Better as a rule for new code.
- **Tests:** `MakeAnalog` (the bench, `ConnectorTestHelpers.h` and `TranslationTestHelpers.h` have different signatures), `StartupDatacon` (Integration and Reload tests) and the port allocator / `RESOURCE_LOCK` for TCP port clashes.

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
  - non-topological modules (UIs, translation, log sinks) load from `Plugins`, by their entry points (replaces `TranslationLibraries` and libODC loading LuaWrappers);
  - the datetime defaults sentence corrected;
  - the C API section follows the 2.0 re-think (`odc_<kind>_<verb>`, uniform `create(type, name, config_json)`, a transform pass callback handle, C plugins removed, port-owned translation (`PortTranslation`, also in the LuaPort and KafkaPorts; `odc.Translation` is gone), `C_<Enum>_<Value>`).
- **Lua:**
  - `LuaPortDoco.lua` has a translation section (`FillTemplate`, `CBOREncode`, the port's translation, `pb`/`protoc`), checked by running it;
  - the LuaWrappers README and `Translation.h` corrected.
- **Examples:**
  - every example config that uses translation loads with no errors other than the missing broker: `Sim-Kafka-JSON`, the three `Kafka-Route-By-Id`, `Kafka-Template-PointFields`, `EverythingInOne` and `SelfDocumentingLuaPort`;
  - `Kafka-DOE-DNP3` has no main config to run;
  - corrected a log message quoted in the `Kafka-Template-PointFields` README.
- **`RELEASE_NOTES`:** a 1.13.0 draft. **Source comments** now point at the shipped guide, not the design draft.
