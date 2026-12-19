# Event translation configuration reference

Translation turns events into messages (producing) and messages into events (consuming). It's configured the same way for every port that has it
(KafkaPort, LuaPort, and the C Port API). A **codec** (`Template`, `JSON`, `CBOR`, `Protobuf` or `Lua`) writes and reads the message, and a **key codec** makes the key.
The design decisions (D1, D2, ...) that are mentioned are explained in [Plan.md](../../../Design/PayloadSerialisation/Plan.md).

## Terminology

The words that the rest of this document (and the code and the other APIs) use. They're in the order of the flow: an event goes in, a message comes out, and the other way round.

| Term | Meaning |
|---|---|
| **Event** | What opendatacon passes between ports: an event type (`Analog`, `Binary`, a control, ...), an index, a payload, quality flags, a timestamp and the source port. |
| **Point** | An event type and an index (and, if `PointTranslationSource` says so, the source or sender). Events of one point are the successive values of it. |
| **Message** | What the other protocol carries: a **channel**, a **key** and a **value**. |
| **Channel** | Where a message goes or comes from: a Kafka topic, an MQTT topic. A port has a default (`DefaultChannel`, or `DefaultTopic` for the KafkaPort) and a point can have its own. |
| **Key** | The identifying part of a message (a Kafka key, an MQTT topic's tail). When reading, it can say which point the message is for (a **hint**). |
| **Value**, **message payload** | The body of a message. Not to be confused with the **event payload**, the data in an event (`<PAYLOAD>`). |
| **Direction** | **Forward** (producing, serialising): events to messages. **Reverse** (consuming, deserialising): messages to events. **Both**. An engine is built for a direction, and does nothing for the other. |
| **Serialise**, **deserialise** | Make messages from events, and events from messages. `Feed` and `FeedPayload` in C++, `odc.Serialise()` and `odc.Deserialise()` in Lua, `translation_serialise` and `translation_deserialise` in the C API. |
| **Codec** | What writes and reads one part of a message. A **payload codec** makes the value, and a **key codec** makes the key. A codec has a **type** (`Template`, `JSON`, `CBOR`, `Protobuf`, `Lua`, `Literal`, ...), and is made from a **definition** in the port's `Codecs`, which is referred to by name. With no `DefaultPayloadCodec` or `DefaultKeyCodec`, the built-in ones are used (the [default template](#the-default-template), and an empty key), and points that aren't in the PTM use the defaults too. |
| **Layout** | The shape of the messages that a codec writes: one item, or an **envelope** with any number of **items** in it (batching). A codec can have named **variants** of its layout (`birth`, `data`, ...), which the port chooses for each message. |
| **Field**, **placeholder** | A value that a codec puts in a message or takes from one (`<INDEX>`, `<PAYLOAD>`, `<POINT:name>`, ...), and how it's written in a layout. |
| **Conversion** | How a field's value is turned into the text or number of a layout and back (`$As`): a date format, a `Map`, a scale. |
| **Parameter** | A constant of a codec, fixed when it is created (`<PARAM:name>`): a site id. Static, so it can be in a key. |
| **Dynamic value** | A value that the port gives with each message (`<DYN:name>`): a sequence number. It differs from message to message. |
| **PTM** | The point translation map: which points are translated, with their channel, codecs and extra fields (`<POINT:name>`). It's also how a message is matched to a point when reading. |
| **Engine** | What a port has to translate: built from the port's config (the PTM, the codecs and the options), it takes events and messages, and gives messages and events. It's a `TranslationEngine`, and a port has it as a `PortTranslation` (which also takes care of the strand and of stopping). |
| **Input**, **output** | The engine is fed events and messages (inputs), and its results go to outputs: the messages, the events (and the dynamic values of their envelope), and errors. Results can come later, from any thread: a codec can hold events back, or a script can emit when a timer fires. A port that has an engine gets them as `Serialised()`/`Deserialised()` (Lua) or `odc_port_serialised()`/`odc_port_deserialised()` (C). |
| **Cookie** | A value that's given with an input and comes back with the outputs that it caused, so a port can tell what they are for. |
| **Flush**, **drain** | Flush asks the codecs that hold events back to emit them. Drain flushes, then waits until everything fed so far has been processed and its outputs made: what a port does when it's disabled. |
| **Plugin** | A library that adds codec types and conversions to the engine, by name (the `LuaCodecs` plugin, for example). See [translation plugins](#translation-plugins). |

## TLDR: a 1.12 KafkaPort config on this version

**The 1.12 translation options are ignored, without an error.** A port that still has them runs with the defaults (the default template, an empty key) in their place. Change every KafkaProducer and KafkaConsumer config:

| 1.12 | Now |
|---|---|
| `"TranslationMethod" : "Template", "DefaultTemplate" : "..."` | `"Codecs" : { "t" : { "Type" : "Template", "Template" : "..." } }, "DefaultPayloadCodec" : "t"` |
| `"TranslationMethod" : "CBOR", "DefaultCBORStructure" : "[\"INDEX\", ...]"` | `"DefaultPayloadCodec" : { "Type" : "CBOR", "Item" : ["<INDEX>", ...] }`: JSON, not a string, with `<...>` around placeholders. **The CBOR bytes are different** to 1.12's. |
| `"TranslationMethod" : "Lua", "DefaultLuaFile" : "x.lua"` (or `DefaultLua`) | `"DefaultPayloadCodec" : { "Type" : "Lua", "File" : "x.lua" }` (or `"Code"`). Scripts don't change. |
| `KeyTranslationMethod`, `DefaultKey`, `DefaultKeyTemplate`, ... | `"DefaultKeyCodec"`: a codec, as above (`{ "Type" : "Literal", "Value" : "..." }` for a fixed key) |
| In a `PointTranslationMap` entry: `Template`, `CBORStructure`, `Lua`, `LuaFile`, `Key`, `KeyTemplate`, ... | `"PayloadCodec"` and `"KeyCodec"`: a codec's name, or a codec. (The old names are taken as the point's extra fields.) |
| `<EVENTTYPE_RAW>`, `<QUALITY_RAW>`, `<DATETIME>`, `<PAYLOAD_STRING>` | `<EVENTTYPE>`, `<QUALITY>`, `<TIMESTAMP>`, `<PAYLOAD>`, converted with the codec's `Fields`, eg. `"Fields" : [ { "$Field" : "<QUALITY>", "$As" : "Integer" } ]`. See [placeholders](#placeholders). |
| `"DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ", "DateTimeIsUTC" : true` | `"DateTimeOptions" : { "Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ" }`: drop the `.%e`, `%S` has the milliseconds |

**What changes by itself:**
* **Times:** with no `DateTimeOptions`, a time is written and read as RFC 3339 in UTC (`2023-11-14T22:13:20.123+00:00`). 1.12 used local time, `2023-11-14 22:13:20.123`: that's the default template's `DateTime`. For the 1.12 text, give the port `"DateTimeOptions" : { "Zone" : "local", "Format" : "%Y-%m-%d %H:%M:%S" }`.
* **Reading a template:** it has to match the whole message (1.12 ignored text after the match).

**What doesn't change:** `DefaultTopic`, a point's `Topic`, `PointTranslationMap` (`Index`, `Range`, `Source` and extra fields, and the layering options), `KeyClashDetection`, `PointTranslationSource`, `OctetStringFormat`, `RegexEscapeTemplates`, `NativeKafkaProperties`, `ServerType`, the client sharing options, `BlockUnknownPoints`, `DeduplicateEvents` and `ConsumerFastForwardOffset`.

**New for a consumer** (the defaults are fine): `MaxRecordsInFlight` and `PublishSequenceGuarantee` (see [KafkaPort](#kafkaport)). Offsets are committed once records have been given to the codecs, and on a rebalance.

A producer, before and after (the same messages):

```json
// 1.12
"DateTimeIsUTC" : true, "DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ",
"TranslationMethod" : "Template",
"DefaultTemplate" : "{\"Id\":\"<POINT:Name>\",\"Value\":<PAYLOAD>,\"Quality\":<QUALITY_RAW>,\"Time\":\"<DATETIME>\"}"
```

```json
// now
"DateTimeOptions" : { "Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ" },
"Codecs" :
{
	"telemetry" :
	{
		"Type" : "Template",
		"Template" : "{\"Id\":\"<POINT:Name>\",\"Value\":<PAYLOAD>,\"Quality\":<QUALITY>,\"Time\":\"<TIMESTAMP>\"}",
		"Fields" : [ { "$Field" : "<QUALITY>", "$As" : "Integer" }, { "$Field" : "<TIMESTAMP>", "$As" : "DateTime" } ]
	}
},
"DefaultPayloadCodec" : "telemetry"
```

The details, and the examples in this repository, are in [migrating from 1.12](#migrating-from-112).

## Contents

* [Terminology](#terminology)
* [What's different](#whats-different)
* [Structure of the configuration](#structure-of-the-configuration)
* [Fields and placeholders](#fields-and-placeholders)
* [Layouts](#layouts)
* [Codec types](#codec-types)
* [Date and time](#date-and-time)
* [Conversions](#conversions)
* [Finding the point for a message](#finding-the-point-for-a-message)
* [Keys](#keys)
* [Lua scripts](#lua-scripts)
* [For port authors: the asynchronous interface](#for-port-authors-the-asynchronous-interface)
* [Example: Sparkplug B](#example-sparkplug-b)
* [Complete examples](#complete-examples)
* [The point translation map](#the-point-translation-map-ptm)
* [KafkaPort](#kafkaport)
* [C API](#c-api)
* [Translation plugins](#translation-plugins)
* [The default template](#the-default-template)
* [Migrating from 1.12](#migrating-from-112)
* [Status of the design decisions](#status-of-the-design-decisions)

## What's different

| | 1.12 | Now |
|---|---|---|
| Choosing a method | One `TranslationMethod` for the port, so a port can't mix methods | Named **codecs**, each with a `Type`. Any point can use any codec, and payloads and keys use the same ones. |
| New formats | Built into libODC (Template, CBOR) or Lua | Registered by name. Protobuf is built in (on [lua-protobuf](https://github.com/starwing/lua-protobuf)'s `pb.h`). Avro can follow. |
| Placeholders | `<INDEX>` in templates, `"INDEX"` in CBOR | `<INDEX>` everywhere |
| Values | Everything is text in a template. | Typed: a value that is a single placeholder keeps its type (number, boolean, ...) in structured codecs. |
| Shape of a message | One event | An **envelope**, with any number of **items** in it, for batching. Any nesting. |
| Message kinds | One layout | Named **variants** (like `birth` and `data`) that the port chooses. |
| Per-message values from the port | None | `<DYN:name>` (a sequence number, a topic part, ...) |
| Finding a point | From all of the `<POINT:>` fields | From the first alternative list of fields that the message has |
| Interface | Synchronous: results are returned | Asynchronous: results go to an output. No locks in Lua. |
| Conversions | Fixed, by the method | Named conversions (`DateTime`, `Map`, `Scale`, ...) that a port can add to, chosen per field with `$As` or per placeholder with `Fields`. See [conversions](#conversions). |
| Dates and times | `DateTimeFormat`/`DateTimeIsUTC` (the legacy `%e` for milliseconds) or `DateTimeOptions` | `DateTimeOptions` only (chrono patterns, where `%S` carries the milliseconds). Default RFC 3339, UTC. See [date and time](#date-and-time). |
| CBOR | As the 1.12 wire format | Redesigned (CBOR isn't used anywhere yet, so nothing is kept for compatibility). See [`CBOR`](#cbor). |
| Old config keys | | Removed. There is **no compatibility mode**: see [migrating](#migrating-from-112). |

## Structure of the configuration

```mermaid
flowchart LR
  subgraph Writing
    direction LR
    E1([event]) --> P1["find the point<br/>(PointTranslationMap)"]
    P1 --> PC1["payload codec"] --> M1([message payload])
    P1 --> KC1["key codec"] --> K1([key])
  end
  subgraph Reading
    direction LR
    K2([key]) --> KC2["key codec<br/>(a hint)"] --> F2["find the point<br/>(PointIdentities)"]
    M2([message payload]) --> PC2["payload codec"] --> F2
    F2 --> E2([event])
  end
```

Each point has a payload codec and a key codec (the defaults, or its own). A codec is made from a definition in the port's `Codecs`, and its type (`JSON`, `Protobuf`, ...) is found by name in a global registry.

*A note on words:* "payload" is used in two senses. A `PayloadCodec` makes the **message payload** (the value part of a message), from events. The **event payload** is the data in an event, and is the `<PAYLOAD>` field. Where it isn't clear from the context, this document says which.

A port has a `Codecs` block of named definitions, and says which codec to use for payloads and for keys, by default and per point:

```json
{
	"Codecs" :
	{
		"my-json" : { "Type" : "JSON", "Item" : { "Id" : "<POINT:Site>.<POINT:Name>", "Value" : "<PAYLOAD>", "TS" : "<TIMESTAMP>" } },
		"my-key"  : { "Type" : "Template", "Template" : "<POINT:Site>/<POINT:Name>" }
	},
	"DefaultPayloadCodec" : "my-json",
	"DefaultKeyCodec" : "my-key",
	"PointTranslationMap" :
	{
		"Analog" :
		[
			{"Index" : 0, "Site" : "ES1", "Name" : "SetPoint"},
			{"Index" : 1, "Site" : "ES1", "Name" : "Power", "PayloadCodec" : "my-other-codec"}
		]
	}
}
```

| Key | Where | Meaning |
|---|---|---|
| `Codecs` | port | An object of codec definitions, by name. Layers (the files that a config `Inherits`, then the config file, then the `ConfOverrides`) are applied in order, and a definition replaces one of the same name from an earlier layer, one codec at a time (it doesn't replace the whole block). |
| `DefaultPayloadCodec` | port | The codec for message payloads. If it's not set, `builtin:default-template`. |
| `DefaultKeyCodec` | port | The codec for keys. If it's not set, the key is empty. |
| `PayloadCodec`, `KeyCodec` | map entry | The codec for the entry's points, in place of the default. The value is a name, or a codec object, for one that's only used there. |
| `PointIdentities` | port, or codec | See [finding the point](#finding-the-point-for-a-message). |
| `DateTimeOptions`, `OctetStringFormat`, `RegexEscapeTemplates` | port, or codec | As in 1.12, as the defaults for all codecs, and a codec can override them. `DateTimeOptions` and `OctetStringFormat` are the default options of the `DateTime` conversion and of octet strings as text. (`DateTimeFormat` and `DateTimeIsUTC` are gone, and the default time format has changed: see [date and time](#date-and-time).) |
| `PublishSequenceGuarantee` | port, or codec | New: see [the KafkaPort options](#kafkaport). |
| `Fields` | codec | How placeholders are converted throughout the codec: see [`Fields`](#fields). |
| `KeyClashDetection`, `PointTranslationSource`, `PointTranslationMap` (with `Index`, `Range`, `Source`, extra fields) | port | As in 1.12. |
| `DefaultTopic` and `Topic` (KafkaPort) | | As in 1.12. |
| `BlockUnknownPoints`, `OverridesCreateNewPTMEntries`, `MustOverridePTMEntries`, `DeduplicateEvents`, ... | KafkaPort | As in 1.12. |

**Built-in codecs** are named with the prefix `builtin:`.

| Name | |
|---|---|
| `builtin:default-template` | A `Template` codec with [the default template](#the-default-template). (A `JSON` codec with no layout makes the same members, typed: see [the default event layout](#default-event-layout).) |
| `builtin:default-json` | A `JSON` codec with [the default event layout](#default-event-layout). |
| `builtin:default-cbor` | A `CBOR` codec with [the default event layout](#default-event-layout). |
| `builtin:sparkplug_b` | See [Sparkplug B](#example-sparkplug-b). |

Every codec has a `Type`. The rest of its members depend on the type, see [codec types](#codec-types). A codec definition can also have `Variants`, `Envelope`, `Item` and `Fragments`: see [layouts](#layouts).

Points that use the same codec definition share it (a stateless codec is compiled once for the whole process, so hundreds of ports with a shared `Codecs` block don't each have a copy). A Lua codec has its own state for each port (and for each set of `Params`: see [sharing and separate instances](#sharing-and-separate-instances)).

How the parts of the configuration fit together:

```mermaid
flowchart TD
  L["port config<br/>(the files it Inherits, then ConfFilename, then ConfOverrides)"]
  L --> C["Codecs: named definitions"]
  L --> DF["DefaultPayloadCodec, DefaultKeyCodec"]
  L --> PTM["PointTranslationMap entries<br/>(extra fields, PayloadCodec, KeyCodec)"]
  DF -. "names" .-> C
  PTM -. "names" .-> C
  C --> T["Type"]
  T -. "found in" .-> CR[("codec types<br/>(global: built in, or a library)")]
  C --> LO["layout: Envelope, Item,<br/>Variants, Fragments"]
  C --> FL["Fields"]
  C --> PA["Params, options"]
  LO --> FO["fields: &lt;PLACEHOLDER&gt;,<br/>or $Field with $As, ..."]
  FL --> FO
  FO -. "$As names" .-> VR[("conversions<br/>(global: built in, or a library)")]
```

### Parameters

A codec can have **parameters**: constants that are fixed when it is created, used as `<PARAM:name>`. They are the answer to "this codec is the same for every port, except for this one value" (a Sparkplug group and node, a site id), and because they never change they are *static*, so they can be used in keys.

```json
{
	"Codecs" : { "site-key" : { "Type" : "Template", "Template" : "<PARAM:Site>/<POINT:Device>/<POINT:Name>", "RequiredParams" : ["Site"] } },
	"DefaultKeyCodec" : { "Codec" : "site-key", "Params" : { "Site" : "SITE1" } }
}
```

* A codec definition can have `Params` (defaults), and `RequiredParams` (names that have to be given, or loading fails).
* A reference to a codec is a name, an object `{"Codec" : name, "Params" : {...}}` (which overrides the defaults), or an inline definition.
* A port can also supply parameters from its own code (the MQTT port's Sparkplug settings, say). A name that both the port and the config give is an error.

## Fields and placeholders

A **field** is a value that a codec can put in a message, or take from one. It's written as `<NAME>`.

| Field | Meaning | Value type |
|---|---|---|
| `<EVENTTYPE>` | Event type | event type: a name by default, or a number |
| `<INDEX>` | Point index | integer |
| `<PAYLOAD>` | The payload | by event type: boolean, number, text, bytes |
| `<PAYLOAD:part>` | One part of a composite payload, such as a control's `Code` or `OnTimeMs`. See [parts of a payload](#parts-of-a-payload). | by part |
| `<TIMESTAMP>` | The event's time | time: milliseconds since the Unix epoch by default, or text with `DateTime` |
| `<QUALITY>` | Quality flags | flags: names by default, or the bits as a number |
| `<QUALITY:flag>` | One quality flag, such as `<QUALITY:ONLINE>` or `<QUALITY:COMM_LOST>`. See [quality flags](#quality-flags). | boolean |
| `<SOURCEPORT>` | The event's source port | text |
| `<SENDERNAME>` | The name of the sender: the port or connector that passed the event to this port (normally the connector) | text |
| `<POINT:name>` | The point's extra field | text (converted for the field it goes in, when the config is loaded) |
| `<PARAM:name>` | A constant that is fixed when the codec is created: given in config or by the port (a Sparkplug group, a site id, ...). See [parameters](#parameters). **Static**, so allowed in keys. | text (converted for the field it goes in, when the config is loaded) |
| `<DYN:name>` | A value that the port gives with each message (a sequence number, ...). It's always different from message to message. | by what the port gives |
| `<NOW>` | The time the message is made | time, as `<TIMESTAMP>` |
| `<UUID>` | A new unique id for each message | text |
| `<ITEMS>` | Where the items go: see [layouts](#layouts) | |
| `<ITEMCOUNT>` | How many items there are | integer |
| `<alias>` | A field of `Fields` that has an `$Alias`. See [`Fields`](#fields). | by its conversion |

*Scope.* `<EVENTTYPE>`, `<INDEX>`, `<PAYLOAD>`, `<TIMESTAMP>`, ... and `<POINT:>` belong to an item. An envelope can only use `<PARAM:>`, `<DYN:>`, `<NOW>`, `<UUID>`, `<ITEMS>`, `<ITEMCOUNT>` and constants. That's checked when the config is loaded.

*Static fields.* Whether a message could differ for events of the same point is known from the fields it uses (`<TIMESTAMP>`, `<PAYLOAD>`, `<QUALITY>`, their parts (`<PAYLOAD:part>`, `<QUALITY:flag>`), `<DYN:>`, `<NOW>`, `<UUID>` do make it differ; `<PARAM:>` doesn't). An alias is static if its `$Field` is, and a conversion doesn't change it. That's how it's decided whether a [key](#keys) is allowed.

**How a placeholder is used.** In a structured codec, a string that is *exactly one* placeholder is replaced by the field's value, keeping its type: `"Idx" : "<INDEX>"` gives a number. A string with other text around placeholders is **interpolated** into text: `"Id" : "<POINT:Site>.<POINT:Name>"`. A string with no placeholders is a literal. In a `Template` codec everything is text.

When reading, an interpolated string is matched like a `Template`: the text between the placeholders has to be there, and each placeholder takes the shortest text that fits (so `"RTU1.Bay2.Breaker"` read with `"<POINT:Device>.<POINT:Name>"` gives `RTU1` and `Bay2.Breaker`). Two placeholders with nothing between them can't be told apart, so that's a config error in a codec that reads.

## Layouts

A layout is the shape of a message. In the structured codecs (`JSON`, `CBOR`, `Protobuf`) it's written as the structure itself, with placeholders where the values go. Objects and arrays can be nested to any depth, and literals can be anywhere. A layout can have these:

| Member | Meaning |
|---|---|
| `Item` | The layout of one event. |
| `Envelope` | A layout around the items. It has `"<ITEMS>"` where the items go, in an array (or a `repeated` field), and can be at any depth. At most one `<ITEMS>`. Without an envelope the message is the item. |
| `Variants` | Named alternatives of `Item` and/or `Envelope`, which the port chooses when it makes a message. A port checks, when it starts, that its codecs have the variants it needs, and says which ones are mandatory (see its documentation). A variant that a codec doesn't have uses the base `Item` and `Envelope`. |
| `Fragments` | Named pieces of layout, to use with `{"$Ref" : "name"}` wherever a layout is wanted. |

A single event is a batch of one: an event gets the envelope, with one item in it. A port can ask for any number of items in one message (the Sparkplug birth message has all the points in it), or let the codec's own logic (a Lua script) choose.

**Member order.** The members of an object in a config are read in alphabetical order, not the order that they're written in, so a layout object makes a message
whose members are in alphabetical order. JSON and CBOR maps aren't ordered, so a reader shouldn't care. Where order matters, use an array (a positional `Item`,
a `Map` written as a list of pairs, `Fields`, `PointIdentities`).

**Reading an envelope.** A message with several items gives one event for each. The envelope's own fields are read too:

* `<NOW>` is the time of every item that has no `<TIMESTAMP>` of its own (the time of reading, if the envelope has none either).
* `<PARAM:name>` has to be equal to the codec's value, like a literal.
* `<DYN:name>` values are given to the port with the events (a sequence number to check, for example).

**No envelope.** Without an `Envelope`, the message is the item: one event per message. A port that gives such a codec a batch gets one message for each item. In `JSON` and `CBOR` the `Item` can be an array, for a compact, positional message: `["<INDEX>", "<PAYLOAD>", "<TIMESTAMP>"]`.

**Directives.** A layout is the message's own structure, so the words of this configuration language that appear *inside* it start with `$`, the way JSON Schema writes `$ref`, and can't be mistaken for members of the message: `$Field`, `$As`, `$OnRangeError`, `$IfAbsent`, `$Alias`, `$Switch`, `$Cases`, `$Default` and `$Ref`.

* `<NAME>` and `$Name` are different things. A placeholder is a *value* (data from the event, the point or a parameter), written inside a string. A directive is an *instruction about the layout* (a conversion, a conditional, a reference), written as an object key. An object that has `$` keys is a directive, and all of its keys are directives.
* A real member whose name starts with `$` is written with a second one: `$$name` is the member `$name`.
* The keys of a codec definition (`Type`, `Item`, `Envelope`, `Variants`, `Fragments`, `Params`, `Framing`, ...) are not inside a layout, so they have no `$`. For the same reason a codec can have `OnRangeError` as an option for the whole codec, while a field has `$OnRangeError` for just itself.

**Field options.** A value can be an object instead of a string, to say more about it:

```json
{ "$Field" : "<PAYLOAD>", "$As" : "Number", "$OnRangeError" : "Clamp", "$IfAbsent" : "Omit" }
```

| Option | Meaning |
|---|---|
| `$Field` | The placeholder. |
| `$As` | The conversion: `Number`, `Integer`, `Boolean`, `Text`, `Bytes`, `Float32`, `Float64`, `Int32Bits`, `DateTime`, `Scale`, `Map`, ... and, for a protobuf field, the name of its type (`google.protobuf.Timestamp`). A conversion's options are other members of the field (`"Factor" : 0.001`). See [conversions](#conversions). |
| `$OnRangeError` | What to do when the value doesn't fit: `Error`, `Clamp` or `Default`. |
| `$IfAbsent` | What to do when the field has no value (a `<DYN:>` that wasn't given, a point without that extra field, an event with no payload): `Omit` the member, write `Null`, `Error` (don't send), or `{"Default" : ...}`. When reading, a `Default` is used for a member that the message doesn't have, before any other default (such as a [part's](#parts-of-a-payload)). |
| `$Alias` | Only in `Fields`: a name for the field, used as a placeholder. See [`Fields`](#fields). |

**Absent values.** By default a member that is a single placeholder is left out if the value is absent. Text that is made of several placeholders, and one is absent, makes the event *not be sent*, with a warning (this is a deliberate difference to the 1.12 template, which wrote the placeholder text). `IfAbsent` changes that for any member.

**Conditionals.** `$Switch` picks one layout by the value of a field. It's limited on purpose, so it can be checked when the config is loaded; anything more complicated is a job for Lua.

```json
{ "$Switch" : "<EVENTTYPE>", "$Cases" : { "Analog" : {"analog_value" : "<PAYLOAD>"}, "Binary" : {"binary_value" : "<PAYLOAD>"} }, "$Default" : { } }
```

* The field has to be known before a message is read: `<EVENTTYPE>` (from the point), a `<POINT:>` or a `<PARAM:>`, or an [alias](#fields) of one of them.
* When reading, the point is found first, from the fields that aren't inside a switch (and the key), and then the switch is decided. So the fields that identify a point can't be only inside a switch.
* The cases are matched against the field's value as text, converted as it is everywhere in the codec. If `Fields` makes `<EVENTTYPE>` an integer, the cases are `"1"`, `"3"`, ...; to switch on the names and write the numbers, give the numbers an alias. The case keys are checked against the values the field can have when the config is loaded.

### `Fields`

`Fields` is a codec member: a list of field options that says how a placeholder is converted *everywhere* in the codec (envelope, items, variants and fragments). It works for every codec type, and it's how a `Template` converts.

```json
{
	"Type" : "Template",
	"Template" : "<EVENTTYPE>,<INDEX>,<PAYLOAD:OnTimeMs>,<TIMESTAMP>",
	"Fields" :
	[
		{ "$Field" : "<EVENTTYPE>", "$As" : "Integer" },
		{ "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 },
		{ "$Field" : "<TIMESTAMP>", "$As" : "DateTime", "Format" : "%FT%T%Ez" }
	]
}
```

* A placeholder that isn't in `Fields` uses the default conversion for its type (see [conversions](#conversions)). In a layout, a field's own `$As` overrides `Fields` for that one field.
* To convert a placeholder two ways, give an entry an `$Alias`. The alias is a placeholder of its own: `{ "$Alias" : "TS_TEXT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime" }` is used as `<TS_TEXT>`, while `<TIMESTAMP>` keeps its own conversion.
* Two entries for the same placeholder or alias, or an alias that is the name of a placeholder or has a `:` in it, are config errors.
* (`$Alias` has nothing to do with a Sparkplug metric alias, which is a point field.)

## Codec types

### `Template`

As in 1.12: text with placeholders, in both directions, and regular expressions with `RegexEscapeTemplates`. It has **no** envelope, items or typed values. When reading, the template has to match the **whole** message (1.12 also accepted a message with more text after what the template matched).

```json
{ "Type" : "Template", "Template" : "<EVENTTYPE>,<INDEX>,<PAYLOAD>", "Variants" : { "short" : { "Template" : "<INDEX>" } } }
```

Fields `<DYN:>`, `<NOW>`, `<UUID>` and the parts (`<PAYLOAD:part>`, `<QUALITY:flag>`) can be used. Conversions are given with [`Fields`](#fields): when reading, each one runs in reverse on the text that the template matched. A `<POINT:name>` that the point doesn't have is **left in the message as text**, as in 1.12. With the same conversions (the [migration guide](#placeholders) has them), output is byte for byte what 1.12 wrote.

### `JSON`

Structured JSON, from a layout. Messages are written compactly (no spaces), with proper escaping, and values are typed: an `Analog` is `230.5`, a `Binary` is `true` or `false`.

```json
{
	"Type" : "JSON",
	"Item" : { "Id" : "<POINT:Site>.<POINT:Name>", "Value" : "<PAYLOAD>", "Quality" : {"$Field" : "<QUALITY>", "$As" : "Integer"},
		"TS" : {"$Field" : "<TIMESTAMP>", "$As" : "DateTime", "Zone" : "UTC", "Format" : "%FT%T%Ez"} },
	"Envelope" : { "Producer" : "odc", "Count" : "<ITEMCOUNT>", "Points" : "<ITEMS>" }
}
```

Reading JSON follows the same layout, by the same rules as [`CBOR`](#cbor): maps are read by key, in any order, and members that the layout doesn't mention are ignored; arrays are positional; a literal in the layout has to be equal to the message's. A number like `1.0` and `1` are both a number to read.

### `CBOR`

CBOR with `<NAME>` placeholders, a layout (so with `Item`, `Envelope`, ...) and typed values. **This is a new design, not the 1.12 wire format**:
CBOR translation isn't used anywhere yet, so nothing is kept for compatibility. What it does:

* **Definite length.** Arrays and maps are written with their length (the layout knows it, also for `<ITEMS>`), not as indefinite-length items.
  The reader accepts both.
* **Float size.** A floating point value is written as single precision if that doesn't change it, and double otherwise (`1.0` is 5 bytes,
  `0.1` is 9 including the type byte). The reader also takes half precision.
* **Map keys are text.** A field that's a key is written as text (`{"<INDEX>" : "<PAYLOAD>"}` has the key `"7"`), as in `JSON`. A message with other
  kinds of keys is read with their text.
* **Maps are read by key.** Members can be in any order, and members that the layout doesn't mention are ignored, so a message can have more
  added to it without breaking readers. Arrays are positional. A literal in the layout has to be equal to the message's.
* **The payload is optional**, as in the other codecs. A missing timestamp is the time the message is read, as in the other codecs.
* A `<POINT:name>` that the point doesn't have is handled by `$IfAbsent`, like everywhere (no text like `POINT:name` is written).

```json
{ "Type" : "CBOR", "Item" : { "timestamp" : "<TIMESTAMP>", "type" : "<EVENTTYPE>", "index" : "<INDEX>", "quality" : "<QUALITY>", "payload" : "<PAYLOAD>", "source" : "<SOURCEPORT>" },
  "Fields" : [ { "$Field" : "<EVENTTYPE>", "$As" : "Integer" }, { "$Field" : "<QUALITY>", "$As" : "Integer" } ] }
```

(A compact layout is a layout that is an array: `["<TIMESTAMP>", "<EVENTTYPE>", "<INDEX>", "<QUALITY>", "<PAYLOAD>"]`.) With no `Item`, the codec uses the [default event layout](#default-event-layout).

The payload types are a `Binary` as a boolean, an `Analog` as a float, a `Counter` as an unsigned integer, an `OctetString` as a byte string, a quality event as the
flags, a `ConnectState` as text, and the composite types (`ControlRelayOutputBlock`, the `AnalogOutput*` types, `DoubleBitBinary`, `TimeAndInterval`, ...) as maps of their [parts](#parts-of-a-payload), by name. (A layout can place the parts itself with `<PAYLOAD:part>`.)
(Optionally, a timestamp could use a CBOR tag, such as tag 1 for epoch time. That's not planned yet.)

### Default event layout

A `JSON` or `CBOR` codec that has no `Item` uses this `Item` and these `Fields`. It has the same members as the default template of the `Template` codec, so a consumer sees the same shape from either (as a map, with typed values):

```json
{
	"Item" :
	{
		"EventType" : "<EVENTTYPE>", "NumericEventType" : "<EVENTTYPE_NUMBER>", "Index" : "<INDEX>", "Description" : "<POINT:Name>",
		"Timestamp" : "<TIMESTAMP>", "DateTime" : "<DATETIME_TEXT>", "Quality" : "<QUALITY>", "NumericQuality" : "<QUALITY_NUMBER>",
		"Payload" : "<PAYLOAD>", "SourcePort" : "<SOURCEPORT>", "SenderName" : "<SENDERNAME>"
	},
	"Fields" :
	[
		{ "$Alias" : "EVENTTYPE_NUMBER", "$Field" : "<EVENTTYPE>", "$As" : "Integer" },
		{ "$Alias" : "DATETIME_TEXT", "$Field" : "<TIMESTAMP>", "$As" : "DateTime" },
		{ "$Alias" : "QUALITY_NUMBER", "$Field" : "<QUALITY>", "$As" : "Integer" }
	]
}
```

`Description` is left out for a point that has no `Name` field. (The 1.12 default CBOR was a positional array of six values. That is not kept: the default is whatever is most consistent with the other codecs.)

### `Protobuf`

Built into libODC. The schema is read when the port starts from a *descriptor set*, which is made once with `protoc` (no code generation, and no `.proto` parsing in the codec; a Lua script can parse `.proto` text, see the `protoc` module in the [Lua README](../LuaWrappers/README.md)):

```sh
protoc --include_imports --descriptor_set_out=telemetry.desc telemetry.proto
```

```json
{
	"Type" : "Protobuf",
	"DescriptorSet" : "schemas/telemetry.desc",
	"Message" : "acme.telemetry.v1.Reading",
	"Item" :
	{
		"point" : { "site" : "<POINT:Site>", "name" : "<POINT:Name>" },
		"time" : { "$Field" : "<TIMESTAMP>", "$As" : "google.protobuf.Timestamp" },
		"quality" : "<QUALITY>",
		"seq" : "<DYN:seq>",
		"value" : { "$Switch" : "<EVENTTYPE>", "$Cases" :
			{
				"Analog" : { "analog_value" : "<PAYLOAD>" },
				"Binary" : { "binary_value" : "<PAYLOAD>" }
			} }
	},
	"Framing" : { "Type" : "ConfluentSchemaRegistry", "SchemaId" : 42, "MessageIndexes" : [0] }
}
```

* The layout is written with the *field names* of the message. Names, nesting, and the types that the placeholders convert to are checked against the descriptor when the config loads, so a mistake is a config error, not a failed message.
* The descriptor gives each field's type, so most placeholders need no `$As`: `<QUALITY>` in an integer field is the bits, `<EVENTTYPE>` in a string field is the name.
* A `oneof` is written by naming the member (here with `$Switch`). A `repeated` field is an array in the layout, or where `<ITEMS>` goes.
* Absent values: an optional field that has no value isn't written. When reading, a field that has *presence* (proto2 `optional`, proto3 `optional`, messages and `oneof` members) can be told from one that isn't there. A proto3 field without `optional` can't (zero and absent are the same), and isn't allowed as an alternative [point identity](#finding-the-point-for-a-message).
* `Framing` is optional, and wraps the bytes in a header. `ConfluentSchemaRegistry` writes the magic byte, a *fixed* schema id and the message indexes. (The id isn't looked up in a registry.) `LengthPrefix` is for streams.
* Descriptor sets can be a file, or built-in (`builtin:sparkplug_b`). Codecs that have the same one share what's read from it.
* A field is written in field number order, whatever the order of the layout, and a field without presence that has its default isn't written (as protoc's own code does). A oneof with more than one member set is an error. Reading takes any order: a repeated number can be packed or not, fields that aren't in the schema are skipped, and the last member of a oneof is the one that's set. A string of a proto3 message has to be valid UTF-8, and nesting is limited to 64 levels.
* Not supported: maps (a layout that has one is an error), groups, extensions, and editions syntax.
  * Make the descriptor set with `protoc --descriptor_set_out=x.desc --include_imports x.proto`: without `--include_imports`, a type that comes from another file is an empty placeholder, not an error.
  * In messages that are read, a map or a group field is skipped, as a field that isn't known is. A singular message that comes more than once is merged, as the wire format says.
  * A declared extension is loaded as an ordinary field (by the reader that the library uses), editions files are read as proto2, and a proto3 `optional` is told from a real `oneof` by the name that protoc gives it (`_name`).

### `Lua`

A script, with `Code` or `File`. See [Lua scripts](#lua-scripts).

```json
{ "Type" : "Lua", "File" : "scripts/DOESchedule.lua" }
```

The script is given the name of the variant that the port asks for. If it handles variants, the definition lists them, so a port can check them like any codec's (the script isn't run to find out): `{ "Type" : "Lua", "File" : "scripts/spb.lua", "Variants" : ["birth", "data", "death"] }`.

### `Literal`

A fixed value, for keys: `{ "Type" : "Literal", "Value" : "mykey" }`. It never identifies a point.

### Other types

Other codec types (Avro, ...) can be registered by a library. Their members are theirs to say.

## Date and time

A time (`<TIMESTAMP>` or `<NOW>`) is written as text with the `DateTime` conversion, whose options are the same as `DateTimeOptions` in the rest of opendatacon (see [Datetime helpers](../../README.md#datetime-helpers)). The port's or codec's `DateTimeOptions` are the defaults:

```json
{ "DateTimeOptions" : { "Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ" } }
```

* **Chrono patterns only.** The legacy `DateTimeFormat`/`DateTimeIsUTC` and its `%e` (milliseconds) are not used in the new codecs. (Other ports keep theirs.)
* **`%S` and `%T` carry the milliseconds**: `%Y-%m-%dT%H:%M:%SZ` gives `2023-11-14T22:13:20.123Z`. Use `%OS` to *write* whole seconds. Don't use `%OS` to read: whether it can be read depends on the C++ standard library (it works with libstdc++ and not with libc++), whereas `%S` reads a time with no fraction everywhere.
* **Anything can follow the seconds**, including a literal `Z`, in both directions: the same pattern writes and reads. When reading, the fraction can be missing (`...20Z`) or have up to nine digits (`...20.123456Z`), truncated to milliseconds (not rounded).
* **`%e` is the day of the month**, as in every chrono pattern. A pattern that has `%e` straight after a seconds directive and a `.` (like `%S.%e`) is almost certainly a legacy pattern, so it's rejected when the config loads, with a message that says what to use.
* **Defaults:** with no `DateTimeOptions`, RFC 3339 in UTC (`2023-11-14T22:13:20.123+00:00`), when reading as well as when writing. This is a change: the default template used to write local time as `2023-11-14 22:13:20.123`.

A codec can have its own `DateTimeOptions`, and a field gives its own as options of the conversion: `{"$Field" : "<TIMESTAMP>", "$As" : "DateTime", "Zone" : "local"}`. Options it doesn't give come from the codec, then the port.

Reading more than three fractional digits is supported in the shared datetime parser (`ParseDate()` parses with nanosecond precision and truncates), for every caller of the chrono style, not just translation.

## Conversions

A value goes into a field of a type, and may need to change to fit. That's one rule for all codecs.

**The conversion is chosen** by, in order: the field's `$As`, the codec's [`Fields`](#fields), and the default for the value's type and the field's type. The field's type is the descriptor's in `Protobuf`, text in `Template`, and the value's own in `JSON` and `CBOR`.

```mermaid
flowchart LR
  subgraph Source
    E["the event: PAYLOAD, PAYLOAD:part,<br/>QUALITY:flag, TIMESTAMP, ..."]
    P["the point or the codec: POINT:x, PARAM:x<br/>(converted once, at load)"]
    D["the port, per message: DYN:x, NOW"]
  end
  E & P & D --> C{"which conversion?<br/>1. the field's $As<br/>2. the codec's Fields<br/>3. the default for the types"}
  C --> T["to the field's type<br/>Protobuf: the descriptor's<br/>JSON, CBOR: the value's own<br/>Template: text"]
  T --> M([message])
```

Reading runs the same way back: the field's value in the message is converted back to the event's, by the same conversion.

### Default conversions

| From | To | |
|---|---|---|
| number | a number, of another size | Out of range is handled by `OnRangeError`. `NaN` and infinity too, unless the target can have them. |
| number, boolean | text | As `1`/`0`, or `true`/`false`, by the target. |
| text | number, boolean | Parsed. A failure is an error for the message. |
| boolean | number | `1` or `0` |
| event type, control code, command status, connect state | text | The name (`Binary`, `LATCH_ON`, `SUCCESS`, `CONNECTED`). The default in `JSON` and `CBOR`. |
| event type, control code, command status, connect state | number | The number (`1`, `7`, `0`, ...) |
| quality flags | text | The names of the flags, as in 1.12. The default in `JSON` and `CBOR`. |
| quality flags | number | The bits |
| octet string | text | By `OctetStringFormat` |
| a payload with [parts](#parts-of-a-payload) | text | As in 1.12 (`\|LATCH_ON\|Count 1\|ON 100ms\|OFF 100ms\|`) |
| a payload with parts | a map | A map of its parts by name (`{"Code" : "LATCH_ON", "Count" : 1, ...}`), each converted by its default. The default in `JSON` and `CBOR`. |
| time (`<TIMESTAMP>`, `<NOW>`) | number | Milliseconds since the Unix epoch. The default in `JSON` and `CBOR`. |
| time | `google.protobuf.Timestamp` | The seconds and nanoseconds |
| `<POINT:name>`, `<PARAM:name>` | the field's type | Converted once, when the codec is made, so a bad value stops the config loading. |

`OnRangeError` is a codec option (and can be set on a field, as `$OnRangeError`): `Error` drops the event with an error, `Clamp` uses the nearest value that fits, `Default` uses the field's default. It applies to any conversion that can fail (a value out of range, one that isn't in a `Map`, text that doesn't parse). Anything but `Error` logs a warning each time it happens. (There's no rate limiting: if it's too noisy, the log filters can drop it.)

### Named conversions

`$As` (or a `Fields` entry) names a conversion, and its options are the other members of the field. The built-in ones:

| Conversion | Options | |
|---|---|---|
| `Number`, `Integer`, `Boolean`, `Text`, `Bytes`, `Float32`, `Float64` | | To that type, by the defaults above |
| `Int32Bits` | | An unsigned number as the bits of a signed 32 bit value (Sparkplug's int8/16/32) |
| `DateTime` | `Zone`, `Format`, ... | A time as text. See [date and time](#date-and-time). |
| `google.protobuf.Timestamp`, ... | | The protobuf well-known types |
| `Scale` | `Factor` | Multiplies when writing, divides when reading |
| `Map` | `Map`, `MapRead` | A table of values. See [`Map`](#map). |

A library can add conversions, for an encoding that the built-in ones can't describe (a packed opcode, for example). Conversions are global, like codec types: one that a library adds can be used by any port's codecs (the MQTT and Kafka ports can share one for a control schema), and its library is loaded when a config first names it. A name that's already taken is an error when the second library loads, so names that aren't built in should have a prefix (`Acme.Opcode`). Every conversion's options and types are checked when the config is loaded.

A number that's written as text (in a template, or a `Text` conversion) is the shortest text that reads back as the same number, whatever the locale: `230.5`, not 1.12's `230.500000` (the same as the payload text anywhere else), and a very small or large value is in exponent form (`1e-07`). Reading text as a number is also the same in any locale (the decimal point is always `.`). Fixed decimal places and other number formatting aren't there yet.

### `Map`

`Map` is a table from the event's values to the message's, for a schema that has its own words or numbers:

```json
{ "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "LATCH_ON" : "CLOSE", "PULSE_ON" : "CLOSE", "LATCH_OFF" : "OPEN" } }
```

It's used both ways. When reading, the table is turned around. If several entries have the same value (here `"CLOSE"`), which one is read back has to be said:

* `MapRead` gives the table for reading: `"MapRead" : { "CLOSE" : "LATCH_ON" }`.
* Or write the table as a list of `[from, to]` pairs, where the first one that has the message's value is read, and for writing the first of a repeated `from` counts:
  `"Map" : [ ["LATCH_ON", "CLOSE"], ["PULSE_ON", "CLOSE"], ["LATCH_OFF", "OPEN"] ]` reads `"CLOSE"` as `LATCH_ON`. The members of an object aren't kept in order, so
  a `Map` object with repeated values and no `MapRead` is a config error.

The keys of a table are text: `"true"` matches a boolean `true`, and `"1"` an integer `1`. A value that isn't in the table is handled by `OnRangeError`.

### Parts of a payload

The composite event payloads have parts, and `<PAYLOAD:part>` is one of them. A layout can then put each part where a schema wants it, and convert it on its own.

| Event type | Payload | Parts |
|---|---|---|
| `ControlRelayOutputBlock` | a control | `Code` (`PULSE_ON`, `PULSE_OFF`, `LATCH_ON`, `LATCH_OFF`, `CLOSE_PULSE_ON`, `TRIP_PULSE_ON`, `NUL`), `Count`, `OnTimeMs`, `OffTimeMs`, `Status` |
| `AnalogOutputInt16`, `AnalogOutputInt32`, `AnalogOutputFloat32`, `AnalogOutputDouble64` | a value and a status | `Value`, `Status` |
| `DoubleBitBinary` | two booleans | `First`, `Second` |
| `TimeAndInterval` | a time, an interval and its units | `Time`, `Interval`, `Units` |
| `SecurityStat` | an id and a value | `Id`, `Value` |
| `TimeSync` | a time and the system clock's offset | `Time`, `SysOffset` |

The other payloads have no parts: a boolean (`Binary`, `BinaryOutputStatus`), a number (`Analog`, `AnalogOutputStatus`, `Counter`, `FrozenCounter`), a command status (`BinaryCommandEvent`, `AnalogCommandEvent`), bytes (`OctetString`), quality flags (the `...Quality` types, which also have [flags](#quality-flags)) and a connect state (`ConnectState`). The `File...` and `Reserved...` types can't be translated.

A part that the point's event type doesn't have is a config error when *writing* (checked for each point that uses the codec, when the config is loaded): put it in a `$Switch` on `<EVENTTYPE>`. When *reading*, a member for such a part is ignored for that point, so one layout can read several event types.

When a message is read, the fields that set parts make the payload. A part that the message doesn't set comes from, in order:

1. the field's `$IfAbsent` default, if it has one,
2. the point's extra field of the same name (`"OnTimeMs" : 500`),
3. the codec's parameter of the same name,
4. the type's own default (a `Count` of 1, 100ms on and off times, a `Status` of `SUCCESS`).

For a control event, the event type comes from the point.

A `Status` can be written and read like any other part. Answering a control is a port's job, not a codec's: a port answers it itself, or replies with `BinaryOutputStatus` and `AnalogOutputStatus` events.

### Quality flags

`<QUALITY:flag>` is one quality flag as a boolean: `<QUALITY:ONLINE>`, `<QUALITY:COMM_LOST>`, and so on, for a schema that has a member for each, or a single "good" flag.

When a message is read, the quality starts as it is for a new event (`ONLINE`), and only the flags that the message has change it. A schema that has one status for the quality (like `Good`, `Bad` and `Uncertain`) needs a conversion of the whole `<QUALITY>`, which a port can add.

### Example: controls

A schema with a single boolean for a control, like a Sparkplug command metric:

```json
"Item" : { "alias" : "<POINT:Alias>",
	"boolean_value" : { "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "LATCH_ON" : true, "LATCH_OFF" : false } } }
```

A schema with the operation and a duration in seconds:

```json
"Item" : { "id" : "<POINT:Name>",
	"op" : { "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "PULSE_ON" : "PULSE", "LATCH_ON" : "ON", "LATCH_OFF" : "OFF" } },
	"duration_s" : { "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 } }
```

A point that should pulse when the boolean schema says `true` gives the code with `MapRead`, and its pulse time as a point field (`"OnTimeMs" : 500`):

```json
"boolean_value" : { "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "PULSE_ON" : true, "LATCH_OFF" : false },
	"MapRead" : { "true" : "PULSE_ON", "false" : "LATCH_OFF" } }
```

## Finding the point for a message

For a consumer, a message has to be matched to a point. As in 1.12, the key's hint wins, then what the payload says (`<EVENTTYPE>`, `<INDEX>`), then the point found from `<POINT:>` fields.

What's new is that the fields can be **alternatives**, in priority order:

```json
{ "PointIdentities" : [ ["Alias"], ["Name"] ] }
```

The first list of fields that the message has *all* of is used to find the point. A message that has an alias is found by it, and one that only has a name by that. With no `PointIdentities`, there is one list for each layout (the base, then each variant), made of the `<POINT:>` fields it uses; a field that only picks a `$Switch` case isn't part of it. The engine logs the lists at debug level. The point's source is part of it, as in 1.12 (with `PointTranslationSource` `SourcePort`).

```mermaid
flowchart TD
  M([key and message payload]) --> K["key codec reads the key:<br/>a hint (event type, index, point fields)"]
  M --> PC["payload codec reads the payload,<br/>by its layout"]
  K & PC --> ID{"find the point:<br/>1. the key's hint<br/>2. the payload's EVENTTYPE, INDEX<br/>3. the first PointIdentities list it has all of"}
  ID -- "not found" --> X(["dropped, with a warning"])
  ID -- "found" --> B["build the event (one per item):<br/>event type from the point,<br/>values from the message"]
  B --> F["fill in what the message doesn't have:<br/>parts: $IfAbsent, point field, parameter, the type's default<br/>quality: ONLINE, changed by the flags it has<br/>timestamp: the envelope's NOW, or the time of reading"]
  F --> E(["events, and the envelope's DYN values, to the port"])
```


## Keys

A key is made by a codec of any type, with the same layouts and fields as a payload (the key is the "message" it makes). Keys can use `Variants` as well, for a key that changes with the kind of message (an MQTT topic).

The rules are as they are now: a key made for each event can't be allowed unless `KeyClashDetection` is `DYNAMIC` — so `<TIMESTAMP>`, `<PAYLOAD>`, `<QUALITY>` (and their parts), `<DYN:>`, `<NOW>`, `<UUID>`, aliases of any of them (and `<SENDERNAME>`/`<SOURCEPORT>` unless they are what `PointTranslationSource` uses) are errors in a key. A key that's a `Literal` never identifies a point.

A `<DYN:>` value makes a key non-static, so a key that uses one needs `KeyClashDetection` `DYNAMIC`. For something that is the same for every message but is given at run time (a Sparkplug group and node, a site id), use a [parameter](#parameters): `<PARAM:name>` is static, so it is allowed in a key.

## Lua scripts

The functions that a script defines are named after the methods of the C++ interfaces (`ISerialiser` and `IDeserialiser`, see [the asynchronous interface](#for-port-authors-the-asynchronous-interface)), and mirror them. **This is a change from 1.12**, where a script defined `serialise(event, sender, extra)`, `deserialise(payload, key, hint)` and `key(event, sender, extra)` and returned their results. The functions don't return results now: a script gives them to the output, with `odc.emit_message` and `odc.emit_events`, now or later.

| Function | What it's for |
|---|---|
| `serialise(context [, done])` | An event to messages. `context` is `{ event, sender, point_fields, dynamic, variant }` (`point_fields` are the point's `<POINT:>` values, `dynamic` the port's `<DYN:>` values). |
| `serialise_batch(items, envelope, variant [, done])` | Events to one message. `items` is a list of contexts and `envelope` the port's values for it. Optional: a script that has only `serialise()` is given the events of a batch one at a time, with the envelope as their `dynamic`. |
| `serialise_key(context)` | The key of a point (a key codec). It returns a string, now: it can't be held back. |
| `deserialise(payload, key, variant [, done])` | A message to events. `key` is `{ bytes, hint }`: the message's key (a string, or absent) and, if the key says which point it is, `hint = { EventType, Index, SourcePort }`. |
| `flush()` | Optional. Called when the port is disabled or stopped, or when a port asks. A script emits what it holds back, or abandons what it's waiting for. |

What a script gives to the output, any time, from any function or timer:

* `odc.emit_message{ payload = , key = , variant = }`. Called from inside `serialise()` or `serialise_batch()`, the message is for the event that is being serialised (it goes where that event's point goes). Otherwise it goes to the default channel, with the `key` that the call gives (or the key codec's, if that's static).
* `odc.emit_events{ envelope = { name = value, ... }, items = { { event = , dynamic = { ... }, on_status = function(status) end }, ... } }`. `envelope` and `dynamic` are the `<DYN:>` values of the message and of each event. A message that has no events, only an envelope, is `items = {}`. `on_status` is called with the status (an `odc.CommandStatus`) when the event has been published, by a port that publishes the events (the KafkaConsumer does; through the C API a `C_StatusCallback` for each event, and a status callback for each event in a LuaPort's `Deserialised()`), so that a script can wait for the result of a command. An event that is not valid is an error for that call.

*Done.* A function that takes the `done` argument is the one that says when the input has been dealt with: `done(true)` or `done(false)` (`done()` is true), now or later, once. It is how a script waits for something before it's finished with a message: a Kafka record isn't finished (and `MaxRecordsInFlight` counts it) until then. A function that doesn't take it is done when it returns, and an error is `done(false)`. An error or a `done(false)` is a failed input. What a script never calls `done` for stays in flight: `Drain` doesn't wait for it (that's what `flush()` is for).

*Both directions.* A script that defines `deserialise` and `serialise` (or `serialise_batch`) is one codec that does both, with one Lua state. A codec like that, used by a KafkaConsumer, is given the events that the port is given (a DNP3 master's responses to the commands, say), as well as the messages: `serialise()` gets them. Anything it emits as a message is dropped by the KafkaConsumer, because it doesn't produce; with the C API or a LuaPort it goes to `odc_port_serialised()` or `Serialised()`, on the default channel. (An event whose point has a serialiser of its own goes to that, not to the codec.) A codec that only deserialises isn't given events, and the consumer says it doesn't support them.

*Timers and the strand.* A script runs on its own strand (like the other Lua objects), not under a lock, so it can use timers, and calls are in order. A **key** script is the exception: its `serialise_key()` is called now, from whatever thread needs the key, under a lock, so it has no `odc.msTimerCallback` or `odc.msCoroutineLoop` (they would call back on the strand). A message or events that a script emits later aren't tied to the input that caused them.

*Keys for messages from a script.* If a script emits a message without a key, the key codec is used only if its key can't depend on the message (it's [static](#fields-and-placeholders)); otherwise that's an error, logged for each message.

*Converting a 1.12 script:*

```lua
-- 1.12
function serialise(event, sender, extra) return "idx=" .. event.Index end
function deserialise(payload, key, hint) return { EventType = odc.EventType.Analog, Index = 1, Payload = tonumber(payload) } end
function key(event, sender, extra) return "k" .. event.Index end

-- now
function serialise(context) odc.emit_message{ payload = "idx=" .. context.event.Index } end
function deserialise(payload, key) odc.emit_events{ items = { { event = { EventType = odc.EventType.Analog, Index = 1, Payload = tonumber(payload) } } } } end
function serialise_key(context) return "k" .. context.event.Index end
```

## For port authors: the asynchronous interface

Serialisers and deserialisers (the C++ `ISerialiser` and `IDeserialiser`) have an **output**, set when they're created. A port gives them input and they send results to the output whenever they're ready, any number of times:

```mermaid
sequenceDiagram
  participant Port
  participant T as Serialiser or deserialiser
  participant O as Output
  Port->>T: SetOutput(results, errors)
  Port->>T: Feed(event or message)
  T-->>O: 0..n results, now or later
  Port->>T: Feed(...)
  Port->>T: Flush()
  T-->>O: anything held back
  Port->>T: shut down
  Note over T,O: the output is never called after this
```


```cpp
serialiser->SetOutput(on_messages, on_error);
serialiser->Feed(context);               // 0..n messages now or later
serialiser->FeedBatch(items, envelope_values, "birth");
serialiser->Flush();                     // send anything held back

deserialiser->SetOutput(on_events, on_error);
deserialiser->Feed(payload, key_context);
```

* `Feed` is a post: it returns at once, and the output is called later, from another thread. A codec that doesn't hold state (every type here except `Lua`) runs its inputs on a strand of its own, so its outputs are in the order of its inputs; with `"PublishSequenceGuarantee" : false` (a port or a codec option) they run in parallel on the io pool, and the order isn't kept. A stateful codec (`Lua`) always keeps the order, and ignores the option.
* An input is copied when it's fed: the caller's buffer is only good for the call.
* `Drain(done)` (on a translator and on the engine) flushes, and calls `done` once everything fed has been processed and its outputs called. A port uses it when it stops: stop the input first, then drain, then destroy the engine. `done` is called when nothing is pending, so input that keeps arriving can postpone it indefinitely.
* Inputs are owned by the translator once given (they may be used later on another thread).
* An output is never called after the translator has been shut down.
* The order of the messages from one translator is kept. Between translators it isn't: two points with different codecs can have their messages in a different order from the events.
* A consumer commits a record's offset once it has been fed to the translator (the port sets `enable.auto.commit` to `false` itself, so the client doesn't commit offsets as well), as the translator owns it from then on (a clean stop drains them). Back-pressure is the number of fed records that aren't finished: `MaxRecordsInFlight`.

The `TranslationEngine` has the same shape, and adds the channel and key to a message. Its `Feed()` and `FeedPayload()` are `odc.Serialise()` and `odc.Deserialise()` in a LuaPort and `translation_serialise` and `translation_deserialise` in the C API, which don't have the class to say what is fed. The port owns the engine (`PortTranslation`, which the KafkaPorts, `C_Port` and `LuaPort` all use): its outputs go to the port's `Serialised()` and `Deserialised()` (Lua), `odc_port_serialised()` and `odc_port_deserialised()` (C), on the port's strand. There are no blocking wrappers.

The interfaces are sketched in [Plan.md](Plan.md#interface-sketch-draft-v3--async-output-model).

## Example: Sparkplug B

Sparkplug B is protobuf with a session on top (birth and death messages, sequence numbers). The *session* is the job of the port: it would be a mode of a generic MQTT port. The payloads and topics are the job of codecs. Here is how the built-in `builtin:sparkplug_b` codec is written in this format, so that it can be copied and changed (the topics are `builtin:sparkplug_b-topic`, which needs the parameters `Group` and `Node`):

```json
{
	"Codecs" :
	{
		"spb" :
		{
			"Type" : "Protobuf",
			"DescriptorSet" : "builtin:sparkplug_b",
			"Message" : "org.eclipse.tahu.protobuf.Payload",
			"Envelope" : { "timestamp" : "<NOW>", "seq" : "<DYN:seq>", "metrics" : "<ITEMS>" },
			"Fragments" :
			{
				"value" : { "$Switch" : "<POINT:DataType>", "$Cases" :
					{
						"Int32"   : { "int_value"     : { "$Field" : "<PAYLOAD>", "$As" : "Int32Bits" } },
						"Float"   : { "float_value"   : "<PAYLOAD>" },
						"Double"  : { "double_value"  : "<PAYLOAD>" },
						"Boolean" : { "boolean_value" : "<PAYLOAD>" },
						"String"  : { "string_value"  : "<PAYLOAD>" }
					} },
				"quality" : { "keys" : ["Quality"], "values" : [ { "type" : 3, "int_value" : "<QUALITY>" } ] }
			},
			"Variants" :
			{
				"birth" : { "Item" : { "name" : "<POINT:Name>", "alias" : "<POINT:Alias>", "datatype" : "<POINT:DataTypeId>",
					"timestamp" : "<TIMESTAMP>", "properties" : { "$Ref" : "quality" }, "value" : { "$Ref" : "value" } } },
				"data"  : { "Item" : { "alias" : "<POINT:Alias>", "timestamp" : "<TIMESTAMP>",
					"properties" : { "$Ref" : "quality" }, "value" : { "$Ref" : "value" } } },
				"death" : { "Envelope" : { "timestamp" : "<NOW>", "metrics" : [ { "name" : "bdSeq", "datatype" : 4, "long_value" : "<DYN:bdSeq>" } ] } }
			},
			"PointIdentities" : [ ["Alias"], ["Name"] ]
		},
		"spb-topic" :
		{
			"Type" : "Template",
			"RequiredParams" : ["Group", "Node"],
			"Variants" :
			{
				"birth" : { "Template" : "spBv1.0/<PARAM:Group>/DBIRTH/<PARAM:Node>/<POINT:Device>" },
				"data"  : { "Template" : "spBv1.0/<PARAM:Group>/DDATA/<PARAM:Node>/<POINT:Device>" }
			}
		}
	},
	"DefaultPayloadCodec" : "spb",
	"DefaultKeyCodec" : { "Codec" : "spb-topic", "Params" : { "Group" : "Plant1", "Node" : "odc-01" } },
	"PointTranslationMap" : { "Analog" : [ { "Index" : 0, "Device" : "RTU7", "Name" : "Pump/Speed", "Alias" : "10", "DataType" : "Double", "DataTypeId" : "10" } ] }
}
```

The built-in preset hides everything but the points: a user only gives the `Name`, an optional `Alias` and the `DataType` of each one. A note on this example: the topic is a key here. The group and node are parameters (they're the same for every message, so they're static and a key can use them), and the device is a field of the point. A port is also free to build Sparkplug topics itself and use codecs for the message payloads only (D18 in [Plan.md](Plan.md)).

The built-in codecs also have what the *node* says, as variants, so that a port needs nothing of its own for the messages: `nbirth` (NBIRTH, with `<DYN:seq>` and `<DYN:bdSeq>`), `death` (NDEATH, with `<DYN:bdSeq>`: what the will is) and `ncmd` (an NCMD asking for a rebirth: `<DYN:rebirth>` true). The topic codec has the same variants (`.../NBIRTH|NDEATH|NCMD/<node>`). They have no items, so they're made from the event of *any* point (it's ignored), and they're read with the variant (the topic says which it is): a message that has only an envelope has no events, only its `<DYN:>` values, which a port gets with `EventsOut::Envelope`. The test `Code/tests/Integration_tests/SparkplugTests.cpp` runs a node and a host, as two Lua ports that have translation config, over TCP to a stand-in for the broker, through the whole life cycle (see the scripts in `SparkplugLua`): the sessions of an MQTT port's Sparkplug mode, minus MQTT.

## Complete examples

Two examples that use most of the features together: a producer that writes telemetry and controls, and a consumer that reads controls from another system's schema.

### A producer: telemetry and controls

A site's producer port sends telemetry as JSON, and controls in a compact CBOR form. The codecs are in a file that every site's port inherits, so a port only gives its own parameter and points.

`site_codecs.conf`, shared:

```json
{
	"DateTimeOptions" : { "Zone" : "UTC", "Format" : "%FT%TZ" },
	"Codecs" :
	{
		"telemetry" :
		{
			"Type" : "JSON",
			"RequiredParams" : ["Site"],
			"Envelope" :
			{
				"Site" : "<PARAM:Site>",
				"MessageId" : "<UUID>",
				"Sent" : { "$Field" : "<NOW>", "$As" : "DateTime" },
				"Count" : "<ITEMCOUNT>",
				"Points" : "<ITEMS>"
			},
			"Item" :
			{
				"Id" : "<POINT:Device>.<POINT:Name>",
				"Type" : "<EVENTTYPE>",
				"TypeId" : "<EVENTTYPE_ID>",
				"Time" : "<TIMESTAMP>",
				"EpochMs" : "<EPOCH_MS>",
				"Online" : "<QUALITY:ONLINE>",
				"Quality" : { "$Field" : "<QUALITY>", "$As" : "Integer" },
				"Unit" : { "$Field" : "<POINT:Unit>", "$IfAbsent" : "Null" },
				"Value" : { "$Ref" : "value" }
			},
			"Fragments" :
			{
				"value" : { "$Switch" : "<EVENTTYPE>", "$Cases" :
					{
						"Binary" : { "$Field" : "<PAYLOAD>", "$As" : "Number" },
						"AnalogOutputDouble64" : { "Setpoint" : "<PAYLOAD:Value>", "Status" : "<PAYLOAD:Status>" }
					},
					"$Default" : "<PAYLOAD>" }
			},
			"Fields" :
			[
				{ "$Field" : "<TIMESTAMP>", "$As" : "DateTime" },
				{ "$Alias" : "EPOCH_MS", "$Field" : "<TIMESTAMP>", "$As" : "Integer" },
				{ "$Alias" : "EVENTTYPE_ID", "$Field" : "<EVENTTYPE>", "$As" : "Integer" }
			]
		},
		"controls" :
		{
			"Type" : "CBOR",
			"OnRangeError" : "Error",
			"Item" :
			[
				"<POINT:Device>",
				"<POINT:Name>",
				{ "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "LATCH_ON" : "CLOSE", "LATCH_OFF" : "OPEN", "PULSE_ON" : "PULSE" } },
				{ "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 },
				"<TIMESTAMP>"
			]
		},
		"point-key" :
		{
			"Type" : "Template",
			"Template" : "<PARAM:Site>/<POINT:Device>/<POINT:Name>",
			"RequiredParams" : ["Site"]
		}
	}
}
```

The port, in the main config:

```json
{
	"Name" : "SITE1-Producer",
	"Type" : "KafkaProducer",
	"Library" : "KafkaPort",
	"ConfFilename" : "",
	"ConfOverrides" :
	{
		"Inherits" : ["site_codecs.conf"],
		"NativeKafkaProperties" : { "bootstrap.servers" : "127.0.0.1:9092" },
		"DefaultTopic" : "site-telemetry",
		"DefaultPayloadCodec" : { "Codec" : "telemetry", "Params" : { "Site" : "SITE1" } },
		"DefaultKeyCodec" : { "Codec" : "point-key", "Params" : { "Site" : "SITE1" } },
		"PointTranslationMap" :
		{
			"Binary" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "BreakerClosed" } ],
			"Analog" :
			[
				{ "Index" : 0, "Device" : "RTU1", "Name" : "Voltage", "Unit" : "kV" },
				{ "Index" : 1, "Device" : "RTU1", "Name" : "Frequency" }
			],
			"AnalogOutputDouble64" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "PowerLimit", "Unit" : "MW" } ],
			"ControlRelayOutputBlock" :
			[
				{ "Index" : 0, "Device" : "RTU1", "Name" : "Breaker", "Topic" : "site-controls", "PayloadCodec" : "controls" }
			]
		}
	}
}
```

What the parts do:

* **Layers.** `Inherits` in `ConfOverrides` brings in the shared codecs. Another site's port is the same with another `Site` and its own points.
* **Parameters.** `<PARAM:Site>` is fixed when the codecs are made. It's static, so the key can use it.
* **`Fields`.** Every `<TIMESTAMP>` in `telemetry` is a date. `<EPOCH_MS>` and `<EVENTTYPE_ID>` are aliases, so the same values can be written another way too.
* **Inline `$As`.** `Quality` is the bits, as a number. `$As` overrides the default (the names of the flags) for just that member.
* **A part of the quality.** `<QUALITY:ONLINE>` is one flag, as a boolean.
* **Absent values.** A point without a `Unit` gets `null`, because of `$IfAbsent`. Without it, the member would be left out.
* **`$Switch` in a fragment.** The value's shape depends on the event type. The cases are matched to `<EVENTTYPE>` as names, because `Fields` doesn't convert `<EVENTTYPE>` itself (only its alias). `$Default` covers the other types.
* **Parts of a payload.** A setpoint is written as its `Value` and `Status`.
* **A compact layout.** `controls` has no envelope, and its `Item` is an array, so each control is its own small CBOR message.
* **Conversions.** In `controls`, the code is mapped to the words of the schema, and the pulse time is scaled to seconds. A code that isn't in the map (a `TRIP_PULSE_ON`) is an error, because of `OnRangeError`: the control isn't sent. `<TIMESTAMP>` is milliseconds here, the default, because `Fields` belongs to `telemetry`.
* **Per point.** The breaker's control uses `controls`, and its own topic.

For an analog event (`Voltage`, `11.02`, online, at `2026-12-08T01:02:03.456Z`), the key is `SITE1/RTU1/Voltage` and the message is (spaced out here, and with the members in the order of the layout: in the message they're in alphabetical order, as JSON objects aren't ordered):

```json
{
	"Site" : "SITE1", "MessageId" : "0b7e6c1a-…", "Sent" : "2026-12-08T01:02:03.471Z", "Count" : 1,
	"Points" :
	[
		{ "Id" : "RTU1.Voltage", "Type" : "Analog", "TypeId" : 3, "Time" : "2026-12-08T01:02:03.456Z", "EpochMs" : 1796691723456,
		  "Online" : true, "Quality" : 1, "Unit" : "kV", "Value" : 11.02 }
	]
}
```

The items for the other points:

| Event | Item (only the members that differ) |
|---|---|
| `Frequency`, `50.01` | `"Id" : "RTU1.Frequency"`, `"Unit" : null`, `"Value" : 50.01` |
| `BreakerClosed`, `true` | `"Type" : "Binary"`, `"TypeId" : 1`, `"Unit" : null`, `"Value" : 1` |
| `PowerLimit`, `5.5` (status `SUCCESS`) | `"Type" : "AnalogOutputDouble64"`, `"TypeId" : 20`, `"Unit" : "MW"`, `"Value" : { "Setpoint" : 5.5, "Status" : "SUCCESS" }` |

A `PULSE_ON` control for `Breaker`, with an on time of 1000ms, goes to `site-controls` with the key `SITE1/RTU1/Breaker`. The message is this CBOR (in CBOR's diagnostic notation):

```
["RTU1", "Breaker", "PULSE", 1.0, 1796691723456]   (1.0 is a single precision float, 5 bytes)
```

### A consumer: controls from another system

A consumer port reads commands that another system writes in its own JSON schema. Some of its messages name a device and a point, and some have a tag instead:

```json
{ "device" : "RTU1", "point" : "Breaker", "command" : "PULSE" }
{ "tag" : "BRK-01", "command" : "CLOSE", "seconds" : 2 }
{ "device" : "RTU1", "point" : "PowerLimit", "setpoint" : 5.5 }
```

```json
{
	"Name" : "SITE1-Commands",
	"Type" : "KafkaConsumer",
	"Library" : "KafkaPort",
	"ConfFilename" : "",
	"ConfOverrides" :
	{
		"NativeKafkaProperties" : { "bootstrap.servers" : "127.0.0.1:9092", "group.id" : "site1-commands" },
		"DefaultTopic" : "external-commands",
		"Codecs" :
		{
			"commands" :
			{
				"Type" : "JSON",
				"Item" :
				{
					"tag" : "<POINT:Tag>",
					"device" : "<POINT:Device>",
					"point" : "<POINT:Name>",
					"command" : { "$Ref" : "command" },
					"seconds" : { "$Field" : "<PAYLOAD:OnTimeMs>", "$As" : "Scale", "Factor" : 0.001 },
					"setpoint" : "<PAYLOAD:Value>"
				},
				"Fragments" :
				{
					"command" :
					{
						"$Field" : "<PAYLOAD:Code>", "$As" : "Map",
						"Map" : { "LATCH_ON" : "CLOSE", "CLOSE_PULSE_ON" : "CLOSE", "LATCH_OFF" : "OPEN", "PULSE_ON" : "PULSE", "TRIP_PULSE_ON" : "TRIP" },
						"MapRead" : { "CLOSE" : "LATCH_ON", "OPEN" : "LATCH_OFF", "PULSE" : "PULSE_ON", "TRIP" : "TRIP_PULSE_ON" }
					}
				},
				"PointIdentities" : [ ["Tag"], ["Device", "Name"] ]
			}
		},
		"DefaultPayloadCodec" : "commands",
		"PointTranslationMap" :
		{
			"ControlRelayOutputBlock" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "Breaker", "Tag" : "BRK-01", "OnTimeMs" : 1000 } ],
			"AnalogOutputDouble64" : [ { "Index" : 0, "Device" : "RTU1", "Name" : "PowerLimit", "Tag" : "PL-01" } ]
		}
	}
}
```

How each message is read:

| Message | Point (found by) | Event |
|---|---|---|
| `{"device":"RTU1","point":"Breaker","command":"PULSE"}` | `Breaker` (no `tag`, so `Device` and `Name`) | `ControlRelayOutputBlock` 0: `PULSE_ON`, `Count` 1, `OnTimeMs` 1000 (the point's field), `OffTimeMs` 100 (the type's default), `Status` `SUCCESS` |
| `{"tag":"BRK-01","command":"CLOSE","seconds":2}` | `Breaker` (`Tag`) | `ControlRelayOutputBlock` 0: `LATCH_ON` (`MapRead` for `"CLOSE"`), `OnTimeMs` 2000 (from the message) |
| `{"device":"RTU1","point":"PowerLimit","setpoint":5.5}` | `PowerLimit` | `AnalogOutputDouble64` 0: `Value` 5.5, `Status` `SUCCESS` |
| `{"device":"RTU1","point":"Breaker","command":"TOGGLE"}` | `Breaker` | none: `"TOGGLE"` isn't in the map, so it's an error (`OnRangeError` is `Error` by default) |
| `{"device":"RTU9","point":"Breaker","command":"OPEN"}` | none | none: dropped, with a warning |

Every event is `ONLINE`, and has the time it was read, because the messages have no quality or time.

What the parts do:

* **Point identities.** The first list that the message has all of finds the point: a tag if there is one, otherwise the device and the name.
* **One layout for two event types.** `seconds` is a part of a control and `setpoint` of a setpoint. When reading, a member for a part that the point's event type doesn't have is ignored for that point (see [parts of a payload](#parts-of-a-payload)).
* **Defaults for parts.** A part the message doesn't have comes from the point's field of the same name (`OnTimeMs`), then a parameter, then the type's default.
* **`Map` both ways.** `"CLOSE"` reads as `LATCH_ON`, as `MapRead` says (the table has two keys for it, so without `MapRead` that's an error). If this consumer also wrote commands, `CLOSE_PULSE_ON` would be written as `"CLOSE"` too.
* **`$Ref`** puts a fragment in place.

## The point translation map (PTM)

`PointTranslationMap` is an object with a member for each event type (`Binary`, `Analog`, `Counter`, `OctetString`, `ControlRelayOutputBlock`, ... as in the rest of opendatacon),
each an array of entries. An unknown event type, or a member that isn't an array, is logged as an error and ignored.

An entry says which point or points it is for, and then gives them settings:

```json
{
	"PointTranslationMap" :
	{
		"Binary" : [ {"Index" : 10, "Topic" : "switches", "Site" : "S1"} ],
		"Analog" :
		[
			{"Index" : 0, "PayloadCodec" : "values"},
			{"Range" : {"Start" : 100, "Stop" : 200, "Increment" : 10}, "Site" : "S1"},
			{"Index" : 0, "Source" : "ES00000001", "Id" : "ES00000001.BatterySetPoint"}
		]
	}
}
```

| Member | Meaning |
|---|---|
| `Index` | The point index. |
| `Range` | `{"Start", "Stop"}` and optionally `"Increment"` (default 1): a set of indexes, including `Stop`. Use *either* `Index` or `Range`. An entry with neither is logged as an error and skipped. |
| `Source` | The point's source, for when `PointTranslationSource` isn't `None`. Without it the source is empty. |
| Settings below | See [per-point settings](#per-point-settings). |
| Anything else | An *extra field*: a name and a string value (other value types are converted to a string). Available to templates and scripts as `<POINT:name>`. |

An entry applies to all the points it names, so a `Range` is a quick way to give a lot of points the same fields.
Later entries for a point update the earlier ones' members, one member at a time: they don't replace the whole entry.

### Per-point settings

| Member | Meaning |
|---|---|
| `Topic` (KafkaPort) or `Channel` (C API) | The channel for this point's messages. |
| `PayloadCodec` | The codec for this point's messages: the name of one in `Codecs`, or a definition (see [codec references](#structure-of-the-configuration)). Without it the port's `DefaultPayloadCodec`. |
| `KeyCodec` | The same, for this point's keys. Without it the port's `DefaultKeyCodec`. |

Points that give the same codec (with the same parameters) share a single serialiser and deserialiser: see [sharing and separate instances](#sharing-and-separate-instances).

### Sharing and separate instances

Each port has its own engine, and a codec instance belongs to one engine: **ports never share instances** (a Lua codec has its own state in every port; only stateless compiled parts, like layouts and Protobuf descriptors, are shared by the process, and they hold no state).

Within a port, points share an instance when all of these are the same: the role (payload or key: they're never shared), the codec definition, and its resolved `Params` (the definition's defaults, then the reference's, then the port's). A codec that deserialises and serialises (a Lua script with both) is one instance for both. It matters for a codec with state (a Lua script), not for a stateless one (Template, JSON, CBOR, Protobuf, where `Params` only fill `<PARAM:>`).

So to get separate instances of one definition, refer to it with different `Params`. A name that the codec doesn't use is enough, and a Lua script reads them from `odc.params`. Without `Params` (or with the same), they share.

```json
"PointTranslationSource" : "SourcePort",
"Codecs" : { "batcher" : { "Type" : "Lua", "File" : "batch.lua", "RequiredParams" : ["Unit"] } },
"PointTranslationMap" : { "Analog" : [
	{ "Source" : "RTU1", "Range" : {"Start" : 0, "Stop" : 99}, "PayloadCodec" : { "Codec" : "batcher", "Params" : { "Unit" : "RTU1" } } },
	{ "Source" : "RTU2", "Range" : {"Start" : 0, "Stop" : 99}, "PayloadCodec" : { "Codec" : "batcher", "Params" : { "Unit" : "RTU2" } } } ] }
```

The codec is defined once and used twice, with a Lua state for each `Unit` (`odc.params.Unit`). Every point of one unit shares its state. `RequiredParams` makes it an error to leave `Unit` out. A single shared state for every point is the default codec, or a reference without `Params`:

```json
"DefaultPayloadCodec" : "batcher"
```

* **Consuming:** a message is read by the deserialiser of its channel and static key, so separate instances need messages that can be told apart that way, a `Topic` (or key) for each: `{ "Source" : "RTU1", "Topic" : "doe-rtu1", "PayloadCodec" : { "Codec" : "doe", "Params" : { "Unit" : "RTU1" } } }`. One stream can't be split between instances by what's in its messages.
* **Many ports:** put `Codecs` in a file that each port `Inherits`, and give each port its own `Params` in its `ConfOverrides` (as `site_codecs.conf` below does). There's no need to repeat the definition.
* **Not possible:** a separate instance for every point of the same definition and parameters. Points are shared, or told apart by `Params`.

The 1.12 members `Template`, `CBORStructure`, `Lua`, `LuaFile`, `Key`, `KeyTemplate`, `KeyCBORStructure`, `KeyLua` and `KeyLuaFile` aren't per-point settings any more: they're extra fields now.

### Point identity and `PointTranslationSource`

A point is identified by three things: its source, its event type, and its index.
When serialising, the source comes from the event according to `PointTranslationSource`:

| `PointTranslationSource` | The source of an event is |
|---|---|
| `None` | Always empty. Only the type and index identify the point. |
| `SenderName` | The name of the sender: the IOHandler (a port or a connector) that passed the event to this port. When ports are joined by a connector, as they normally are, that is the *connector's* name, not the name of the port that published the event. |
| `SourcePort` | The event's own `SourcePort` tag. |

Use `Source` in map entries to tell apart points that have the same type and index but come from different places, for example when one port is fed by several devices.
When *deserialising*, a matched point's source (with `SourcePort`) becomes the event's `SourcePort`, so that a connection can route on `EventSourceRestriction`.

An event whose point isn't in the PTM is serialised with the defaults, with no extra fields (so any `<POINT:name>` stays in the message as text).
The KafkaPort can block those events instead: see [BlockUnknownPoints](#kafkaport).

### Layered PTMs

A port's configuration is read in *layers*, in this order:

1. the files listed in `Inherits` by the port's config file, each applied before the file that lists it (and any `Inherits` of their own, before them),
2. the port's config file,
3. the files listed in an `Inherits` in the port's `ConfOverrides` (from the main opendatacon config), in the same way, and
4. the rest of the port's `ConfOverrides`.

So a port that is configured only in its `ConfOverrides`, with no config file, can still share a base through `Inherits`.

Each layer can have a `PointTranslationMap` member. The first layer that has one creates the PTM, and each later layer's `PointTranslationMap` is applied on top of what's there:

* An entry for a point that is already in the PTM *updates* it (adding or replacing members), and marks it as *overridden*.
* An entry for a point that isn't in the PTM is ignored, unless `OverridesCreateNewPTMEntries` is `true`, in which case it creates it. This lets a shared file hold the whole list of points, and a port pick a subset by overriding them.
* If `MustOverridePTMEntries` is `true`, the points that weren't overridden are removed, once all the layers have been read. So a shared file can hold every point that any port could have, and each port has to say which of them it has.

These are KafkaPort options (see below). `OverridesCreateNewPTMEntries` is read as each layer is applied, so it is in effect for the layer that sets it and the layers after that. `MustOverridePTMEntries` is applied once at the end, so it can be set in any layer.

Note that a point *created* by an override isn't marked as overridden, so combining the two options drops the points that `OverridesCreateNewPTMEntries` created.

Example: a base file, shared by many ports, lists the points of each kind of device, with a block of analogs for each unit:

```json
{
	"MustOverridePTMEntries" : true,
	"PointTranslationMap" :
	{
		"Binary" : [ {"Index" : 10, "Device" : "SWITCH1", "Name" : "Open"} ],
		"Analog" :
		[
			{"Index" : 50, "Device" : "SWITCH1", "Name" : "Current"},
			{"Range" : {"Start" : 1000, "Increment" : 100, "Stop" : 1200}, "Name" : "Current"},
			{"Range" : {"Start" : 1001, "Increment" : 100, "Stop" : 1201}, "Name" : "Voltage"}
		]
	}
}
```

Each port's `ConfOverrides` gives its site, and the device of the blocks for the units that it has. The points that this doesn't touch (here, the blocks at 1100 and 1200) are removed:

```json
{
	"DefaultTopic" : "site-1",
	"PointTranslationMap" :
	{
		"Binary" : [ {"Range" : {"Start" : 0, "Stop" : 999}, "Site" : "SITE1"} ],
		"Analog" :
		[
			{"Range" : {"Start" : 0, "Stop" : 999}, "Site" : "SITE1"},
			{"Range" : {"Start" : 1000, "Stop" : 1099}, "Site" : "SITE1", "Device" : "UNIT1"}
		]
	}
}
```

(This is what the "layered PTM" tests do.)

## KafkaPort

The KafkaPort library has two ports: `KafkaProducer` and `KafkaConsumer`. All of the above applies to both, with the topic as the channel.
The options that aren't translation options are:

| Option | Values | Default | Meaning |
|---|---|---|---|
| `NativeKafkaProperties` | object of strings, numbers and booleans | | Properties passed straight to librdkafka, like `bootstrap.servers`, `group.id`, `client.id`. A value that isn't a string, number or boolean is ignored, with an error. |
| `ServerType` | `"PERSISTENT"`, `"ONDEMAND"`, `"MANUAL"` | producer `PERSISTENT`, consumer `ONDEMAND` | When the port connects. `ONDEMAND` only connects while something downstream wants the events. |
| `ShareKafkaClient` | `true`, `false` | producer `true`, consumer `false` | Whether ports share one Kafka client. |
| `SharedKafkaClientKey` | string | empty | Ports with the same key share a client. |
| `MaxPollIntervalms` | integer | 100 | Consumer: the longest delay between polls when there's nothing to read, or the codecs are behind. (The delay starts at 1 ms and doubles up to this. A `MaxRecordsInFlight` that holds less than this much work lets the codecs run dry.) |
| `MaxRecordsInFlight` | integer | 10000 | Consumer: polling backs off while this many records have been fed to the codecs and aren't finished. About 0.65 kB of memory for each. |
| `PublishSequenceGuarantee` | `true`, `false` | `true` | Whether the events (and messages) of a codec that doesn't hold state are in the order of what was fed. `false` runs them in parallel on the io pool: faster for a consumer that's limited by one codec, but events for the same point can arrive out of order. Also a codec option. A Lua codec ignores it. |
| `DefaultTopic` | string | `"opendatacon"` | See above. |
| `BlockUnknownPoints` | `true`, `false` | `false` | Producer: don't send events for points that aren't in the PTM. Each one is logged as a warning, answered with `NOT_SUPPORTED`. |
| `OverridesCreateNewPTMEntries` | `true`, `false` | `false` | See [layered PTMs](#layered-ptms). |
| `MustOverridePTMEntries` | `true`, `false` | `false` | See [layered PTMs](#layered-ptms). |
| `DeduplicateEvents` | `true`, `false` | `true` | Producer: don't send an event if it's identical (including the timestamp) to the last one for that point. See below. |
| `ConsumerFastForwardOffset` | integer | 0 | Consumer: when partitions are assigned, start that many records after the beginning (if positive), or that many before the end (if negative). |

**Producer.** For each event:
* The port keeps the last event for each point in the PTM (for each source). Quality-only events (like `AnalogQuality`) are merged with it, so a message has the last value with the new quality, and `DeduplicateEvents` drops an exact repeat. With no PTM there is nothing to merge with and nothing is deduplicated.
* An event that has no payload but should is warned about and dropped, unless it's offline or a restart, when it gets a default payload.
* Then the event is serialised (the message goes to the channel that's the point's `Topic`, or `DefaultTopic`) and sent. The status of the event is the status of the delivery.

**Consumer.** For each record, the topic and key pick the deserialiser, which makes the events. An event with no source port gets the consumer's own name. They are published in order. A record that can't be deserialised is logged.

## C API

A C API port (see `include/opendatacon/odc_c_api.h`) has a translation engine if its config has a `PointTranslationMap` or `DefaultPayloadCodec` (to translate everything with the default template and no point map, set `"DefaultPayloadCodec" : "builtin:default-template"`), and the options above. The host builds it from the port's config (before `odc_port_build()`, so the channels are known), drains it on disable, and destroys it. The results come to exports that are called on the port's strand, so there are no blocking calls, and no thread rules:

* The exports say which way: `odc_port_serialised(inst, message)` (a channel, key, value, variant and the cookie of the event) for events to messages, and `odc_port_deserialised(inst, events)` (the events of a message, the `<DYN:>` values of its envelope, the cookie, and a status callback for each event if a codec waits for the result) for messages to events. A port that has an engine and neither is an error. `odc_port_translation_error(inst, error)` is optional (the host logs an input that failed anyway).
* `translation_serialise(inst, event, sender, dynamic_values, count, variant, cookie)` serialises an event. `translation_deserialise(inst, channel, key, key_size, value, value_size, variant, cookie)` deserialises a message (`C_TranslationResult_Ok` or `_NoMatch`); the cookie comes back with the events of that message. A message that has only an envelope (a Sparkplug death, read with its variant) gives no events, only its `<DYN:>` values. `translation_flush` releases what a codec held back. The functions fail (see `translation_last_error()`) if the port has no engine, or none for that direction.
* `translation_is_mapped`, `translation_channel_count` and `translation_channel` (the default channel and any per point ones).
* On disable the host drains the engine (what was fed is serialised, and its messages are given to `odc_port_serialised()`), and then calls `odc_port_disable()`.

The Lua codec is there if the `LuaCodecs` plugin is in the main config's `Plugins` (Protobuf is built in).

## Translation plugins

Codec types and conversions that aren't built in come from plugins: entries in the main config's `Plugins`, like a UI (`Name`, `Type`, `ConfFilename`, and optionally `Library` and `ConfOverrides`). They're global, so they're added before any port is built, and they stay until opendatacon exits: changing or removing one in a reload takes effect when opendatacon restarts. A codec type can only be added once.

```json
"Plugins" : [
	{ "Name" : "Lua",  "Type" : "LuaCodecs", "ConfFilename" : "", "ConfOverrides" : { "ConversionScripts" : ["conversions/acme.lua"] } },
	{ "Name" : "Acme", "Type" : "AcmeConversions", "ConfFilename" : "" }
]
```

* **`LuaCodecs`** has the Lua codec type. `ConversionScripts` is a list of scripts that call `odc.register_conversion{ Name = "...", Compile = function(options) ... end, Write = function(state, value) ... end, Read = ... }`.
  `Compile` is optional: it gets the field's other members as a table, and returns the state to give to `Write` and `Read`, or `nil` and a reason. `Write` and `Read` return the converted value,
  or `nil` and a message (and `true` for a value that's out of range, so `OnRangeError` applies). A conversion has to be pure: every thread that runs one has its own Lua state, loaded from the script. A value is `nil`, a boolean, an integer, a float or a string; an enumerated one (`<EVENTTYPE>`, `<QUALITY>`, ...) is its integer, as it is in an event table (compare with `odc.EventType.Analog`, and so on).
* **A C++ library** exports `void init_<Type>Translation(const std::string& Name, const std::string& ConfFilename, const Json::Value& ConfOverrides)`, which uses `TranslationFactory::Register()` and `ConversionRegistry::Register()`.

A library can be more than one kind of plugin (a UI, a translation plugin, a log sink): what it exports for its `Type` decides. A plugin that doesn't load stops its codecs from being found: a port that needs one fails with "There's no codec type".

### The default template

If `DefaultPayloadCodec` isn't set, the codec is `builtin:default-template`, with this template. It can be named in a config too (`"DefaultPayloadCodec" : "builtin:default-template"`), which is how a C or Lua port that has no `PointTranslationMap` asks for it:

```
{
	"EventType": "<EVENTTYPE>",
	"NumericEventType": <EVENTTYPE_NUMBER>,
	"Index": <INDEX>,
	"Description": "<POINT:Name>",
	"Timestamp": <TIMESTAMP>,
	"DateTime": "<DATETIME_TEXT>",
	"Quality": "<QUALITY>",
	"NumericQuality": <QUALITY_NUMBER>,
	"Payload": <PAYLOAD>,
	"SourcePort": "<SOURCEPORT>",
	"SenderName": "<SENDERNAME>"
}
```

(`DATETIME_TEXT`, `EVENTTYPE_NUMBER` and `QUALITY_NUMBER` are aliases that the built-in codec defines. `Description` is only filled in for points that have a `Name` extra field, otherwise the text `<POINT:Name>` is left as it is. An octet string payload isn't quoted, so it isn't valid JSON: use a template with `"<PAYLOAD>"` for those.)


## Migrating from 1.12

The old options are **removed**, and they're **not detected**: a config that still has them loads without an error, and they're ignored (the port uses the defaults in their place). Check every port's translation config against the tables below. To change a config:

### Options

| 1.12 | Replace with |
|---|---|
| `TranslationMethod` | Not needed. Each codec has a `Type`. |
| `DefaultTemplate` (with `Template`) | A codec `{"Type" : "Template", "Template" : ...}`, and `DefaultPayloadCodec` set to it |
| `DefaultCBORStructure` (a string of JSON, with `CBOR`) | A codec `{"Type" : "CBOR", "Item" : ...}` with the structure as **JSON, not a string**, and `<NAME>` placeholders. `DefaultPayloadCodec` is set to it. The messages are **not** the same as before: see below. |
| `DefaultLua`, `DefaultLuaFile` | A codec `{"Type" : "Lua", "Code" : ...}` or `{"Type" : "Lua", "File" : ...}` |
| `KeyTranslationMethod`, `DefaultKey` (with `Literal`) | `DefaultKeyCodec` set to `{"Type" : "Literal", "Value" : ...}`. Leave it out for an empty key. |
| `DefaultKeyTemplate`, `DefaultKeyCBORStructure`, `DefaultKeyLua`, `DefaultKeyLuaFile` | A codec of the type, as `DefaultKeyCodec` |
| per point `Template`, `CBORStructure`, `Lua`, `LuaFile` | `PayloadCodec`, a name or an inline codec |
| per point `Key`, `KeyTemplate`, `KeyCBORStructure`, `KeyLua`, `KeyLuaFile` | `KeyCodec` |
| `DateTimeFormat`, `DateTimeIsUTC` | `DateTimeOptions`: see [dates and times](#dates-and-times) below |
| `OctetStringFormat`, `DateTimeOptions`, `RegexEscapeTemplates`, `KeyClashDetection`, `PointTranslationSource`, `PointTranslationMap` | The same |
| `DefaultTopic`, `Topic`, and the other KafkaPort options | The same |

### Placeholders

The placeholders that were another placeholder, converted, are gone. Use the placeholder, converted with `Fields` (or `$As` in a layout):

| 1.12 | Replace with |
|---|---|
| `<EVENTTYPE_RAW>` | `<EVENTTYPE>`, with `{"$Field" : "<EVENTTYPE>", "$As" : "Integer"}` |
| `<QUALITY_RAW>` | `<QUALITY>`, with `{"$Field" : "<QUALITY>", "$As" : "Integer"}` |
| `<PAYLOAD_STRING>` | `<PAYLOAD>`, with `{"$Field" : "<PAYLOAD>", "$As" : "Text"}` (in a `Template` everything is text already) |
| `<DATETIME>` | `<TIMESTAMP>`, with `{"$Field" : "<TIMESTAMP>", "$As" : "DateTime"}` |

If a template has both the old and the new placeholder (`<TIMESTAMP>` and `<DATETIME>`), give the converted one an `$Alias`, and use the alias in the template:
`{"$Alias" : "DATETIME", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"}` keeps `<DATETIME>` working.

### Point members

A member of a `PointTranslationMap` entry that isn't one of the names below is an *extra field*, as in 1.12. These are the reserved names:

| Reserved | Meaning |
|---|---|
| `Index`, `Range`, `Source` | Which point or points the entry is for (as in 1.12) |
| `Topic` (KafkaPort), `Channel` (C API) | The channel (as in 1.12) |
| `PayloadCodec`, `KeyCodec` | The codecs for the entry's points (new) |

The members that this redesign retires (`Template`, `CBORStructure`, `Lua`, `LuaFile`, `Key`, `KeyTemplate`, `KeyCBORStructure`, `KeyLua`, `KeyLuaFile`) are **not detected**: after the upgrade they are ordinary extra fields, so a config that still has them is accepted and the point uses the default codec. Replace them with `PayloadCodec` and `KeyCodec` as in the table above. (The same goes for a misspelt member name: it's an extra field.) A future repository-wide config schema is where such mistakes will be caught.

### CBOR structures

Put `<` and `>` around the placeholders, make the structure JSON instead of a string, and replace the `_RAW` placeholders as in [placeholders](#placeholders):

```
before:  "DefaultCBORStructure" : "[\"TIMESTAMP\",\"EVENTTYPE_RAW\",\"SOURCEPORT\",\"INDEX\",\"QUALITY_RAW\",\"PAYLOAD\"]"
after:   "Item" : ["<TIMESTAMP>","<EVENTTYPE>","<SOURCEPORT>","<INDEX>","<QUALITY>","<PAYLOAD>"],
         "Fields" : [ {"$Field" : "<EVENTTYPE>", "$As" : "Integer"}, {"$Field" : "<QUALITY>", "$As" : "Integer"} ]
```

A string in a structure that was a literal, and looks like a name of a placeholder (`"INDEX"`), is now a literal; one that was a placeholder has to have the angle brackets. A string with a placeholder in a longer string is now interpolated.

**The CBOR itself changes** (see [`CBOR`](#cbor)): arrays and maps have a definite length, floats use the shortest size that is exact, maps are read by key (in any order, ignoring extra members), the payload is optional, and a missing timestamp is the time of reading. The same structure gives different bytes, and 1.12 CBOR and the new CBOR can't be mixed on one topic in a way that depends on the old quirks. This is deliberate: nothing uses CBOR translation yet.

### Dates and times

`DateTimeFormat` and `DateTimeIsUTC` become `DateTimeOptions`. Replace the `%e` and the `.` before it with nothing, because `%S` has the milliseconds already:

| Before | After |
|---|---|
| `"DateTimeIsUTC" : true, "DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ"` | `"DateTimeOptions" : {"Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ"}` |
| `"DateTimeFormat" : "%Y-%m-%d %H:%M:%S.%e"` (local time, the old default) | `"DateTimeOptions" : {"Zone" : "local", "Format" : "%Y-%m-%d %H:%M:%S"}` |
| a format with no milliseconds, like `%Y%m%d%H%M%S` | `%Y%m%d%H%M%OS` to write it (`%OS` is whole seconds; to *read* a time with no fraction use `%S`, because reading `%OS` depends on the C++ standard library) |

Both of the first two write the same text as before (`2023-11-14T22:13:20.123Z`). A message that has more than three fractional digits can't be read yet (the old trick of a regular expression template with `RegexEscapeTemplates` set to `false` and `[0-9]{3}` after the `<DATETIME>` should still work for Template, for those: the capture stops before the extra digits. This isn't tested yet).

### Examples from this repository

**A producer with its own template and datetime format** (the same output):

```json
// before
"DateTimeIsUTC" : true,
"DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ",
"DefaultTemplate" : "{\"Id\":\"<POINT:Site>.<POINT:Device>.<POINT:Name>\",\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"Quality\":<QUALITY_RAW>,\"Time\":\"<DATETIME>\"}",
```

```json
// after: the same text, with the converted placeholders as Fields, so the messages are byte for byte the same
"DateTimeOptions" : { "Zone" : "UTC", "Format" : "%Y-%m-%dT%H:%M:%SZ" },
"Codecs" :
{
	"telemetry" :
	{
		"Type" : "Template",
		"Template" : "{\"Id\":\"<POINT:Site>.<POINT:Device>.<POINT:Name>\",\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"Quality\":<QUALITY>,\"Time\":\"<TIMESTAMP>\"}",
		"Fields" : [ {"$Field" : "<QUALITY>", "$As" : "Integer"}, {"$Field" : "<TIMESTAMP>", "$As" : "DateTime"} ]
	}
},
"DefaultPayloadCodec" : "telemetry",
```

A tool that generates the per-port overrides (a topic and a PTM) doesn't need to change. (That the PTM is layered, with a shared base and per-port overrides, doesn't change either.)

**The same, as `JSON`** (the messages differ: `Value` for a binary is `true`/`false` unless `$As` says otherwise, there's no extra spacing, and text is escaped):

```json
"Codecs" :
{
	"telemetry" :
	{
		"Type" : "JSON",
		"Item" :
		{
			"Id" : "<POINT:Site>.<POINT:Device>.<POINT:Name>",
			"Index" : "<INDEX>",
			"Value" : { "$Field" : "<PAYLOAD>", "$As" : "Number" },
			"Quality" : { "$Field" : "<QUALITY>", "$As" : "Integer" },
			"Time" : { "$Field" : "<TIMESTAMP>", "$As" : "DateTime" }
		}
	}
},
"DefaultPayloadCodec" : "telemetry",
```

(With `"$As" : "Number"` binaries stay `1`/`0`. An event that has no `Site`, `Device` or `Name` field isn't sent, with a warning, where the 1.12 template put the placeholder text in `Id`.)

**`Kafka-Route-By-Id`** (a consumer):

```json
// before
"DefaultTemplate" : "{\"Id\":\"<POINT:Id>\",\"Val\":<PAYLOAD>}",
// after
"Codecs" : { "by-id" : { "Type" : "Template", "Template" : "{\"Id\":\"<POINT:Id>\",\"Val\":<PAYLOAD>}" } },
"DefaultPayloadCodec" : "by-id",
```

`PointTranslationSource`, the `Source` of the points and `EventSourceRestriction` don't change.

**`Sim-Kafka-JSON`** (CBOR with the default layout):

```json
// before
"TranslationMethod" : "CBOR"
// after
"Codecs" : { "cbor" : { "Type" : "CBOR" } },
"DefaultPayloadCodec" : "cbor",
// or just use the built-in
"DefaultPayloadCodec" : "builtin:default-cbor",
```

The default layout is no longer the positional array of six values: it is a map with the same members as the default template (see [the default event layout](#default-event-layout)). To keep a compact positional layout, give the codec the `Item` and `Fields` shown in [CBOR structures](#cbor-structures), but the bytes still differ (definite-length array, smaller floats). Nothing is compatible with the 1.12 CBOR, which is intended.

**`EverythingInOne`** (the default template, and `OctetStringFormat`):

```json
// before
"TranslationMethod": "Template", "OctetStringFormat": "Base64"
// after: nothing to change but dropping the first. The default codec is the same template.
"OctetStringFormat": "Base64"
```

**`Kafka-DOE-DNP3`** (a Lua consumer):

```json
// before
"TranslationMethod" : "Lua", "DefaultLuaFile" : "DOESchedule.lua"
// after
"Codecs" : { "doe" : { "Type" : "Lua", "File" : "DOESchedule.lua" } },
"DefaultPayloadCodec" : "doe",
```

The script is changed: it's both a deserialiser and a serialiser now, and it waits for the outstation (see `ExampleConfig/Kafka-DOE-DNP3`).

### C API

The engine is built from the port's config, so it takes the new options. The functions that serialise and deserialise (`translation_serialise`, `translation_deserialise`) give their results to `odc_port_serialised()` and `odc_port_deserialised()`. A module that uses it has to change, and the C API version (2.0) says so.

## Status of the design decisions

The full list, with the reasons, is in [Plan.md](Plan.md#naming-and-key-design-d17-d18-d19).

* **Decided:** a port checks that its codecs have the variants it needs, when it starts (D5); `PayloadCodec` and `Codecs` keep their names; `Inherits` works in `ConfOverrides` (D19); new enumerated values are PascalCase; layout directives start with `$` (D17c); a point's settings and extra fields stay in one flat namespace (D17d); keys can use creation-time `<PARAM:name>` values (D18); the default `JSON`/`CBOR` layout mirrors the default template (D15a); datetimes use RFC 3339 in UTC by default and chrono patterns only, and read up to nine fractional digits (D16); parts of a payload and quality flags, named conversions (including `Map` and `DateTime`), global like codec types, that a library can add to, and `Fields` with `$Alias` in every codec type, in place of the `_RAW`, `_STRING` and `<DATETIME>` placeholders (D20).
* **Not decided yet:**
  * Numeric text formatting in the structured codecs (decimal places).
  * Declaratively building one item from several events (an interval from min, max and target power points, as in an outbound DOE message). That's a Lua job for now.
  * Looking up schema ids in a schema registry (a fixed id only, for now), and Avro.
