# libODC generic payload (de)serialisation – design plan

Status: design agreed (D1–D14). **Phase 0 (regression tests + current-behaviour docs) is done**; nothing else is implemented.
Last updated: 2026-12-07

Documents:
- `Code/Libs/ODC/TranslationConfig.md` – config reference for the **current** behaviour (with a roadmap section).
- `Design/PayloadSerialisation/TranslationConfig_v2.md` – the **proposed** config reference and migration guide (a design draft: the shipped guide is `Code/Libs/ODC/TranslationConfig.md`, which supersedes it).
  Where it differs from the draft configs below (e.g. `DefaultPayloadCodec`/`PayloadCodec` rather than
  `"Default": {"Payload": ...}`, and **`$`-prefixed layout directives**: `$Field`, `$As`, `$Switch`, `$Ref`, ... rather than the bare
  `Field`/`As`/`Switch`/`Ref` in the drafts), **v2 wins**: the names below are from earlier in the discussion.
- `Design/PayloadSerialisation/upb_PoC/` – protobuf proof of concept.
- `Design/PayloadSerialisation/lpb_PoC/` – the same with starwing's `pb.h` instead of upb (stand-alone repo with CI; decides whether upb is replaced).

## Goal

Provide common, flexible payload tooling in libODC so payload-agnostic ports (Kafka, MQTT, web APIs via
LuaPort, etc.) don't each implement their own serialisation. Benchmark for "flexible enough":
**Sparkplug B can be implemented as an option of a generic MQTT port**, using the generic serialiser
(Sparkplug session/state logic stays in the port).

Constraints / decisions so far:
- API breakage is acceptable (out-of-tree use ~nil). C/Lua API back-compat nice-to-have, not required.
- User/dynamic data is **port-local** (not carried in EventInfo between ports). No new EventTypes for now.
- Dependencies allowed, but must be weighed (build complexity, licence, features, portability).
- Protobuf for both keys and payloads; compromise on keys is acceptable.
- Keep both the regex Template codec (non-JSON text) and a new structured JSON codec.
- Conditionals: fixed, load-time-checkable set; anything more complex → Lua.

## Current state (as of this plan)

- `include/opendatacon/Translation.h`: `ISerialiser` / `IDeserialiser`, `TranslationFactory` registry
  keyed by closed enum `EventTranslationMethod` {Lua, Template, CBOR}; `KeyTranslationMethod` {Literal, Template, CBOR, Lua}.
- `Spec` = {Content string, Origin}.
- `Serialise(event, SenderName, extra_fields)`; `TrySerialise` (const) for serialiser-driven deferral; `DeserialiseAll`.
- `KeyContext` (key bytes, `Hint`, `PointResolver`) for deserialisation.
- Template (regex) and CBOR (JSON-shaped layout with bare placeholder strings, e.g. `"INDEX"`) each
  re-implement the placeholder vocabulary, static analysis (`FindNonStaticElement`) and key-hint conflict rules.
- Lua implementation lives in LuaWrappers and is registered/loaded dynamically.
- Config keys today (TranslationEngine): `TranslationMethod`, `KeyTranslationMethod`, `DefaultTemplate`,
  `DefaultCBORStructure`, `DefaultLua[File]`, `DefaultKey[Template|CBORStructure|Lua|LuaFile]`,
  per-point `Template`/`Lua`/`LuaFile`/`Key*`, `PointTranslationMap`, `PointTranslationSource`,
  `KeyClashDetection`, `DateTime*`, `OctetStringFormat`, `RegexEscapeTemplates`.
- Users: TranslationEngine (KafkaPort), LuaWrappers, tests.

## Sparkplug B as requirements driver

| Sparkplug feature | Serialiser requirement |
|---|---|
| Payload = envelope + repeated `Metric`; NBIRTH carries all metrics | Envelope + repeated items (explicit batching) |
| `seq` (0–255) per message, `bdSeq` | Port-local dynamic values (`DYN:x`) at envelope level |
| `alias` in NDATA, `name` in NBIRTH | Per-point static fields + **named layout variants** (birth vs data) |
| `datatype` + `oneof value` | Conditional mapping (by EventType / point field value) |
| Quality via metric `properties` (PropertySet: parallel keys/values arrays) | Literal arrays/sub-messages containing placeholders |
| Inbound NDATA identifies by alias only; NBIRTH by name | Point resolution from payload fields, with **alternative identities** |
| Topic `spBv1.0/<group>/<NBIRTH|NDATA>/<node>[/<device>]` | Variant applies to **key/topic** too |
| Birth/death certs, rebirth, STATE | Port logic (generic MQTT port Sparkplug mode), NOT serialiser |

## Proposed architecture

### Layer 1 – Field model (libODC core)
- Typed value: `variant<null, bool, int64, uint64, double, string, bytes>`.
- Field references: event fields (INDEX, PAYLOAD, TIMESTAMP, QUALITY, EVENTTYPE, SOURCEPORT, SENDERNAME, ...),
  `POINT:x` (static per point), `DYN:x` (port-supplied, dynamic), `NOW` (wall clock), constants.
- Each field: typed getter (serialise) + setter (deserialise), with explicit coercion rules.
- Centralised: placeholder parsing, static analysis (DYN:x/NOW always non-static), key-hint/payload conflict rules.

### Layer 2 – Codecs (one per format, registered by **string name**)
- Template (regex), JSON (structured, new), CBOR, Protobuf, Avro (future), Lua.
- Codec gets its own **JSON config object** (replaces `Spec` string).
- Config can define: envelope layout, item layout, named variants (e.g. `birth`, `data`), reusable fragments.
- Codecs other than core ones may live in optionally-loaded libs (like LuaWrappers).

### Layer 3 – Framing (optional wrapper around codec output)
- e.g. Confluent schema-registry framing (magic byte + schema id [+ protobuf message indexes]),
  length-prefix. Shared by Avro/Protobuf.

### Interface sketch (draft v3 – async output model)

All translators (serialisers and deserialisers) push results to an **output** registered at creation, instead of
returning them. Stateful translators (Lua) run every call on their own strand – no locks. Stateless codecs derive
from a sync helper base that calls the output inline (no strand, no locks, no extra latency).

```cpp
struct SerialiseContext {                  // passed by const&: a translator that keeps it (Lua, on its strand) copies what it needs
  std::shared_ptr<const EventInfo> Event;
  std::string SenderName;
  std::shared_ptr<const TypedPointFields> PointFields;   // pre-typed per codec (D3)
  DynamicFields Dynamic;                   // port-local, typed (small flat vector; empty costs nothing)
  std::string Variant;                     // D5
};

struct MessageOut { std::vector<uint8_t> Key; std::vector<uint8_t> Payload; std::string Variant; };
struct EventsOut {
  DynamicValues Envelope;                  // DYN:x captured at envelope level (e.g. Sparkplug seq)
  struct Item { std::shared_ptr<EventInfo> Event; DynamicValues Dynamic; };
  std::vector<Item> Items;                 // in publish order
};

using MessageSink = std::function<void(std::vector<MessageOut>)>;   // may be called any time, any number of times
using EventSink   = std::function<void(EventsOut)>;
using ErrorSink   = std::function<void(const std::string&)>;       // per-input failures (decode error etc.)

class ISerialiser {
public:
  virtual ~ISerialiser() = default;
  virtual void SetOutput(MessageSink, ErrorSink) = 0;              // before first use
  virtual void Feed(const SerialiseContext&) = 0;                  // 0..n messages may result, now or later
  virtual void FeedBatch(const std::vector<SerialiseContext>& items, const DynamicFields& envelope, const std::string& variant);  // port-driven batching
  virtual void Flush() {}                                          // request: emit anything held back
  virtual StaticAnalysis Analyse(SourceLookupMethod) const;
};

class IDeserialiser {
public:
  virtual ~IDeserialiser() = default;
  virtual void SetOutput(EventSink, ErrorSink) = 0;
  virtual void Feed(const uint8_t* payload, size_t size, const KeyContext& key, const std::string& variant = {}) = 0;   // copied only by a translator that keeps it
  virtual void Flush() {}
  virtual std::vector<std::vector<std::string>> PointIdentities() const;  // D7
};

// helper for stateless codecs: implement pure functions, Feed() calls them and the sink inline
class SyncSerialiser : public ISerialiser {
protected:
  virtual std::vector<uint8_t> Encode(const SerialiseContext&) const = 0;
  virtual std::vector<uint8_t> EncodeBatch(const std::vector<SerialiseContext>&, const DynamicFields&, const std::string&) const;
};
class SyncDeserialiser : public IDeserialiser { protected: virtual EventsOut Decode(const uint8_t*, size_t, const KeyContext&, const std::string&) const = 0; };
```

Notes:
- `TrySerialise` and Lua's "return nil to defer" are gone: deferral is just "didn't emit yet". `Flush` is a
  request whose results arrive through the same sink.
- Ownership: inputs are borrowed for the call. A translator that processes later (on a strand) copies what it needs, so stateless codecs, the
  common case, copy nothing. `KeyContext` keeps a pointer to the engine-owned `PointResolver` (immutable, outlives translators).
- Load-time work (sensible now, no added complexity): layouts compile to a tree of resolved nodes; each field's conversion, `Fields` entry and
  alias are resolved at load (no lookup by name per event); `$Switch` cases are converted at load to values of the switched field's type, so
  matching doesn't format text per event; static keys are built once.
- Deferred until profiling says so (internal, so they don't lock anything in): non-owning value views on the write path, a shared buffer for
  static keys instead of a copy per event, datetime caching, a scanner instead of regex for templates, a dense/hash point table instead of the
  ordered map. The interfaces above allow all of them.
- Lifetime: sinks must not fire after the owner is torn down – same handler-tracker / weak_ptr pattern as the other
  Lua wrappers; translator destructor (or a `Shutdown()`) drains/cancels its strand.
- Ordering: output per translator is ordered (strand / inline). Across *different* translators (e.g. some points
  inline-codec, others Lua) relative order can differ from event arrival – document; Kafka only guarantees per
  partition anyway.
- Ports must accept unsolicited sink calls (e.g. Lua timer emits). Back-pressure is the port's concern.

### Interface sketch – conversions and field types (2026-12-09)

Every field has a **static type**, known when the layout is compiled, and a runtime `Value` (the scalar variant above: enums and flags are carried as
integers, and the static type says what they mean). Conversions are chosen and compiled at load; the hot path only runs compiled ones.

```cpp
enum class FieldType { Bool, Int, UInt, Double, Text, Bytes, Time,                      // Time: ms since epoch
                       EventType, ControlCode, CommandStatus, ConnectState, QualityFlags,
                       Composite };                                                     // a whole payload with parts
struct TypeRef { FieldType Type; EventType Payload = EventType::BeforeRange; };          // Payload says which, for Composite

struct ConversionSpec {                        // everything Compile() may look at
  TypeRef From, To;                            // event side, message side (To from the descriptor / natural type / text)
  const Json::Value& Options;                  // the field's other members ("Factor", "Map", "Zone", ...)
  OnRangeError Policy;
  const DateTimeOptions& DateTimeDefaults;     // codec, then port
  OctetStringFormat OctetStrings;
  bool Reading;                                // compile for reading too: a conversion that can't is a config error
};

class ICompiledConversion {                    // immutable, shared, called from any thread
public:
  virtual ~ICompiledConversion() = default;
  virtual ConvResult Write(const Value& in, Value& out) const = 0;   // event -> message
  virtual ConvResult Read(const Value& in, Value& out) const = 0;    // message -> event
};                                             // ConvResult: Ok, or the OnRangeError case (with text), applied by the caller

class IConversionType {
public:
  virtual ~IConversionType() = default;
  virtual std::string_view Name() const = 0;
  // checks the types and options; returns nullptr with the reason if it can't
  virtual std::shared_ptr<const ICompiledConversion> Compile(const ConversionSpec&, std::string& error) const = 0;
};

class ConversionRegistry {                     // global, like TranslationFactory
public:
  static void Register(std::shared_ptr<const IConversionType>);    // a name that's taken: throws (the library fails to load)
  static const IConversionType* Find(std::string_view name);        // lazy-loads a library by name, as for codecs
  static const IConversionType& Default(TypeRef from, TypeRef to);  // the built-in default for a pair of types
};
```

- **Built-ins are ordinary registered conversions**, like any other. Compiled at load, so choosing one costs nothing per event; how a
  compiled conversion is called (a virtual call) can be changed internally later if profiling says so.
- **Registering from C** (C API, D14): `odc_register_conversion(name, compile_cb, write_cb, read_cb, free_cb, user_ptr)`, with a tagged-union C
  value and the type/option JSON passed to `compile_cb` (which returns an opaque state for `write_cb`/`read_cb`). Callbacks can be called from any
  thread, at the same time: the C code has to be thread-safe.
- **Registering from Lua**: a script calls `odc.register_conversion{ Name=..., Compile=function(spec) ... end, Write=function(state, v) ... end,
  Read=... }`. Conversions must be **pure** (no state shared between calls): each thread that runs one gets its own Lua state, loaded from the
  same script on first use, so there are no locks (D10). A Lua conversion costs a Lua call per value, which is the user's choice.
- **Loading conversion libraries and scripts**: built-in optional libraries are found through the lazy-load table. A user library or Lua script
  is named in the **main config**, `"TranslationLibraries" : ["libAcmeConversions", "conversions/acme.lua"]`, loaded before any port is built
  (registrations are global, so they can't come from one port's config). The same list can load codec types later.

### Batching decision
- **Port-driven batching**: `FeedBatch(items, envelope, variant)` – port decides what goes in a message and when
  (Sparkplug births). A codec without an envelope gives one message per item.
- **Translator-driven deferral/aggregation**: any translator may hold inputs and emit later via its sink (Lua:
  hold analogs until a control; build a DOE from many events). `Flush()` releases.
- Generic count/time/size buffering (if wanted) = separate libODC helper (`BatchAccumulator`) on top of `FeedBatch`.

## Draft configs

> **Superseded.** These drafts are the reasoning that led to the design, and use the early syntax (no `$` on directives, `<QUALITY_RAW>`,
> `<DATETIME>`, ...). The config language is defined by `TranslationConfig_v2.md`; where they differ, it wins.

Conventions proposed (all subject to the decisions below):
- `"Codecs"`: named codec definitions; points/defaults reference codecs by name for payload and key.
- Placeholders are always `<NAME>` (Template syntax) in every codec. A string that is *exactly* one
  placeholder yields a typed value; a string with surrounding text is string interpolation. (Breaks the
  current CBOR bare `"INDEX"` syntax – see D1.)
- Optional explicit form `{"Field": "<PAYLOAD>", "As": "uint32", "OnRangeError": "Error"}` for coercion control.
- `{"Switch": "<EVENTTYPE>", "Cases": {...}, "Default": ...}` for conditionals; switch on event type or `POINT:x`.
- `{"Ref": "fragment-name"}` to reuse a named fragment.
- `"<ITEMS>"` marks where batched items go inside an envelope.

### A. Kafka – structured JSON (replacement for today's Template/JSON usage)

```jsonc
"Codecs" : {
  "json-value" : {
    "Type" : "JSON",
    "Item" : {"Site":"<POINT:Site>", "Device":"<POINT:Device>", "Name":"<POINT:Name>",
              "Value":"<PAYLOAD>", "Quality":"<QUALITY>", "TS":"<TIMESTAMP>"},
    // optional: when the port batches, wrap items like this
    "Envelope" : {"Producer":"odc", "Count":"<ITEMCOUNT>", "Points":"<ITEMS>"}
  },
  "key-id" : { "Type":"Template", "Template":"<POINT:Site>/<POINT:Device>/<POINT:Name>" }
},
"Translation" : {
  "Default" : { "Payload":"json-value", "Key":"key-id" },
  "PointTranslationMap" : { "Analog" : [ {"Index":0, "Site":"ES1", "Device":"Battery", "Name":"SetPoint"} ] }
}
```

Points raised: `<ITEMCOUNT>` = an envelope-only "batch" field; `<PAYLOAD>` typed per event type
(Analog→number, Binary→bool, OctetString→string per `OctetStringFormat`).

### B. Kafka – Protobuf with Confluent schema-registry framing

```jsonc
"Codecs" : {
  "telemetry-pb" : {
    "Type" : "Protobuf",
    "DescriptorSet" : "schemas/telemetry.desc",    // protoc --include_imports --descriptor_set_out
    "Message" : "acme.telemetry.v1.Reading",
    "Item" : {
      "point" : {"site":"<POINT:Site>", "name":"<POINT:Name>"},   // nested message
      "time"  : {"Field":"<TIMESTAMP>", "As":"google.protobuf.Timestamp"},
      "quality" : "<QUALITY_RAW>",
      "value" : {"Switch":"<EVENTTYPE>", "Cases": {
                   "Analog"  : {"analog_value":"<PAYLOAD>"},     // oneof member chosen by case
                   "Binary"  : {"binary_value":"<PAYLOAD>"} }},
      "seq" : "<DYN:seq>"
    },
    "Framing" : {"Type":"ConfluentSchemaRegistry", "SchemaId":42, "MessageIndexes":[0]}
  },
  "key-pb" : {
    "Type":"Protobuf", "DescriptorSet":"schemas/telemetry.desc", "Message":"acme.telemetry.v1.PointKey",
    "Item" : {"site":"<POINT:Site>", "name":"<POINT:Name>"}
  }
}
```

Points raised: field names are proto field names (checked against the descriptor at load); `"value"` here is the
oneof name; well-known types need built-in converters; static `SchemaId` only (no registry HTTP lookup) for v1.

### C. MQTT – Sparkplug B (generic MQTT port, Sparkplug mode)

```jsonc
"Sparkplug" : { "Group":"Plant1", "EdgeNode":"odc-01", "Device":"RTU7" },   // port logic config
"Codecs" : {
  "spb" : {
    "Type" : "Protobuf",
    "DescriptorSet" : "builtin:sparkplug_b",            // shipped with ODC
    "Message" : "org.eclipse.tahu.protobuf.Payload",
    "Envelope" : { "timestamp":"<NOW>", "seq":"<DYN:seq>", "metrics":"<ITEMS>" },
    "Fragments" : {
      "value" : {"Switch":"<POINT:DataType>", "Cases": {
                  "Int32"   : {"int_value":"<PAYLOAD>"},
                  "Float"   : {"float_value":"<PAYLOAD>"},
                  "Double"  : {"double_value":"<PAYLOAD>"},
                  "Boolean" : {"boolean_value":"<PAYLOAD>"},
                  "String"  : {"string_value":"<PAYLOAD>"} }},
      "quality" : {"keys":["Quality"], "values":[{"type":3, "int_value":"<QUALITY_RAW>"}]}
    },
    "Variants" : {
      "birth" : { "Item" : { "name":"<POINT:Name>", "alias":"<POINT:Alias>", "datatype":"<POINT:DataTypeId>",
                             "timestamp":"<TIMESTAMP>", "properties":{"Ref":"quality"}, "value":{"Ref":"value"} } },
      "data"  : { "Item" : { "alias":"<POINT:Alias>", "timestamp":"<TIMESTAMP>",
                             "properties":{"Ref":"quality"}, "value":{"Ref":"value"} } },
      "death" : { "Envelope" : { "timestamp":"<NOW>", "metrics":[{"name":"bdSeq", "datatype":8, "long_value":"<DYN:bdSeq>"}] } }
    }
  },
  "spb-topic" : { "Type":"Template",
    "Variants" : { "birth":{"Template":"spBv1.0/<PARAM:Group>/DBIRTH/<PARAM:Node>/<POINT:Device>"},
                   "data" :{"Template":"spBv1.0/<PARAM:Group>/DDATA/<PARAM:Node>/<POINT:Device>"} } }   // group/node: D18
},
"PointTranslationMap" : { "Analog" : [ {"Index":0, "Name":"Pump/Speed", "Alias":"10", "DataType":"Float", "DataTypeId":"9"} ] },
"PointIdentities" : [ ["Alias"], ["Name"] ]          // inbound: data uses alias, birth uses name
```

Points raised: the port picks the variant (birth/data/death) and supplies `DYN:seq`/`bdSeq` (the group and node in the topic are `PARAM:` constants, D18);
inbound, the port reads envelope `seq` from `EventsOut::Envelope` to detect gaps → rebirth request.
`DataType` (name, for Switch) and `DataTypeId` (number) duplicated – suggests value mapping tables (D6).
**DECIDED: ship a built-in Sparkplug B preset** (descriptor + codec + topic layouts, `"Codec":"builtin:sparkplug_b"`)
so users only supply points (Name, optional Alias, DataType). Preset should be expressible in the generic config
(it's just a bundled config), so users can copy and customise it.

### D. Lua stateful translators – output model
- Lua state paired with a strand (like other Lua objects); every call posted to it; no mutex.
- Script API (serialiser): `serialise(event, sender, point_fields, dyn)` – may `return` a string / table of
  strings (emitted immediately, convenience) and/or call `odc.emit(payload [, key])` at any time later
  (timers, after a control arrives, …). Optional `flush()`.
- Script API (deserialiser): `deserialise(payload, key, hint, dyn)` – may return events (as today) and/or call
  `odc.emit_events(events [, envelope_dyn])` later (e.g. pace DNP3 writes, wait for command responses).
- Key handling for emitted messages: see D12.

### E. DOE (ExampleConfig/Kafka-DOE-DNP3) – sanity check
Payload: envelope (`messageId`, `type`, `connectionPointId`, `batterymRID`, `creationTime`, `publishTime`,
`publishDate`, `intervalDuration`) + `intervals[]` (`intervalId`, min/max/target power, optional energy fields).
- **Inbound DOE → IEEE 1815.2 schedule (today's `DOESchedule.lua`): stays Lua.** It's application logic (diff vs
  previous interval, chunk into ≤100-step schedules, 1815.2 header/step points, date/offset → ms), not field
  mapping. Fits the plan unchanged: one payload → many ordered events. Output model *adds* the option to pace /
  confirm writes (README notes that nothing currently waits for the outstation).
- **Outbound events → DOE (reverse direction)** exposes the "item = one event" assumption: an interval is built
  from **several** events (min/max/target are different points) keyed by interval, with optional fields.
  - Decision: aggregation of many events into one item stays **Lua** (collect, then `odc.emit` when complete).
  - Possible future declarative feature (not planned): `"GroupBy": "<POINT:Interval>"` where each event fills
    the field named by `<POINT:Field>` in its group's item. Interfaces don't need to change for it.
- Envelope fields mostly map today: constants / port settings, `<NOW>` with per-field datetime format
  (`creationTime`, `publishTime`), `<NOW>` with **date-only** format (`publishDate`), generated id (`messageId`).
  → Field model additions: **per-field `DateTimeFormat`** (reuse `DateTimeOptions`) and a **`<UUID>`/generated-id**
  field.

### Layout rules (clarified)
- `Envelope` and `Item` are arbitrary layout trees (any nesting of objects/arrays/messages, constants, fields,
  `Switch`, `Ref`). The Item level exists only to define what's repeated per event when batching.
- `<ITEMS>` may appear at any depth in the envelope; **at most one** per envelope.
- Absent values (missing `DYN:x`, absent optional point field, null payload) → member **omitted** by default;
  per-node `"IfAbsent": "Omit" | "Null" | "Error" | {"Default": ...}` override.

### F. Sanity check against existing Kafka configs (2026-12-07)

| Config | Uses today | Fits plan? | Notes / plan impact |
|---|---|---|---|
| **A production deployment** (one KafkaProducer per site, many sites, sharing a base config file with per-port `ConfOverrides`) | Producer only; Template JSON that interpolates several `<POINT:>` fields into one member, plus `<INDEX>`, `<PAYLOAD>`, `<QUALITY_RAW>`, `<DATETIME>` with port-level `DateTimeFormat`/`DateTimeIsUTC` (a legacy format with a literal `Z` after the milliseconds); no key; `BlockUnknownPoints`, `MustOverridePTMEntries` | Yes | See F1–F5 below |
| `Kafka-Template-PointFields` | Template both ways; point identified by POINT fields (Site/Device/Name) | Yes | D7 default (all captured fields = identity) unchanged |
| `Kafka-Route-By-Id` (3 variants) | Template consumer; same Index in two PTM entries split by `Source` + `PointTranslationSource: SourcePort` | Yes | Resolver identity must keep including Source (existing behaviour); D7 alternatives are *in addition* to it |
| `Sim-Kafka-JSON` | CBOR both ways with the **built-in default** structure | Yes | F6: codecs need a built-in default layout when none given; D1 migration for commented `DefaultCBORStructure` example |
| `EverythingInOne` | Template (built-in default JSON template), `OctetStringFormat` | Yes | F6 + F7 |
| `Kafka-DOE-DNP3` | Lua consumer, 1 payload → many events | Yes | See section E |
| `KafkaPyPort` | Python's own Kafka client, not libODC translation | N/A | Out of scope |

**Findings from the production deployment:**
- **F1 Migration is small.** Translation config lives only in the shared base file; the per-port overrides only set the
  topic and a PTM layer. `DefaultTemplate` → a `Codecs` entry of `Type: Template` reproduces the output byte-for-byte
  (keep Template, not the JSON codec, to avoid whitespace/formatting differences for downstream consumers). The Phase 0
  "layered point map" golden tests are modelled on its shape, with invented names.
- **F2 PTM layering must be untouched.** Layers: a base file with the identifying fields of each point (ranges with an
  `Increment` for repeated blocks), a per-port override that adds a site id across whole index ranges, then ranges that set
  a device for the blocks of the units that the site has. With `OverridesCreateNewPTMEntries` false (default), override
  layers only touch **existing** entries, and `MustOverridePTMEntries` then **removes base entries that no override
  touched** (the blocks of units the site doesn't have). So every remaining entry has all the fields the template uses.
  The plan only *consumes* the merged `ExtraFields`; `ParsePointTranslationMap` and the MustOverride filter stay
  as is.
  - Regression check 1.11.0 → 1.12.0 (code reading, 2026-12-07): **no behaviour change found.** 1.11.0 filtered
    in the `KafkaPort` ctor (`if(!pte.override) continue;` + field-wise copy); 1.12.0 (extracted in b2472353) keeps
    `if(pte.override) ptm[tid] = pte;`. Override layering copies the whole entry (`ptm = *pPointMap`, preserving
    the `override` flag) instead of field-wise; marking (`existing_point → override = true`) and the
    "don't create new entries when overriding" rule are identical. There were no tests for
    `MustOverridePTMEntries`/`OverridesCreateNewPTMEntries`; Phase 0 added them.
- **F3 Config layering for `Codecs`.** Ports apply each layer (inherited files, the conf file, `ConfOverrides`) through
  `ProcessElements`. `Codecs` parsing must be **additive by codec name** (a later definition of the same name
  replaces that codec only), otherwise a per-port override would wipe the shared definitions.
- **F4 Memory at scale.** Hundreds of ports, one per site. Because of `MustOverridePTMEntries`
  each port keeps only the overridden base entries (a few hundred, not the full override ranges), so the
  footprint is modest – but other deployments may have large PTMs. D3's "pre-typed point fields per codec" must
  still **not** duplicate strings: only convert fields the codec actually references, store typed values only when
  the target type isn't string (strings referenced, not copied). Measure with a deployment-sized config (Phase 0b benchmark).
- **F5 Many ports, same codec.** Identical codec definitions (from the shared base file) are compiled per port.
  Add a process-wide cache of compiled, immutable codecs keyed by normalised config (stateless codecs only;
  Lua gets one state per port as today).

**General findings:**
- **F6 Built-in default layouts.** `DefaultJSONwPlaceholders()` / `DefaultCBORStructure()` are used when no
  template/structure is given. The default template stays as the Template codec's default. The JSON and CBOR codecs
  with no layout share **one default event layout that mirrors the default template's members** (D15a), converted to
  `<NAME>` syntax.
- **F7 Translation options placement.** `DateTimeFormat`, `DateTimeIsUTC`, `DateTimeOptions`,
  `OctetStringFormat`, `RegexEscapeTemplates` stay valid at port/translation level as defaults for all codecs,
  overridable per codec and (date/time) per field.
- **F8 Template → JSON codec output differences** (for anyone migrating a Template config to the JSON codec). Today Template
  `<PAYLOAD>` uses `GetPayloadString` → `std::to_string`: analogs fixed 6 decimals (`230.500000`, small values
  collapse to `0.000000`), binaries `1`/`0`. JSON codec emits typed values: `230.5`, `true`/`false`; also compact
  whitespace and proper escaping of point fields. Template codec keeps today's output byte-for-byte.
- **F9 Absent field inside string interpolation** (e.g. `"<POINT:Site><POINT:Device>…"` with a missing
  field). Template keeps today's behaviour (placeholder left literally). JSON/CBOR/Protobuf default: **drop the
  event with a warning**; overridable per node via `IfAbsent` (`Omit`/`Empty`/`Literal`/`Error`).
  (The production deployment isn't affected in practice: MustOverride leaves only fully-populated entries.)
- **Typed value formatting** – split by cost:
  - **Up front (cheap, same per-field option mechanism as `DateTimeFormat`)**: type coercion options on a
    field, e.g. `{"Field":"<PAYLOAD>", "As":"number"}` to emit binaries as `1`/`0` in JSON. This is just the D2
    coercion path with an explicit target type.
  - **Future work**: numeric *text* formatting (fixed decimals/precision/`printf`-style) in structured codecs.
    jsoncons float formatting is per-encoder not per-value, so per-field fixed-decimal output needs raw-number
    emission support – not needed for any current config. (Template already has it implicitly via `std::to_string`.)

## Design decisions surfaced by the configs

- **D1 Placeholder syntax** – DECIDED: unify on `<NAME>` everywhere (breaks CBOR bare `"INDEX"`); migration note.
- **D2 Coercion rules** – DECIDED: global default policy + per-field `OnRangeError` override
  (`Error` = drop event, `Clamp`, `Default`). Every non-`Error` coercion logs a **warning**, each time.
  **No rate limiting in the codecs** (decided 2026-12-07): a flood is handled by the existing log filters
  (`LogSinkAdditions`, e.g. `blacklist_logfilter file <regex>`, which the production deployment already uses to hide unmapped-point warnings).
- **D3 Point field typing** – DECIDED: codecs pre-convert point fields per point at config load and fail early.
- **D4 Envelope field scope** – DECIDED: envelope may only use DYN, NOW, constants, batch fields (`ITEMS`,
  `ITEMCOUNT`) – checked at load. Single-event `Serialise` with an envelope = batch of one.
- **D5 Variants** – DECIDED: named variants selected by the port, applying to payload and key codecs alike.
  Revised 2026-12-09: **ports check for themselves** at build time, with a query on the engine (the variant names of a point's payload and key
  codecs), and decide what's mandatory and what to log. Every codec type answers from
  config: the declarative ones from their `Variants`, a `Lua` codec from a `"Variants" : [names]` list in its definition (the script's promise;
  nothing is run to find out). Asking for a variant the codec doesn't have, at runtime, uses the base `Item`/`Envelope`. No engine-side
  declaration of needed variants, and no warning for unused ones (a port can warn about names it doesn't know).
- **D6 Value maps** – DECIDED, as the `Map` conversion (D20).
- **D7 Alternative point identities** – DECIDED: prioritised list of identity field-sets per deserialiser.
  Current behaviour (TranslationEngine `BuildReverse`/`BuildResolver`): a point *can* have several identities, but
  only via **different keys** (each reverse key → its own deserialiser + resolver). Within one deserialiser, the
  identity is the tuple of **all** `<POINT:x>` fields it captures, all of which must be present.
  Gap: one layout where identifying fields are optional/alternatives (Sparkplug metric has `alias` and/or `name`;
  protobuf fields can be absent). New: `PointIdentities: [["Alias"],["Name"]]` – try in order, first set whose
  fields are all present in the payload wins; resolver keeps one index per set. Default (unset) = current behaviour.
  Note: Sparkplug birth vs data also differ by topic, so variant-per-key already helps; the list covers the rest.
- **D8 Presence on decode** – DECIDED: honour schema presence. proto2/`optional`/message/oneof fields have
  presence (verified in prototype: `upb_Message_HasFieldByDef`); proto3 implicit fields don't (0 == absent) –
  documented; such fields can't be used as alternative identities (D7) – load-time warning.
- **D9 Where config lives** – inline in the port's config, shared across ports through the existing `Inherits`.
  Originally "inline and a separate `CodecsFile`"; **`CodecsFile` is dropped** (D17e) because `Inherits` already applies
  each inherited file through `ProcessElements`, in order, before the file that inherits it, then the `ConfOverrides`
  (read from `ConfigParser::ProcessInherits`, pinned by `KafkaPort_tests/Config.cpp` "Point map layers through Inherits").
  So with `Codecs` parsed additively by name (F3) a shared block just works. `Inherits` also works from `ConfOverrides` now (D19).
- **D10 Concurrency for stateful translators** – DECIDED (revised): **no locks**. Async output model (see interface
  sketch v3); stateful translators (Lua) own a strand and run every call on it, matching the other Lua objects.
  Stateless codecs run inline and are lock-free. Applies to serialisers **and** deserialisers.
- **D11 Schema registry** – DECIDED: static `SchemaId` only for v1; registry lookup later.
- **D12 Keys for asynchronously emitted messages** – DECIDED: for 1:1 inline codecs the engine runs the key
  serialiser on the input event (as today). A translator that aggregates/defers (Lua) may supply the key itself in
  `odc.emit(payload, key)`; if it doesn't, the engine uses the key serialiser only if it's static for the
  translator (`Analyse()`), otherwise it's an error logged per message. Keeps keys deterministic without the
  engine tracking which events contributed to a message.
- **D13 Legacy config** – DECIDED: **no legacy adapter**. Old keys removed; the docs include a migration guide
  (old key → `Codecs` equivalent, CBOR bare placeholders → `<NAME>`). Per D17d there is **no runtime detection** of retired keys
  (they're ignored, or become extra fields in a PTM entry); the guide and, later, a config schema are the safety net.
- **D14 C API** – DECIDED: **callbacks** (C code already handles callbacks, e.g. publishing). No blocking wrappers
  unless a compelling reason appears.
- **D15 CBOR is redesigned, not preserved** – DECIDED (principle, 2026-12-07): CBOR (de)serialisation isn't used
  anywhere in the wild, so the new CBOR codec does **not** reproduce today's wire format or quirks. Template (used in
  production) is *not* affected and stays byte-for-byte. The Phase 0 CBOR golden cases pin the *current*
  behaviour only so that the change is deliberate; they're replaced in Phase 4. Quirks found in Phase 0 and what
  replaces them (**PROPOSED – to confirm**):
  | Current quirk | Proposed new CBOR codec |
  |---|---|
  | Arrays and maps are indefinite-length (`9f…ff`) | **Definite length** (the layout knows the count, also for `<ITEMS>`): deterministic encoding, smaller, what most decoders and strict parsers expect. The decoder accepts both. |
  | A double is float32 if exact, else float64 (a jsoncons detail) | **Shortest lossless of half/float/double** (RFC 8949 §4.2.2 preferred serialisation), and `As: "float32"`/`"float64"` to force one |
  | Map keys must be text, so `<INDEX>` etc. can't be keys | **Any field can be a key**, with its natural type (integer keys are legal CBOR). JSON still needs text keys (converted). |
  | The decoder follows the structure in order, so map members have to be in the same order, and unknown members fail | Maps are matched **by key, in any order**; unknown members are **ignored** (forward compatible). Arrays stay positional. Literals in the layout still have to match (an optional `Strict`-style knob is not needed yet). |
  | A `PAYLOAD` is required in the structure | The payload is **optional**, as in Template and the other codecs |
  | A missing timestamp is `0` (Template: now) | **Now**, for every codec (one rule in the field model) |
  | A missing `<POINT:x>` is written as the text `POINT:x` | Handled by `IfAbsent` like every codec (F9) |
  | `DefaultCBORStructure`: a *string* of JSON at port level, JSON for a point | JSON everywhere (already in v2) |
  | `PAYLOAD_STRING`/`*_KEY` op variants | Gone: one layout walker handles keys and values the same way |
  | Default structure is the positional 6-array | **DECIDED (D15a): whatever is most consistent with the other codecs.** The default Template is a JSON object with named members, so the JSON and CBOR codecs with no layout use **one default event layout with the same members** (`EventType`, `NumericEventType`, `Index`, `Description` = `<POINT:Name>`, `Timestamp`, `DateTime`, `Quality`, `NumericQuality`, `Payload`, `SourcePort`, `SenderName`), as a map. `Description` is omitted when the point has no `Name` (the `IfAbsent` default). A consumer then sees the same shape from a Template/JSON message and a CBOR one. Users who want a compact message write their own `Item`, as an array. |
  Deferred: CBOR tags for time (`As: "cbor-epoch-time"` → tag 1) and other tag use.
- **D16 Translation datetimes use the chrono style only** – DECIDED (2026-12-07, including the RFC 3339/UTC default and the scope below): `DateTimeFormat`,
  `DateTimeIsUTC` and the legacy `%e` (milliseconds) are **not carried into the new codecs**; translation uses
  `DateTimeOptions` (`Zone`, `Format`, `Ambiguous`). Scope: translation config only. The legacy style stays in the
  shared datetime utilities for the other ports (FileTransfer, DNP3, ...) unless that's decided separately.
  Checked on the current libODC (2026-12-07, zone UTC, 1700000000123 ms) that chrono is a **superset** for what
  translation needs:
  | Chrono pattern | Formats as | Parses |
  |---|---|---|
  | `%Y-%m-%dT%H:%M:%SZ` | `2023-11-14T22:13:20.123Z` (`%S` carries the milliseconds; a literal `Z` is fine) | `…20.123Z` ✓, `…20Z` ✓ (0 ms), `…20.123456Z` ✓ now (was ✗ before the change below) |
  | `%FT%T%Ez` | `2023-11-14T22:13:20.123+00:00` | ✓, and 6 fractional digits ✓ now |
  | `%Y-%m-%dT%H:%M:%OSZ` | `2023-11-14T22:13:20Z` (`%OS` = whole seconds) | platform-dependent (see below); use `%S` |
  | `%Y%m%d%H%M%S` | `20231114221320.123` (so use `%OS` for none, when writing) | |
  | legacy `%Y-%m-%d %H:%M:%S.%e` *used as chrono* | `2023-11-14 22:13:20.123.14` (`%e` is the day) | **silently wrong** |
  Consequences:
  - A legacy `DateTimeIsUTC: true` + `%Y-%m-%dT%H:%M:%S.%eZ` becomes `DateTimeOptions {"Zone":"UTC","Format":"%Y-%m-%dT%H:%M:%SZ"}`
    and gives **identical** output (`2023-11-14T22:13:20.123Z`), so the Phase 0 "layered point map" golden strings still
    apply after the config is migrated.
  - The legacy "must be last when parsing" restriction and the regex trick for a trailing `Z` go away: a literal `Z`
    after `%S` parses.
  - **Trap**: a legacy pattern given to the chrono parser gives wrong output without an error. Config load should
    **reject a pattern with `%e` straight after a seconds directive and a `.`** (eg. `%S.%e`, `%T.%e`) with a message
    saying "`%e` is the day of the month here: the fraction is part of `%S`/`%T` (and `%OS` writes none)". The old keys
    `DateTimeFormat`/`DateTimeIsUTC` are an error that points to the migration guide (D13).
  - **Default changes**: with nothing configured the default is RFC 3339 UTC (the `DateTimeOptions` default),
    not local `%Y-%m-%d %H:%M:%S.%e`. So `builtin:default-template`'s `"DateTime"` member changes from
    `2023-11-14 22:13:20.123` (local time) to `2023-11-14T22:13:20.123+00:00`. **Decided: yes** (RFC 3339 in UTC is the default).
    Scope (translation only; other ports keep the legacy style) is also confirmed.
  - **Fractional digits: IMPLEMENTED 2026-12-07** (`ParseDate()` in `Code/Libs/ODC/DateTime.cpp`): the wall-clock value is parsed into a
    `local_time<nanoseconds>` and floored to milliseconds, so `%S`/`%T` accept no fraction or 1–9 digits (`…20.123456Z` → 123 ms; truncated, not rounded;
    10 digits still fail). Every caller of the chrono style benefits (translation, the Lua date functions, the C API); it only widens what is accepted. The legacy `%e` path is
    separate and unchanged (still exactly 3 digits, last). Tests in `UtilTests.cpp`: 0–9 digits, truncation (`.999999999` → 999, `.000999` → 0), `%FT%T%Ez` with offsets
    and a named zone, the default RFC 3339 options, formatting unchanged, legacy unchanged. One existing assertion changed: `UtilTests.cpp` had
    `CHECK_THROWS` for `…56.1234Z` under the default options (it encoded the old 3-digit limit); it now checks the value is accepted and truncated, and that 10 digits throw.
    Found on the way: **reading `%OS` (whole seconds) is platform-dependent**. Writing gives whole seconds on libc++ and libstdc++ (MSVC not checked).
    Reading: the vendored date library (Howard Hinnant's `date` v3.0.6, fetched by CMake, unmodified) doesn't parse `%OS` itself: it hands off to the C++ standard
    library's locale `time_get`, which parses `…20Z` with libstdc++ and fails with libc++ (checked with both, 2026-12-07); a fraction fails with both. ODC's own code only passes the
    pattern through. So the docs say: write with `%OS` if you want whole seconds, but read with `%S` (which accepts no fraction everywhere), and **no test pins `%OS`** (an earlier
    version of the new test did, and would have failed on a libstdc++ build). (`…20.Z`, a dot with no digits, is accepted by the date library both before and after; not pinned.)
- **D17 Names in the proposal** – DECIDED (a–f). See "Naming and key design".
- **D18 Keys that need values the port sets once (Sparkplug topics)** – DECIDED: creation-time `<PARAM:name>`.
- **D19 `Inherits` in `ConfOverrides`** – IMPLEMENTED (see below).
- **D20 Composite payloads and extensible conversions** – DECIDED (2026-12-07, revised 2026-12-08): `<PAYLOAD:part>` and `<QUALITY:flag>`
  placeholders, a registry of named conversions (incl. `Map`) with defaults per source type, and `Fields` (per placeholder, every codec type).
  Derived placeholders (`<EVENTTYPE_RAW>`, `<QUALITY_RAW>`, `<PAYLOAD_STRING>`, `<DATETIME>`) and `$DateTimeOptions` are removed. See "D20" below.

## Naming and key design (D17, D18, D19)

### D17 – Names in the proposal

The v2 reference (`TranslationConfig_v2.md`) uses `Codecs`, `DefaultPayloadCodec`/`PayloadCodec`, `DefaultKeyCodec`/`KeyCodec`,
`Type`, `Item`, `Envelope`, `Variants`, `Fragments`, `Ref`, `Switch`/`Cases`/`Default`, `Field`, `As`, `OnRangeError`, `IfAbsent`,
`PointIdentities` and `builtin:`. Status of the points where a choice has consequences:

| | Point | Status |
|---|---|---|
| a | `PayloadCodec` ("payload" is also the event's `<PAYLOAD>`) | **DECIDED: keep `PayloadCodec`**, provided every place that uses both senses has context that tells them apart. The docs now say *message payload* and *event payload* where it isn't obvious, with a note in the concepts. |
| b | `Codecs` (rather than `Translations`/`Formats`) | **DECIDED: keep `Codecs`.** |
| c | `$`-prefixed layout directives | **DECIDED (2026-12-07): `$`-prefixed**, consistent with JSON Schema's `$ref`. PascalCase after the `$` (`$Field`, `$Ref`), to match every other key in opendatacon configs. |
| d | Point settings and extra fields in one flat namespace, or nested in a sub-object of the point (an alternative that was called `Fields` here, unrelated to the codec `Fields` of D20) | **DECIDED (2026-12-07): flat, and no mitigations** (no reject list, no near-miss warning). The migration docs carry the reserved-name list and say that retired members become extra fields; typos are for a future repository-wide config schema. |
| e | `CodecsFile` | **DECIDED: drop it**, on the proviso that `Inherits` works in `ConfOverrides` (D19: **done**). |
| f | Casing of values | **DECIDED: PascalCase for new enumerated values only; existing options and values keep their spelling.** |

**c) Are `$` directives a second syntax next to `<placeholders>`? (Decided: `$`.)** Yes, on purpose, because they mean different things and sit in different places.
`<NAME>` says *a value goes here*: data (from the event, the point, a parameter), written **inside a string value**.
`$Name` says *this object is an instruction about the layout, not part of the message*: a conversion option, a conditional, a reference,
written as an **object key**. They can't be confused (values versus keys), and each answers a different question when you read a layout:
"where does this data come from?" and "is this part of the message, or part of the config language?". The same split is common elsewhere:
JSON Schema's `$ref` beside data, template languages' `{{ value }}` beside `{% if %}`, Ansible's `{{ }}` beside `when:`.
Why directives need *something* at all: in `JSON`/`CBOR`/`Protobuf` the layout *is* the message structure, so an unprefixed `{"Field": ..., "As": ...}`,
`{"Switch": ...}` or `{"Ref": ...}` can't be told from a message that really has members with those names (a protobuf field called `default`, say).
```
unprefixed:  "value": { "Field": "<PAYLOAD>", "As": "Number" }          "choice": { "Switch": "<EVENTTYPE>", "Cases": { ... } }
$-prefixed:  "value": { "$Field": "<PAYLOAD>", "$As": "Number" }        "choice": { "$Switch": "<EVENTTYPE>", "$Cases": { ... } }
```
Alternatives that avoid a second sigil, and why they're weaker:
- *Options inside the placeholder*, `<PAYLOAD|As=Number>`: Template placeholders are matched as literal text (and by regex when deserialising), so options (and format strings
  that contain `|` or `>`) would need escaping and a new parser there; and it only covers per-value options, not `Switch`/`Ref`, which are structural.
- *Unprefixed, with an escape for the rare real member* (`{"$literal": ...}`): still introduces `$`, and a forgotten escape fails silently.
Recommendation: `$` for directives only (`$Field`, `$As`, `$OnRangeError`, `$IfAbsent`, `$Switch`, `$Cases`, `$Default`, `$Ref`). Codec definition keys
(`Type`, `Item`, `Envelope`, `Variants`, `Fragments`, ...) stay unprefixed because they sit outside the layout. A real member that starts with `$` is written `$$name`.

**d) Flat namespace or nested point fields: examples. (Decided: flat, no mitigations. The text below is the reasoning that was presented.)** In a `PointTranslationMap` entry any member that isn't recognised is an *extra field* (`ParsePointTranslationMap`).
Today the reserved names are `Index`, `Range`, `Source`, `Topic` (Kafka)/`Channel` (C API), and the retired-to-be `Template`, `CBORStructure`, `Lua`, `LuaFile`,
`Key`, `KeyTemplate`, `KeyCBORStructure`, `KeyLua`, `KeyLuaFile`. The proposal adds `PayloadCodec` and `KeyCodec`.

*Flat (what the repository's examples and any generated configs do today):*
```json
{"Index": 5, "Site": "S1", "Device": "SW1", "Name": "Open", "PayloadCodec": "telemetry"}
{"Range": {"Start": 0, "Stop": 999}, "Site": "S1"}
```
*Nested:*
```json
{"Index": 5, "PayloadCodec": "telemetry", "Fields": {"Site": "S1", "Device": "SW1", "Name": "Open"}}
{"Range": {"Start": 0, "Stop": 999}, "Fields": {"Site": "S1"}}
```
Where it matters:
1. **A user's field can't use a reserved name.** With the flat form a field called `Source` or `Topic` is impossible today (`Source` is the point's identity), and
   `PayloadCodec`/`KeyCodec` join the list. In the nested form the user's names are free (`"Fields": {"Source": "..."}`).
2. **Retired names fail silently.** An old config `{"Index": 1, "Template": "x"}` after the upgrade becomes an extra field called `Template`, and the point
   quietly uses the default codec: messages come out in the default format and there is no error. Flat needs an explicit reject list ("per-point `Template` was removed,
   use `PayloadCodec`: see the migration guide") to avoid that. In the nested form an unknown top-level member is just an error.
3. **Typos fail silently.** `{"Index": 1, "PayloadCodc": "x"}` is accepted as an extra field `PayloadCodc` and the point uses the default codec. The same is true today of
   `Templat` or `Topc`. Nested catches it (unknown member). A cheap mitigation for flat: a warning when an unknown member is within a couple of edits of a reserved name.
4. **Cost of nesting:** every config that has extra fields changes (the repository's `Kafka-Template-PointFields` and `Kafka-Route-By-Id` examples, and anything that
   generates PTMs), and each entry is a bit longer.
Options were: flat with a reject list and a near-miss warning, or nested `Fields`. **Decision: flat, with none of the mitigations.** Retired and misspelt members are extra
fields; the v2 migration guide lists the reserved names and says so; a future repository-wide config schema will catch typos.

### D18 – Keys that need values the port sets once (Sparkplug topics) – DECIDED: option 1, `<PARAM:name>`

**Why it was a problem.** A key (or MQTT topic) must be *static per point* (D12, `KeyClashDetection`): it is built once at start-up and reused by the
producer, and on the consumer side the engine builds a reverse map from (channel, key) to the deserialiser and the point's hint at start-up.
`<DYN:name>` means "different for every message" (D4), so a key that uses it is non-static and needs `KeyClashDetection: DYNAMIC`, which turns off
exactly what the key is for on the consumer side. A Sparkplug topic is `spBv1.0/<group>/<kind>/<node>/<device>`: `kind` is the **variant**, `device` is a property of the
**point** (`<POINT:Device>`), and `group`/`node` are **constants of the port** with nowhere to live.

**Decision.** `<PARAM:name>` is a constant fixed when the codec is created, so it is static and allowed anywhere, including keys. Sources:
1. the codec definition's `Params` (defaults; a preset declares which are *required*),
2. parameters given where the codec is referenced (`"KeyCodec": {"Codec": "spb-topic", "Params": {"Group": "Plant1"}}`), which override the defaults, and
3. values the port's own code supplies (the MQTT port's Sparkplug section). A name supplied both by the port and by config is a config error.
A required parameter that nobody supplied is a config-load error. It also lets one shared `Codecs` block serve many ports with different constants.
(A deployment that states a site id on thousands of point entries per port today could state it once as a parameter, though `MustOverridePTMEntries` uses those override
ranges to *select* points, so that part would need thought.)

**Option 4 (the port builds and parses Sparkplug topics itself) is still available.** Option 1 doesn't require anything of the port: a port is free to use a key codec
with parameters, or to ignore key codecs and compute its topics in code, or both. That choice belongs to the MQTT port's own plan.
Related for that plan: MQTT has only a topic, so the engine's channel/key split maps to "topic = key". A consumer that subscribes with wildcards
(`spBv1.0/Plant1/DDATA/+/+`) receives concrete topics, and exact-match reverse lookup only works if every topic is enumerated by the points. Matching a topic
by pattern, or reading fields (the device id) out of the topic, is something that plan will need.

### D19 – `Inherits` works in `ConfOverrides` – IMPLEMENTED 2026-12-07

`ConfigParser::ProcessFile()` used to call `ProcessInherits()` only for the port's `ConfFilename`; the `ConfOverrides` block went straight to `ProcessElements()`, so an
`Inherits` there was ignored, and a port configured entirely in `ConfOverrides` couldn't share anything (which is what made `CodecsFile` look useful).
**Done** (`Code/Libs/ODC/ConfigParser.cpp`): if `ConfOverrides` has an `Inherits` array, each file is applied with `ProcessInherits()` **before** the overrides' own
elements (so the overrides still win), after the config file and what it inherits. `GetConfiguration()` includes those files too (state reporting). Backwards compatible
except for a config that already had an (ignored) `Inherits` in its overrides. Tests in `ConfigParserTests.cpp`: order and precedence, no config file at all, an inherited
file that inherits, and `GetConfiguration()`; a KafkaPort test shows a PTM layering through it. README documents `ConfOverrides` and this.

**Config reload (checked 2026-12-07; found a gap, fixed).** Reload decides that a port, connector or plugin changed in `DataConcentrator::FindChangedConfs`: `Type`, `Library`,
**Update:** `Inherits` (in `ConfOverrides` and in config files) is now compared by position, like `ConfFilename`: the array length, then the content of each old/new file pair. Names alone don't count as a change. Covered by `Code/tests/Reload_tests`.
`ConfOverrides` (compared as JSON, so the `Inherits` *names* are compared), then the `ConfFilename` file and the files it inherits, **by content**, against the cache from before the reload.
The content of files inherited from `ConfOverrides` was **not** compared, so a port whose overrides inherit a file would silently keep its old config after that file changed.
**Fixed** in `isDifferent` (`Code/opendatacon/DataConcentrator.cpp`): it now also compares each file listed in the overrides' `Inherits`, with the existing recursive
`fileIsDifferent` (so nested inherits are covered). Verified end to end with the real `opendatacon` daemon, KafkaConsumer ports and a SIGHUP reload, changing only the *content* of inherited files:
| Port | Before the fix | After the fix |
|---|---|---|
| inherits via `ConfFilename` (changed) | reloaded | reloaded |
| inherits via `ConfOverrides` (changed) | **missed** | reloaded |
| inherits via `ConfOverrides`, nested leaf changed | **missed** | reloaded |
| inherits via `ConfOverrides` (unchanged) | not reloaded | not reloaded |
| inherits via `ConfFilename` (unchanged) | not reloaded | not reloaded |
Notes: `NullPort` never reads its config, so it has no old-file cache and always looks changed, which makes it useless for this test (use a real port type). Reload clears the file cache, so a
reloaded port re-reads the files. **Reload test added (passes locally)** (`Code/tests/Reload_tests/ReloadTests.cpp`, new small exe built with the normal tests).
It writes its own small config files, starts three **Null** ports whose `ConfOverrides` inherit files (one direct, one nested, one left unchanged), reloads with nothing changed, then changes only
the *content* of two inherited files and reloads again. A port counts as reloaded if its old object is gone (`weak_ptr`) or it's at a different address: the old object is destroyed
*before* the replacement is created, so the address alone could be reused. Checked what could be checked without the harness: the file compiles against the real headers (compile-only, plus an
injected error to prove the check works), and the same configs and file changes run through the real daemon (Null ports, SIGHUP) give "No changed objects" without the fix, and
"Changed IOHandler" for exactly the two affected ports with it. **Expect to confirm on CI.** The existing "ReloadConfig" test and the example configs are unchanged.
To make Null ports usable for this, **`NullPort` now processes its config** (`Code/opendatacon/NullPort.h`: `ProcessFile()` in the constructor, contents ignored), which puts the files in the cache that reload
compares against. It catches and ignores any exception, because `NullPort` is also what a port that failed to load is replaced with, and a base class of the test ports. Checked with the daemon: a Null port with a missing
file, one with a malformed `Inherits`, and a fallback for an unloadable library all start fine. Visible change: a Null port with a missing config file now logs "Config file … open fail", like any other port.
(Before this, a Null port had nothing in the cache, so reload always reported it as changed.)
### D20 – Composite payloads and extensible conversions – DECIDED 2026-12-07, revised 2026-12-08

Driver: controls are the likely interop case (MQTT with or without Sparkplug, Kafka), into rigid schemas that aren't known yet. A CROB (code, count,
on/off times) is the hard one; analog outputs are next. `Value` stays scalar; three things work together:

1. **`<PAYLOAD:part>`**: the parts of a composite payload (from `EVENTPAYLOAD` in `IOTypes.h`): CROB `Code`, `Count`, `OnTimeMs`, `OffTimeMs`,
   `Status`; analog outputs `Value`, `Status`; `DoubleBitBinary` `First`, `Second`; `TimeAndInterval` `Time`, `Interval`, `Units`; `SecurityStat`
   `Id`, `Value`; `TimeSync` `Time`, `SysOffset`. A part the point's event type lacks is a config error when *writing* (checked per point using
   the codec, at load; put it in a `$Switch` on `<EVENTTYPE>`); when *reading* the member is ignored for that point, so one layout reads several types.
   Reading: a part the message doesn't set comes from the point's extra field of the same name, else the codec parameter of the same name, else the
   type's default (`IOTypes.h`; `Status` is `SUCCESS`). The event type comes from the point. A whole composite `<PAYLOAD>` is, by default, a map of
   its parts by name in JSON/CBOR (was: an array), and the current text form in Template.
2. **`<QUALITY:flag>`**: one boolean per quality flag (`<QUALITY:ONLINE>`, `<QUALITY:COMM_LOST>`, ...). Reading starts from the default event's
   quality (`ONLINE`), and only the flags the message carries change it. Collapsing quality to one status (OPC UA-style `Good/Bad/Uncertain`) is a
   registered conversion, not a map.
3. **Conversion registry**: `$As` names a conversion; options are other members of the field (`"Factor"`). An entry has a name, the types it takes
   and makes (each direction, if reversible) and a compile step that checks options/types at load and returns a plain function (no lookup per message).
   libODC registers the built-ins (the plain types, `Int32Bits`, `DateTime`, protobuf well-known types, `Scale`, `Map`). **Global, like codec types**
   (revised 2026-12-08; was per port): a library registers its conversions once when it loads, and they're never unregistered (no dangling
   pointers when a port is reloaded); any port's codecs can use them (one control-schema conversion shared by the MQTT and Kafka ports); a name that's
   taken is an error when the second library loads, so non-built-in names have a prefix by convention (`Acme.Opcode`); the factory's lazy-load table
   maps conversion names to libraries as it does codec names. A conversion can take or make a whole payload, for packed encodings.
   - **`Map`**: `{"$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : {...}, "MapRead" : {...}}`. Event value → message value, used both ways; reading
     takes the first entry with the message's value unless `MapRead` gives the reverse table. Unmapped values go to `OnRangeError`. Covers the boolean
     (Sparkplug command metric) and enum cases with config only. (`$As` lists, to chain a map and another conversion: not until something needs it.)
   - **`DateTime`** takes `Zone`/`Format` etc. as options; `$DateTimeOptions` is removed.
   - **Defaults per source type**: each field's source type is known when the layout compiles (`<EVENTTYPE>` is an event type), so the registry has a
     default conversion for each (source, target) pair: event type, control code, command status, connect state and quality → text as names, → integer as the number/bits; a
     quality flag → boolean; an octet string → text by `OctetStringFormat`. `Value` doesn't change; the conversion is picked at load. Target: protobuf
     from the descriptor (no `$As` needed); JSON/CBOR the source type's natural target unless `$As`; Template text.
   - **Codec defaults for options** (special-cased, not generic): `DateTimeOptions` for `DateTime`, `OctetStringFormat` for octet string → `Text`.
     Only options shared by several placeholders need this; a generic `ConversionDefaults` can be added later without breaking anything.
   - `$OnRangeError` stays a directive: it's the policy for any conversion that can fail (range, unmapped value, parse).
4. **`Fields`** (every codec type): an array of field options, each keyed by its `$Field`, that sets the conversion of that placeholder everywhere in the
   codec (envelope, items, variants, fragments). An inline `$As` overrides it for one field. A placeholder with no entry uses its source type's default.
   ```json
   { "Type" : "Template", "Template" : "<EVENTTYPE>,<INDEX>,<PAYLOAD:OnTimeMs>,<TIMESTAMP>",
     "Fields" : [ { "$Field" : "<EVENTTYPE>", "$As" : "Integer" },
                  { "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 },
                  { "$Field" : "<TIMESTAMP>", "$As" : "DateTime", "Format" : "%FT%T%Ez" } ] }
   ```
   To convert a placeholder two ways, an entry has `$Alias`, which becomes its key and a bare placeholder (`"$Alias" : "TS_TEXT"` → `<TS_TEXT>`).
   Two entries with the same key, or an alias that is a built-in placeholder name or contains `:`, are config errors. (`$Alias` is unrelated to
   the Sparkplug `Alias` point field; the guide says so.) Reading a template runs each field's conversion in reverse on the matched text.
   **`$Switch`**: switches on a placeholder or an alias, whose value is matched as text *after* the codec's conversion (one placeholder means
   one thing throughout a codec); to switch on names but write numbers, alias the numbers. Case keys are checked at load against the values the
   field can have. The field must be known before the message is read (`<EVENTTYPE>`, `<POINT:>`, `<PARAM:>`); an alias inherits that from its `$Field`.
   Reading finds the point first (key, and fields outside switches), then decides switches; identity fields can't be only inside a switch.
   No `Envelope`: one message per event, and a batch gives one message per item. A JSON/CBOR `Item` can be an array (compact, positional).
5. **Removed**: `<EVENTTYPE_RAW>`, `<QUALITY_RAW>`, `<PAYLOAD_STRING>`, `<DATETIME>` (each is a `Fields` entry or `$As`), `$DateTimeOptions`, and
   the separate `$Map`/`$MapRead` directives (now `$As : "Map"`). No shorthands (D13); the migration guide gives each replacement.

The guide (`TranslationConfig_v2.md`) has Mermaid diagrams of the model: the big picture, the config, one field's path, reading, and the
asynchronous interface. Keep them in step with it.

Out of scope: answering a control. A port does it itself (`CommandStatus` callbacks), or replies with `BinaryOutputStatus`/`AnalogOutputStatus` events.
`Status` is still a part, written and read like the others.

## Protobuf implementation options

Need: runtime-loaded schema, encode/decode by field, reflection by name.

| Option | Runtime schema | Licence | Build/footprint | Notes |
|---|---|---|---|---|
| libprotobuf (full C++) | Yes (+ runtime .proto parsing) | BSD-3 | Heavy, Abseil dep (v22+), version churn | Could isolate in loadable lib |
| **upb amalgamation** (C) | Yes, from descriptor sets | BSD-3 (+ MIT utf8_range) | 2 files ~19k+21k lines + utf8_range (1 .c) | **CHOSEN** (prototype passed) |
| nanopb / protobuf-c | No (codegen) | zlib / BSD | Tiny | Unsuitable |
| In-house wire codec | Yes (from .desc) | own | ~1.5–2k LOC | Fallback |
| libcluon | Partly (own `.odvd` format) | MPL-2.0 | Single header ~18.8k lines | **Rejected** |

### libcluon notes (evaluated 2026-12-06)
- Header-only `cluon-complete.hpp`; last commit Apr 2025; MPL-2.0.
- Dynamic messages defined in its own ODVD format, not `.proto`/descriptor sets.
- Protobuf subset: no `repeated`, no `oneof` (0 hits in header); signed ints always ZigZag (= `sint32/64`),
  incompatible with standard `int32/int64`. Can't do Sparkplug B. Rejected.

### upb findings (checked 2026-12-06 against protobuf `main`)
Amalgamations in the repo / build:
| Amalgamation | Checked in? | Contents beyond core (reflection, wire, JSON, descriptor bootstrap) |
|---|---|---|
| `upb/BUILD` `gen_amalgamation` → `upb.c/.h` | **No** – Bazel-generated only (visibility: rust) | + `upb/text` (text format), `wire:byte_size`, `def_pool_init` |
| `php/ext/google/protobuf/php-upb.{c,h}` | Yes (22,387 / 21,461 lines) | + descriptor reflection proto (upbdefs for descriptor.proto) |
| `ruby/ext/google/protobuf_c/ruby-upb.{c,h}` | Yes (21,852 / 21,285 lines) | + `util:def_to_proto` |

- All three have what we need: `upb_DefPool_AddFile`, `upb_MessageDef_FindFieldByName`, `upb_FieldDef_RealContainingOneof`,
  `upb_Message_{Get,Set}FieldByDef`, `upb_Array_Append`, `upb_Encode`/`upb_Decode`, `upb_JsonEncode`/`upb_JsonDecode`.
- No PHP/Ruby-specific code baked in: only "php_*" hits are descriptor.proto's `php_namespace` option fields.
  Only external include is `utf8_range.h`.
- `utf8_range`: `third_party/utf8_range/{utf8_range.c,utf8_range.h}` (+ `utf8_range_sse.inc`/`_neon.inc`), MIT.
- Compiler requirement: C99, or C++17, or MSVC ≥ 2015; header has explicit `_MSC_VER` branches.
  PHP extension is built with MSVC on Windows (PECL), which gives some real-world MSVC coverage; Ruby uses MinGW on Windows.
- Choice: **php-upb** slightly preferred (MSVC exposure via PHP Windows builds; includes descriptor reflection which
  could help validate/inspect schemas). Ruby equally viable. The "proper" `upb.c` would need Bazel to generate – avoid.
- Vendoring approach: pin a protobuf **release tag** (not main); copy `php-upb.{c,h}` + utf8_range files into
  `Code/submodules` (or a `3rdParty` dir) with a small CMake target; script the update. Alternatively a git submodule of
  protobuf with sparse use of those files (heavy repo – prefer copying).
- Wrap in a thin C++ RAII layer (arena, DefPool, message) inside the Protobuf codec; upb types never in public headers.
- Risks: amalgamation exists for PHP/Ruby and could change shape; reflection API is "de-facto" stable (used by
  Python/PHP/Ruby), not formally; upb is C so error handling via status objects.

### upb TODO
- [x] Amalgamation options, contents, deps, PHP-specifics (above).
- [x] Prototype (2026-12-06) – see "upb prototype results".
- [x] Linux GCC 16 (`-Wall -pedantic -Werror`, C++20) and Clang (ASan + UBSan clean).
- [ ] Windows (MSVC), ARM (armhf/aarch64) – no toolchains on the dev box; do in CI when vendoring.
- [ ] Licence notices (BSD-3 protobuf/upb, MIT utf8_range) into `3rdPartyLicenses`.
- [x] Decide: separate optional lib `ODCProtobuf`, registered via the factory (see implementation plan).

### upb prototype results (2026-12-06)
Location: `Design/PayloadSerialisation/upb_PoC/` (throwaway; not part of the build – see its README to reproduce).
Files: `upb_proto.cpp` (RAII wrapper +
Sparkplug test, ~250 lines), `CMakeLists.txt`, `crosscheck.py`, `third_party/` (php-upb + utf8_range from **v36.2**),
`sparkplug_b.proto` (eclipse-tahu).
- Schema: `protoc --include_imports --descriptor_set_out` → `.desc` (4 KB for Sparkplug) → `FileDescriptorSet_parse`
  + `upb_DefPool_AddFile` per file. Works; no `.proto` parsing needed at runtime.
- Built NBIRTH (name+alias+datatype) and NDATA (alias only) by **field name**: envelope (`timestamp`, `seq`),
  `repeated Metric`, `oneof value` chosen per datatype, nested `PropertySet` with repeated string + repeated
  sub-message (Quality). Encode → decode → reflection walk (presence, `WhichOneof`, arrays) → `upb_JsonEncode`.
- **Interop verified both ways with Google's Python protobuf** (reference impl): Python-encoded payload decoded by upb
  (incl. name-only metric → D7 alternative identity fallback works); upb-encoded payload parsed by Python identically.
- Errors: unknown field name → caught at "config load"; corrupt input → `upb_Decode` status "Wire format was corrupt".
- Size: `libupb.a` 360 KB; whole prototype binary ~250 KB text (release).
- Speed (release, by-name field lookups every call + new arena per msg – worst case): **~0.5 µs encode** (1-metric
  NDATA), **~0.2 µs decode** (2-metric NDATA). Far below any port's I/O cost. Codec should still resolve FieldDefs at load.
- Gotchas found (must be encoded in the real implementation):
  1. `php-upb.h` isn't `-pedantic` clean in C++ (flexible array members) → add as **SYSTEM** include dir; compile
     upb `.c` files with warnings off.
  2. **Include order**: in C++ the header includes C `<stdatomic.h>`; under Clang this breaks any *later* libstdc++
     `<atomic>`/`<memory>` include. → include `php-upb.h` **last**, only from the codec's private `.cpp`
     (wrapper header must not include it).
  3. Strings set into messages must live in the arena (copy in; done in wrapper). Decode without `AliasString`
     so decoded strings don't reference the caller's buffer.
  4. Sparkplug Int8/16/32 are carried two's-complement in `uint32 int_value` → needs a coercion
     (`"As":"int32_bits"`), handled by the field model/preset, not upb.
  5. `upb_JsonEncode` gives proto3-JSON (64-bit ints as strings, camelCase) – fine for debug/logging.

## Avro (future)
- Schema-at-runtime by design; JSON schemas (jsoncons already in `Code/submodules`).
- Official C++ lib historically Boost-dependent (verify current). In-house binary codec feasible.
- Same Item/Envelope/Switch config model applies; needs Layer-3 schema-registry framing for Kafka.

## Implementation plan

Guiding rules: each phase leaves the tree building with all tests passing. No legacy config adapter (D13): old
config keys are replaced, tests/examples are converted, and the docs carry a migration guide.

### Principles: performance

- **Readability, simplicity and maintainability come first.** No optimisation that costs any of them, unless profiling shows it's needed.
- **Now, only what's hard to change later**: public interfaces (C++ headers that ports use, the C API, Lua functions, the config language) and
  architecture. These must not *prevent* a fast hot path later. Internal code can be refactored after profiling, and so can interfaces until
  they're released.
- **Sensible, no-downside choices are just good code**: `const&` where a copy isn't usually needed, work done once at load rather than per
  event, moving rather than copying. Don't write around things the compiler optimises anyway.
- **Everything else waits for profiling**: caching, hand-written scanners instead of regex, guarded logging, view types, and the like. Simple
  first (e.g. the Template codec keeps regex; datetime formatting isn't cached: it's behind its own interface, so it can be later).
- **Don't pay for what you don't use**, by structure, not by cleverness: a feature that a config doesn't use shouldn't run (no envelope → no
  envelope code; no datetime → no datetime formatting). Simple configs that the old model could do mustn't be materially slower.
- **Measure**: the benchmark and profiling of the hot path come first (Phase 0b), and are re-run at the end of each phase.

### Principles: code style

- Comments are direct and terse: what the code does, not what it used to do or how it got there.
- Only comment where the code isn't expressive enough on its own.
- Keep things simple and direct: break code down for readability, logical flow and reuse, but no abstraction for the sake of abstraction.
- Fit in with the style of the codebase (and `uncrustify.cfg`).

### Phase 0 – Groundwork (no behaviour change) – DONE 2026-12-07
Can be pulled into develop on its own: tests and docs only, plus a README link.
- [x] Config reference for the existing functionality, with a roadmap section: `Code/Libs/ODC/TranslationConfig.md`
      (linked from `README.md`).
- [x] Proposed config reference + migration guide: `Design/PayloadSerialisation/TranslationConfig_v2.md`
      (replaces the old "write a config reference" bullet; covers `Codecs`, placeholders, `$Switch`, `$Ref`,
      `Variants`, `Envelope`/`Item`/`<ITEMS>`, `$IfAbsent`, `$As`/`$OnRangeError`, `PointIdentities`, `Framing`).
- [x] Golden tests: `Code/tests/ODC_tests/TranslationGoldenTests.cpp` (15 cases, 145 assertions), byte-exact:
      default template and CBOR, a layered point map (shared base + per-port override, `MustOverride` filter, output, `IsMapped`), Route-By-Id (both
      styles), octet string formats, template payload text per event type, CBOR maps/literals/absent `<POINT:>`,
      deserialisation requirements and defaults, legacy `%e` datetime, the regex-template datetime example from the docs,
      CBOR structure string-vs-inline. Expected values were worked out independently (Python), not copied from output.
- [x] KafkaPort tests for `MustOverridePTMEntries` / `OverridesCreateNewPTMEntries` through a real config file +
      overrides (`Code/tests/KafkaPort_tests/Config.cpp`; `TryBuild` can now take a config file).
- Already covered elsewhere (not duplicated): DOE Lua (`libLua_tests/LuaTranslation.cpp`: schedule, 100-step split,
  defer, list of events), key hints/clashes/DYNAMIC, `<POINT:>` lookup precedence (`TranslationTests.cpp`).
- Later phases convert these tests' configs by hand to the new keys and must reproduce identical outputs.
  (Tests that pin a *quirk* say so in a comment; a deliberate change updates the test and the current-behaviour doc.)

**Things Phase 0 found out about the current behaviour** (all now pinned by tests and written in the reference):
- CBOR arrays *and maps* are indefinite-length (`9f…ff`, `bf…ff`); a double is written as float32 when exact, else float64.
- Template numbers: analogs `std::to_string` (6 decimals; tiny values become `0.000000`), binaries `1`/`0`.
- Only some payloads have a text form (`GetPayloadString`); others (`DoubleBitBinary`, command events, `TimeAndInterval`,
  `SecurityStat`, `OctetStringQuality`) give the literal `<no_string_representation>` in a template. CROB text is
  `|PULSE_ON|Count 2|ON 150ms|OFF 250ms|`.
- The default template doesn't quote `<PAYLOAD>`, so octet strings make invalid JSON.
- Missing `<POINT:x>`: template leaves `<POINT:x>`, CBOR writes the text `POINT:x`; unmapped points use the default point
  (so placeholders reach the message unless `BlockUnknownPoints`).
- Template deserialisation: regex-based, whitespace in the *template* matches any whitespace, numbers parsed leniently
  (`"5 and more"` → 5 if last), default timestamp = now; CBOR default timestamp = **0**; CBOR needs a payload and an exact shape.
- Legacy datetime: `%e` can be anywhere when formatting but must be last when parsing (so a format like `%S.%eZ` is producer-only).
- `CBORStructure`: JSON for a point, but a *string* of JSON at port level.
- Key scripts don't fall back to `DefaultLua`; Lua states are per script per role (payload serialiser / key / deserialiser).
- `MustOverridePTMEntries` also drops points created by `OverridesCreateNewPTMEntries` (they aren't marked overridden).
  Same in 1.11.0, from reading `git show 1.11.0:Code/Ports/KafkaPort/KafkaPort.cpp` — **no regression found**
  (not verified by running a 1.11.0 build).
- Producer only merges quality events / deduplicates for sources that have points in the PTM (the `EventDB` is built from the PTM).

### Phase 0b – Benchmark and profile (before Phase 1)

- A benchmark (Catch2 `BENCHMARK`, or a small executable in the tests tree) of the translation hot path, with the current code: events per
  second and allocations per event for serialising and deserialising, through the `TranslationEngine` and through a Kafka port with a stub
  producer. Configs: the default template, a typical template with point fields, CBOR, a dynamic key, and a deployment-sized config (hundreds
  of ports × a few hundred PTM entries after `MustOverride`) for memory and start-up time (F4/F5).
- Profile the hot path (e.g. `perf`, heaptrack) and record the results here: that's the baseline the new code is compared with.
- Re-run at the end of each phase. A simple config that the old model could do mustn't be materially slower; anything else is a finding, to be
  acted on only if it matters.

### Phase 1 – Field model (libODC core, new files)
- `include/opendatacon/FieldModel.h`, `Code/Libs/ODC/FieldModel.cpp`:
  - `Value` = `variant<monostate, bool, int64_t, uint64_t, double, std::string, std::vector<uint8_t>>`.
  - `FieldRef` parsed from `<NAME>` / `<POINT:x>` / `<PARAM:x>` / `<DYN:x>` / `<NOW>` / `<UUID>` / `<ITEMS>` / `<ITEMCOUNT>` /
    constants; `Scope` (item / envelope / any) for D4 checks; `IsStatic(SourceLookupMethod)` (replaces per-codec
    `FindNonStaticElement`).
  - Getters from `SerialiseContext`; setters into an `EventBuilder` (accumulates type/index/payload/quality/time/
    source + key-hint conflict rules, currently duplicated in Template and CBOR deserialisers).
  - `Coerce(Value, TargetType, Policy)` with `Error|Clamp|Default` and a warning for each non-`Error` coercion (D2; no rate limiting).
  - Conversion registry (D20): built-ins (plain types, `Int32Bits`, `ms_since_epoch`, `google.protobuf.Timestamp`, `DateTime` with options incl.
    date-only, `Scale`, `Map`), default conversions per (source type, target type); global registration by libraries (lazy-loaded by name, as codecs); compiled at load.
  - `Fields` (D20): per-placeholder conversions for every codec type, keyed by `$Field` or `$Alias`.
  - `<PAYLOAD:part>` (every composite payload) and `<QUALITY:flag>` getters/setters (D20), with the read defaults (part: point field, parameter,
    type; quality: `ONLINE`); a whole composite payload as a map of its parts.
  - `TypedPointFields`: point extra fields pre-converted per codec at load (D3).
  - Datetime (D16): `DateTimeOptions` only; reject a format with `%e` right after a seconds directive and `.` with a
    helpful message; absent timestamp on decode = now for every codec (D15).
  - `<PARAM:x>` (D18): resolved when the codec is created from its parameter map, so **static** (allowed in keys, envelopes and
    items); a required parameter nobody supplied is a load error; a name supplied by both the port and config is an error.
  - The default event layout shared by the JSON and CBOR codecs (D15a).
  - (DONE, D16) `ParseDate()` accepts 0–9 fractional digits, flooring to milliseconds; tests in `UtilTests.cpp`.
  - `Layout` tree compiled from JSON: object/array/literal/field/`$Switch`/`$Ref` nodes, with `Variants`,
    `Envelope`, `Item`, `Fragments`, `$IfAbsent`. Format-agnostic; codecs walk it.
  - Reading rules shared by the structured codecs (2026-12-09): maps by key, extra members ignored, arrays positional, literals equal; interpolated
    strings matched like a Template (literal separators, shortest match; adjacent placeholders are a config error in a reading codec); envelope
    `<NOW>` = time of items without `<TIMESTAMP>`, `<PARAM:>` must equal, `<DYN:>` to the port (`EventsOut.Envelope`); `$IfAbsent` default
    before a part's chain; the point is found before switches are decided. Static: parts/flags dynamic, an alias as its `$Field`.
- Unit tests for parsing, scope checks, coercion matrix, absent handling, static analysis.

### Phase 2 – Async translator interfaces + factory (breaking, internal)
- `Translation.h`: interface sketch v3 – `SerialiseContext`, `MessageOut`, `EventsOut`, sinks; `ISerialiser`
  (`SetOutput`, `Feed`, `FeedBatch`, `Flush`, `Analyse`), `IDeserialiser` (`SetOutput`, `Feed`, `Flush`,
  `PointIdentities`); `SyncSerialiser`/`SyncDeserialiser` helper bases for stateless codecs.
- Lifetime: translators get a handler tracker / shutdown so sinks never fire after teardown (same pattern as
  other Lua wrappers).
- `TranslationFactory`: string-keyed registry `Register(name, creator)`; creators take
  `(const Json::Value& codec_config, const TranslationConfig&, TranslationRole)`. Lazy-load table maps codec name →
  shared library (`"Lua"`→LuaWrappers, `"Protobuf"`→ODCProtobuf), generalising today's Lua special case.
  `EventTranslationMethod`/`KeyTranslationMethod` enums removed.
- `PointResolver` → list of identity field-sets tried in order (D7).
- Port Template and `LiteralSerialiser` onto `Sync*` bases unchanged in behaviour (golden tests). The **old CBOR**
  serialiser/deserialiser gets the same *mechanical* adapter so it keeps working and its Phase 0 cases keep passing,
  and is then **replaced** in Phase 4 (D15). No effort goes into preserving it beyond that.
- Lua (`Code/Libs/LuaWrappers/LuaTranslation.cpp`): post every call to the existing `pStrand`, **remove the
  mutex**, results via sink; add `odc.emit` / `odc.emit_events`; `return` values still work (D section above).

### Phase 3 – TranslationEngine: config model + async
- (DONE, D19) `ConfigParser::ProcessFile()` applies `Inherits` found in `ConfOverrides` too, before the overrides' own elements; tests in
  `ConfigParserTests.cpp`.
- Codec parameters (D18): a codec creator takes a parameter map built from the definition's `Params`, the reference's `Params`
  (`{"Codec": name, "Params": {...}}`) and the port's own values; codec references are a name, a reference object, or an inline definition.
- `ParseTranslationSettings`: `Codecs` (additive by name across layers, F3; shared through `Inherits`, D9/D17e),
  payload/key codec references at default and per-point level (names: D17a), `PointIdentities`, and the variant query for ports (D5). Old keys removed (D13), with no special detection (D17d): the migration guide lists them.
- Engine becomes async: `SetOutputs(MessageSink, EventSink, ErrorSink)`, `Feed(event, sender, dyn, variant)`,
  `FeedBatch(...)`, `FeedPayload(channel, key, payload, variant)`, `Flush()`. Pairs payloads with keys per D12.
  Owns translators' lifetimes; drains on shutdown.
- `TranslationLibraries` in the main config: loaded by `DataConcentrator` before ports are built (conversion registrations from C++ libraries,
  C and Lua scripts; see the conversions sketch). C API `odc_register_conversion`.
- C API (`Code/Libs/CAPI/C_Helpers.cpp`): `odc_TranslationCreate(config_json, direction, callbacks…)` with C
  callbacks for messages, events and errors (+ user context pointer), `odc_TranslationFeed*`, `odc_TranslationFlush`,
  `odc_TranslationDestroy` (guarantees no callbacks after return). No blocking wrappers (D14).
- Convert test/golden configs to new keys; outputs must match Phase 0 goldens.

### Phase 4 – Codecs on the field model
- **New CBOR codec** on `Layout` (jsoncons), per D15: definite-length output, shortest-float, any field as a map key,
  maps matched by key in any order with unknown members ignored, optional payload, timestamp defaults to now, one layout
  walker. **No equivalence with the old wire format is required**: the old CBOR cases in
  `TranslationGoldenTests.cpp`/`TranslationTests.cpp` are rewritten for the new behaviour (interop-check the output
  with an independent CBOR library, as was done for the expected bytes in Phase 0).
- New structured **JSON** codec (jsoncons), incl. `Envelope`/`<ITEMS>`, `$Switch`, variants, `$IfAbsent`.
- Template stays regex-based but uses the shared field model for placeholder values and EventBuilder for decoding.
  Its output stays byte-for-byte, except datetimes follow D16 (chrono style only; RFC 3339 UTC by default), written with a `DateTime` `Fields` entry (D20).
- Lua: pass `dyn` to `serialise`/`deserialise`; deserialiser can return/emit envelope dyn values.

### Phase 5 – Protobuf codec (`Code/Libs/ODCProtobuf`, optional, `-DUSE_PROTOBUF` style CMake option)
- Vendor `php-upb.{c,h}` + `utf8_range.{c,h,_sse.inc,_neon.inc}` from a pinned protobuf release tag into
  `Code/submodules/upb/` (copied, not a submodule) with `UPDATE.md` + a fetch script recording the tag.
  CMake: static lib, SYSTEM includes, warnings off for C, PIC.
- Licences: add BSD-3 (protobuf) and MIT (utf8_range) to `3rdPartyLicenses`, mention in `NOTICE.txt`.
- Private C++ wrapper (from prototype) in a `.cpp` – include `php-upb.h` last, never from headers.
- Codec: loads `DescriptorSet` (file path or `builtin:` resource), resolves message + all field paths at load,
  compiles `Layout` → field-def plan; type checks against descriptor (D2/D3); oneof via `$Switch`; repeated via
  `<ITEMS>` and literal arrays; nested messages; presence-aware decode (D8); well-known Timestamp.
- Framing layer (Phase 5b, small): `ConfluentSchemaRegistry` (magic 0, 4-byte id, protobuf message-index varints)
  and `LengthPrefix`. Static SchemaId (D11).
- CI: Linux GCC/Clang (+ASan/UBSan job), Windows MSVC, armhf/aarch64 – first time upb is built on MSVC/ARM here.
- Tests: round-trip, interop fixtures generated once by Python protobuf and committed (no runtime Python dep),
  corrupt input, type-mismatch config errors.

### Phase 6 – Sparkplug B preset + MQTT port option

**An MQTT port is out of scope for this work** (it comes later, as its own project). Sparkplug B over MQTT is a **mandatory use case that this
work must cover conceptually**: the codecs, variants, parameters, envelopes, batching and dynamic fields have to be able to support it, and the
preset is built and tested through the engine, but nothing here depends on a port that doesn't exist yet.

- Ship `sparkplug_b.desc` (generated from eclipse-tahu `sparkplug_b.proto`, EPL-2.0 – check licence for bundling
  the descriptor; alternatively embed only the generated descriptor bytes, which is common practice) and a
  `builtin:sparkplug_b` codec config (payload + topic variants birth/data/death), incl. DataType mapping and
  `int32_bits` coercion. The topic codec uses `<PARAM:Group>`/`<PARAM:Node>` (D18) and `<POINT:Device>`; whether the port uses it or
  builds topics in code is the MQTT port plan's choice (both are possible).
- Generic MQTT port (separate effort/plan): Sparkplug mode = session logic (NBIRTH/DBIRTH, NDEATH via will, bdSeq,
  seq 0–255, rebirth on gap, STATE/host app awareness), using the preset via the normal codec interfaces.

### Phase 7 – Migrate KafkaPort, clean up
- KafkaProducer: registers sinks with the engine; `Event()` feeds; produces from the message sink (incl.
  unsolicited Lua emits); `Flush` on disable/shutdown.
- KafkaConsumer: poll loop feeds payloads; events published from the event sink. **Offset commit only after the
  sink has run** for that record (or after an error callback) – needs a per-record completion token.
- Convert `ExampleConfig/*Kafka*` (incl. `Kafka-DOE-DNP3`) to new keys; optionally update `DOESchedule.lua` to show
  paced writes via `odc.emit_events`.

### Deferred / later
- Value maps (D6), schema registry lookup (D11), Avro codec,
  declarative `GroupBy` aggregation (DOE outbound), numeric text formatting in structured codecs.

### Risks
- upb amalgamation shape/API drift across protobuf releases → pinned tag, update script, interop tests.
- MSVC/ARM builds of upb not yet verified here (CI in Phase 5).
- Async conversion: ordering across translators, teardown races, Kafka commit semantics → explicit tests
  (TSan job), handler-tracker pattern.
- Breaking config change without adapter → migration guide + clear config errors naming the old key.
- Scope creep into the MQTT port → kept as a separate plan.

## Implementation status (all phases) and deviations from this plan

All phases are implemented and uncommitted. Where the implementation differs from the text above, this section wins.

**Done:** Phase 0b benchmark (`Code/tests/Translation_bench`, `Design/PayloadSerialisation/bench/`: baseline, results and analysis); the engine, codecs (Template, Literal, JSON, CBOR, Lua,
Protobuf), layouts, conversions; KafkaPort, LuaWrappers and C API (2.0) migrated; `TranslationLibraries` and conversions from C and Lua; Protobuf (`Code/Libs/ODCProtobuf`, upb vendored in
`Code/Libs/ODCProtobuf/upb`, option `PROTOBUFCODEC`) with Framing and the built-in Sparkplug B codecs; example configs converted; `Code/Libs/ODC/TranslationConfig.md` replaced by the new reference.

**Deviations and judgement calls:**
- **jsoncons** (v1.10.0) writes and reads JSON and CBOR; no hand-written encoders. CBOR floats are single precision when exact (no half), map keys are text (jsoncons can't write
  others), lengths are definite (the layout is built as an `ojson` tree first). The `Float64` conversion no longer forces a double. JSON numbers print as `1.0` and `5.0`.
- **Member order.** Config objects are read by jsoncpp, so the members of a layout object are in alphabetical order, and so are the members of messages. A `Map` object with several keys for one
  value and no `MapRead` is a config error; a `Map` (and `MapRead`) can be a list of `[from, to]` pairs, where the first counts. `$Cases` stays an object (reading decides a case by value).
- **Values carry tags** (`EnumValue`, `TimeValue`, `float`), so conversions run on runtime types; `ConversionSpec` has only Options, Policy and Context.
- **Sinks** are called once per message. `DoneCallback` is `std::function<void(bool ok)>`. The Lua key script has a mutex; the payload script runs on a strand, and its destructor waits for timers.
- **Feed is a post.** The stateless codecs (everything except Lua) run their inputs on a strand of their own (the outputs keep the order of the inputs), or on the io pool if
  `PublishSequenceGuarantee` is false (a port or codec option, default true; Lua ignores it). Inputs are copied. `Drain(done)` on translators and the engine flushes and waits for what was fed; ports call it when they stop.
  Keys stay synchronous (`SerialiseNow`).
- **Kafka consumer** commits a batch's offsets as soon as it has been fed to the codecs (and the fed offsets of partitions that are revoked), and drains on disable. Polling backs off (the same exponential back-off as
  for an empty poll) while `MaxRecordsInFlight` (default 10,000) fed records are unfinished. The producer drains too before it drops its producer. Measurements: `Design/PayloadSerialisation/bench/e2e/README.md`.
- **Engine:** points without their own codec share the port's resolved one. A variant that the key codec has is used for the key too. In `DYNAMIC` mode the fallback deserialiser finds
  the point by its `<POINT:>` fields (a `FallbackResolver`). Template deserialisation has to match the whole message (the 1.12 code ignored trailing text after a final number).
- **Built-in codecs:** `builtin:default-template`, `builtin:default-json`, `builtin:default-cbor`, `builtin:sparkplug_b` and `builtin:sparkplug_b-topic`.
- **C API 2.0:** one datetime pair (`ms_since_epoch_to_datetime`, `datetime_to_ms_since_epoch`, taking `C_DateTimeOptions`) and no standalone `odc_*` functions; `register_conversion`;
  libraries export `odc_translation_init()`. Version 1.x libraries don't load.
- **Protobuf runtime:** swapped from upb to starwing's `pb.h` (submodule `Code/submodules/lua-protobuf`, 0.6.0), after `lpb_PoC` passed on all platforms. The codec is built into libODC (no `ODCProtobuf`
  library, no `PROTOBUFCODEC` option): `Code/Libs/ODC/ProtoSchema.*` reads a descriptor set once into an immutable view, `ProtobufCodec.cpp` writes `Data` to the wire and reads it back directly (no message object).
  The Lua hosts get lua-protobuf's `pb` modules, `pb.io` and `protoc` (built in) by `require`. Maps, groups and extensions aren't supported.
- **Protobuf:** the layout is checked against the descriptor when the codec is made for names and nesting (including fragments, switches and oneofs), not for the types: a value that doesn't
  fit its field is an error for that event. A oneof is written by its name (`"value" : {...}`) or by naming the member, and read both ways. Map fields aren't supported. Fields without
  presence are always there when reading (their default, if not set). `Framing`: `ConfluentSchemaRegistry` (a fixed schema id; message indexes zigzag varints, `[0]` is one byte) and `LengthPrefix` (a varint).
- **Lua:** `odc.Translation` (`Code/Libs/LuaWrappers/README.md`) is the engine for a script, as the C API's `translation_*` functions are (it also has `drain()`, which the C API doesn't). It is in every Lua host,
  so a LuaPort can stand in for an MQTT port. `TranslationEngine::CreateFromConfig()` builds an engine from JSON for both.
- **Sparkplug:** there's no MQTT port, so the session logic is tested by a stand-in: `Code/tests/Integration_tests/SparkplugTests.cpp` runs a node and a host as two LuaPorts (`SparkplugLua/`,
  using `odc.Translation`) over TCP to a third that stands in for the broker (subscriptions, retained STATE, wills), through a whole opendatacon: births, data with the seq wrapping, a lost
  message and the rebirth, a clean NDEATH (drained on `Disable()`) and a will, an old will, a host restart. It found three gaps, now closed: the builtin codecs had no node variants (`nbirth`,
  `death`, `ncmd`, and their topics); a message that has only an envelope couldn't be read (it's now zero events with the `<DYN:>` values); and a port couldn't tell which message events were
  from (`FeedPayload` has a cookie that comes back in `EventsOut`).
- **Performance:** see `Design/PayloadSerialisation/bench/README.md`. The serialiser is about 10% (template) to 5x (CBOR with point fields) slower than before in absolute terms (about 0.2 to 1.4 us an event),
  memory per point is about double, and build time for 60,000 points is 0.4 s.

- Default `PointIdentities`: one list per layout set (base, then variants), excluding switch-only fields; logged at debug.
