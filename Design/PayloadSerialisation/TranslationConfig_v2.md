# Event translation configuration reference (proposed redesign)

> **Status: PROPOSED. Not implemented.** This describes the planned replacement for the current translation configuration, which is documented in
> [Code/Libs/ODC/TranslationConfig.md](../../Code/Libs/ODC/TranslationConfig.md). Until the changes in the [implementation plan](Plan.md) land, that document is the one that describes how opendatacon behaves.
> Names and details here can still change while it's implemented. The design decisions (D1, D2, ...) that are mentioned are explained in [Plan.md](Plan.md).
>
> When this is implemented, this file moves next to the current reference and replaces it.

## Contents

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
* [Migrating from the current options](#migrating-from-the-current-options)
* [Status of the design decisions](#status-of-the-design-decisions)

## What's different

| | Now | Proposed |
|---|---|---|
| Choosing a method | One `TranslationMethod` for the port, so a port can't mix methods | Named **codecs**, each with a `Type`. Any point can use any codec, and payloads and keys use the same ones. |
| New formats | Built into libODC (Template, CBOR) or Lua | Registered by name. Protobuf is an optional library. Avro can follow. |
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
| Old config keys | | Removed. There is **no compatibility mode**: see [migrating](#migrating-from-the-current-options). |

## Structure of the configuration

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
| `DefaultPayloadCodec` | port | The codec for message payloads. If it's not set, `builtin:default-json`. |
| `DefaultKeyCodec` | port | The codec for keys. If it's not set, the key is empty. |
| `PayloadCodec`, `KeyCodec` | map entry | The codec for the entry's points, in place of the default. The value is a name, or a codec object, for one that's only used there. |
| `PointIdentities` | port, or codec | See [finding the point](#finding-the-point-for-a-message). |
| `DateTimeOptions`, `OctetStringFormat`, `RegexEscapeTemplates` | port, or codec | As now, as the defaults for all codecs, and a codec can override them. `DateTimeOptions` and `OctetStringFormat` are the default options of the `DateTime` conversion and of octet strings as text. (`DateTimeFormat` and `DateTimeIsUTC` are gone: see [date and time](#date-and-time).) |
| `Fields` | codec | How placeholders are converted throughout the codec: see [`Fields`](#fields). |
| `KeyClashDetection`, `PointTranslationSource`, `PointTranslationMap` (with `Index`, `Range`, `Source`, extra fields) | port | As now. |
| `DefaultTopic` and `Topic` (KafkaPort) | | As now. |
| `BlockUnknownPoints`, `OverridesCreateNewPTMEntries`, `MustOverridePTMEntries`, `DeduplicateEvents`, ... | KafkaPort | As now. |

**Built-in codecs** are named with the prefix `builtin:`.

| Name | |
|---|---|
| `builtin:default-json` | A `Template` codec with [the default template](../../Code/Libs/ODC/TranslationConfig.md#the-default-template). (A `JSON` codec with no layout makes the same members, typed: see [the default event layout](#default-event-layout).) |
| `builtin:default-cbor` | A `CBOR` codec with [the default event layout](#default-event-layout). |
| `builtin:sparkplug_b` | See [Sparkplug B](#example-sparkplug-b). |

Every codec has a `Type`. The rest of its members depend on the type, see [codec types](#codec-types). A codec definition can also have `Variants`, `Envelope`, `Item` and `Fragments`: see [layouts](#layouts).

Points that use the same codec definition share it (a stateless codec is compiled once for the whole process, so hundreds of ports with a shared `Codecs` block don't each have a copy). A Lua codec has its own state for each port.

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

*Static fields.* Whether a message could differ for events of the same point is known from the fields it uses (`<TIMESTAMP>`, `<PAYLOAD>`, `<QUALITY>`, `<DYN:>`, `<NOW>`, `<UUID>` do make it differ; `<PARAM:>` doesn't). That's how it's decided whether a [key](#keys) is allowed.

**How a placeholder is used.** In a structured codec, a string that is *exactly one* placeholder is replaced by the field's value, keeping its type: `"Idx" : "<INDEX>"` gives a number. A string with other text around placeholders is **interpolated** into text: `"Id" : "<POINT:Site>.<POINT:Name>"`. A string with no placeholders is a literal. In a `Template` codec everything is text.

## Layouts

A layout is the shape of a message. In the structured codecs (`JSON`, `CBOR`, `Protobuf`) it's written as the structure itself, with placeholders where the values go. Objects and arrays can be nested to any depth, and literals can be anywhere. A layout can have these:

| Member | Meaning |
|---|---|
| `Item` | The layout of one event. |
| `Envelope` | A layout around the items. It has `"<ITEMS>"` where the items go, in an array (or a `repeated` field), and can be at any depth. At most one `<ITEMS>`. Without an envelope the message is the item. |
| `Variants` | Named alternatives of `Item` and/or `Envelope`, which the port chooses when it makes a message. A codec that a port needs a variant from, and doesn't have it, is a config error. |
| `Fragments` | Named pieces of layout, to use with `{"$Ref" : "name"}` wherever a layout is wanted. |

A single event is a batch of one: an event gets the envelope, with one item in it. A port can ask for any number of items in one message (the Sparkplug birth message has all the points in it), or let the codec's own logic (a Lua script) choose.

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
| `$IfAbsent` | What to do when the field has no value (a `<DYN:>` that wasn't given, a point without that extra field, an event with no payload): `Omit` the member, write `Null`, `Error` (don't send), or `{"Default" : ...}`. |
| `$Alias` | Only in `Fields`: a name for the field, used as a placeholder. See [`Fields`](#fields). |

**Absent values.** By default a member that is a single placeholder is left out if the value is absent. Text that is made of several placeholders, and one is absent, makes the event *not be sent*, with a warning (this is a deliberate difference to the current `Template`, which writes the placeholder text). `IfAbsent` changes that for any member.

**Conditionals.** `$Switch` picks one layout by the value of a field. It's limited on purpose, so it can be checked when the config is loaded; anything more complicated is a job for Lua.

```json
{ "$Switch" : "<EVENTTYPE>", "$Cases" : { "Analog" : {"analog_value" : "<PAYLOAD>"}, "Binary" : {"binary_value" : "<PAYLOAD>"} }, "$Default" : { } }
```

* The field has to be known before a message is read: `<EVENTTYPE>` (from the point), a `<POINT:>` or a `<PARAM:>`, or an [alias](#fields) of one of them.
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

As now: text with placeholders, in both directions, and regular expressions with `RegexEscapeTemplates`. It has **no** envelope, items or typed values.

```json
{ "Type" : "Template", "Template" : "<EVENTTYPE>,<INDEX>,<PAYLOAD>", "Variants" : { "short" : { "Template" : "<INDEX>" } } }
```

Fields `<DYN:>`, `<NOW>`, `<UUID>` and the parts (`<PAYLOAD:part>`, `<QUALITY:flag>`) can be used. Conversions are given with [`Fields`](#fields): when reading, each one runs in reverse on the text that the template matched. A `<POINT:name>` that the point doesn't have is **left in the message as text**, as it is now. With the same conversions (the [migration guide](#placeholders) has them), output is byte for byte what it is now.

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

Reading JSON follows the same layout, matching by shape and taking values from the placeholders. A number like `1.0` and `1` are both a number to read.

### `CBOR`

CBOR with `<NAME>` placeholders, a layout (so with `Item`, `Envelope`, ...) and typed values. **This is a new design, not the 1.12 wire format**:
CBOR translation isn't used anywhere yet, so nothing is kept for compatibility. What it does:

* **Definite length.** Arrays and maps are written with their length (the layout knows it, also for `<ITEMS>`), not as indefinite-length items.
  The reader accepts both.
* **Preferred float size.** A floating point value is written as the shortest of half, single and double precision that doesn't change it
  (`1.0` is 3 bytes, `0.1` is 9 including the type byte). `"$As" : "Float32"` or `"Float64"` forces a size.
* **Any field can be a map key**, with its own type: `{"<INDEX>" : "<PAYLOAD>"}` has an integer key. (In `JSON` keys are text, so they're converted.)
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
flags, a `ConnectState` as text, and the composite types (`ControlRelayOutputBlock`, the `AnalogOutput*` types, `DoubleBitBinary`, `TimeAndInterval`, ...) as arrays of their parts. (A layout can place the parts itself with [`<PAYLOAD:part>`](#parts-of-a-payload).)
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

An optional library (`ODCProtobuf`), which loads when it's first needed. The schema is read when the port starts from a *descriptor set*, which is made once with `protoc` (no code generation, and no `.proto` parsing in opendatacon):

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
* Descriptor sets can be a file, or built-in (`builtin:sparkplug_b`).

### `Lua`

A script, with `Code` or `File`. See [Lua scripts](#lua-scripts).

```json
{ "Type" : "Lua", "File" : "scripts/DOESchedule.lua" }
```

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

### Default conversions

| From | To | |
|---|---|---|
| number | a number, of another size | Out of range is handled by `OnRangeError`. `NaN` and infinity too, unless the target can have them. |
| number, boolean | text | As `1`/`0`, or `true`/`false`, by the target. |
| text | number, boolean | Parsed. A failure is an error for the message. |
| boolean | number | `1` or `0` |
| event type, control code | text | The name (`Binary`, `LATCH_ON`). The default in `JSON` and `CBOR`. |
| event type, control code | number | The number (`1`, `7`) |
| quality flags | text | The names of the flags, as now. The default in `JSON` and `CBOR`. |
| quality flags | number | The bits |
| octet string | text | By `OctetStringFormat` |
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

A port can add conversions of its own, for an encoding that the built-in ones can't describe (a packed opcode, for example). A conversion that a port adds can only be used by that port's codecs. Every conversion's options and types are checked when the config is loaded.

Fixed decimal places and other number formatting aren't there yet.

### `Map`

`Map` is a table from the event's values to the message's, for a schema that has its own words or numbers:

```json
{ "$Field" : "<PAYLOAD:Code>", "$As" : "Map", "Map" : { "LATCH_ON" : "CLOSE", "PULSE_ON" : "CLOSE", "LATCH_OFF" : "OPEN" } }
```

It's used both ways. When reading, the first entry that has the message's value wins (so `"CLOSE"` is read as `LATCH_ON`), unless `MapRead` gives the table for reading. The keys of a table are text, as in any JSON object: `"true"` matches a boolean `true`, and `"1"` an integer `1`. A value that isn't in the table is handled by `OnRangeError`.

### Parts of a payload

The composite event payloads have parts, and `<PAYLOAD:part>` is one of them. A layout can then put each part where a schema wants it, and convert it on its own.

| Event type | Parts |
|---|---|
| `ControlRelayOutputBlock` | `Code` (`PULSE_ON`, `PULSE_OFF`, `LATCH_ON`, `LATCH_OFF`, `CLOSE_PULSE_ON`, `TRIP_PULSE_ON`, `NUL`), `Count`, `OnTimeMs`, `OffTimeMs` |
| `AnalogOutputInt16`, `AnalogOutputInt32`, `AnalogOutputFloat32`, `AnalogOutputDouble64` | `Value` |

A part that the point's event type doesn't have is a config error.

When a message is read, the fields that set parts make the payload. A part that the message doesn't set comes from, in order:

1. the point's extra field of the same name (`"OnTimeMs" : 500`),
2. the codec's parameter of the same name,
3. the type's own default (a `Count` of 1, 100ms on and off times).

For a control event, the event type comes from the point.

Command status isn't a part: a port answers a control itself, or replies with `BinaryOutputStatus` and `AnalogOutputStatus` events.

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

For a consumer, a message has to be matched to a point. As now, the key's hint wins, then what the payload says (`<EVENTTYPE>`, `<INDEX>`), then the point found from `<POINT:>` fields.

What's new is that the fields can be **alternatives**, in priority order:

```json
{ "PointIdentities" : [ ["Alias"], ["Name"] ] }
```

The first list of fields that the message has *all* of is used to find the point. A message that has an alias is found by it, and one that only has a name by that. With no `PointIdentities`, the identity is all the `<POINT:>` fields that the codec has, as now. The point's source is part of it, as now (with `PointTranslationSource` `SourcePort`).

## Keys

A key is made by a codec of any type, with the same layouts and fields as a payload (the key is the "message" it makes). Keys can use `Variants` as well, for a key that changes with the kind of message (an MQTT topic).

The rules are as they are now: a key made for each event can't be allowed unless `KeyClashDetection` is `DYNAMIC` — so `<TIMESTAMP>`, `<PAYLOAD>`, `<QUALITY>`, `<DYN:>`, `<NOW>`, `<UUID>` (and `<SENDERNAME>`/`<SOURCEPORT>` unless they are what `PointTranslationSource` uses) are errors in a key. A key that's a `Literal` never identifies a point.

A `<DYN:>` value makes a key non-static, so a key that uses one needs `KeyClashDetection` `DYNAMIC`. For something that is the same for every message but is given at run time (a Sparkplug group and node, a site id), use a [parameter](#parameters): `<PARAM:name>` is static, so it is allowed in a key.

## Lua scripts

The functions that scripts define keep their names and arguments, with additions. Existing scripts work if they don't depend on the old options.

| Function | Now | Added |
|---|---|---|
| `serialise(event, sender, extra_fields)` | Returns a string, or `nil` to defer | A 4th argument `dyn`: a table of the values that the port gave. May return a string, or a table of strings (several messages). May instead (or as well) call `odc.emit(payload [, key])` at any time later, from a timer or when something happens. |
| `flush()` | | Optional. Called when the port is disabled or stopped, or when a port asks. May return a string, a table of strings, or `nil`. |
| `deserialise(payload, key, hint)` | Returns an event, a list of events, or `nil` | A 4th argument `dyn`. May also call `odc.emit_events(events [, envelope_values])` at any time later (to publish a command's events as responses arrive, for example). |
| `key(event, sender, extra_fields)` | Returns a string | May return `nil` to say there's no key for a message. A message that was sent by `odc.emit` can give its own key: `odc.emit(payload, key)`. |

*Timers and the strand.* A script runs on its own strand (like the other Lua objects), not under a lock, so it can use timers, and calls are in order. A message that was deferred or emitted later isn't tied to the event that caused it.

*Keys for messages from a script.* If a script emits a message without a key, the key codec is used only if its key can't depend on the message (it's [static](#fields-and-placeholders)); otherwise that's an error, logged for each message.

## For port authors: the asynchronous interface

Serialisers and deserialisers (the C++ `ISerialiser` and `IDeserialiser`) have an **output**, set when they're created. A port gives them input and they send results to the output whenever they're ready, any number of times:

```cpp
serialiser->SetOutput(on_messages, on_error);
serialiser->Feed(context);               // 0..n messages now or later
serialiser->FeedBatch(items, envelope_values, "birth");
serialiser->Flush();                     // send anything held back

deserialiser->SetOutput(on_events, on_error);
deserialiser->Feed(payload, key_context);
```

* Codecs that don't hold state (every type here except `Lua`) use a synchronous helper, and call the output before `Feed` returns, on the calling thread.
* Stateful ones run on their own strand.
* Inputs are owned by the translator once given (they may be used later on another thread).
* An output is never called after the translator has been shut down.
* The order of the messages from one translator is kept. Between translators it isn't: two points with different codecs can have their messages in a different order from the events.
* A consumer's offset should only be committed once the output has been called for its record (or the error output).

The `TranslationEngine` has the same shape, and adds the channel and key to a message. The C API gets matching functions that take **callbacks** (with a user pointer) for messages, events and errors, a way to feed values and a variant, a flush, and a destroy that guarantees that no callback runs after it returns. There are no blocking wrappers.

The interfaces are sketched in [Plan.md](Plan.md#interface-sketch-draft-v3--async-output-model).

## Example: Sparkplug B

Sparkplug B is protobuf with a session on top (birth and death messages, sequence numbers). The *session* is the job of the port: it would be a mode of a generic MQTT port. The payloads and topics are the job of codecs. Here is how the built-in `builtin:sparkplug_b` codec would be written in this format, so that it can be copied and changed:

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
				"death" : { "Envelope" : { "timestamp" : "<NOW>", "metrics" : [ { "name" : "bdSeq", "datatype" : 8, "long_value" : "<DYN:bdSeq>" } ] } }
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

## Migrating from the current options

The old options are **removed**. A config that has any of them stops with an error that names the option and points here. To change a config:

### Options

| Current | Replace with |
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

| Current | Replace with |
|---|---|
| `<EVENTTYPE_RAW>` | `<EVENTTYPE>`, with `{"$Field" : "<EVENTTYPE>", "$As" : "Integer"}` |
| `<QUALITY_RAW>` | `<QUALITY>`, with `{"$Field" : "<QUALITY>", "$As" : "Integer"}` |
| `<PAYLOAD_STRING>` | `<PAYLOAD>`, with `{"$Field" : "<PAYLOAD>", "$As" : "Text"}` (in a `Template` everything is text already) |
| `<DATETIME>` | `<TIMESTAMP>`, with `{"$Field" : "<TIMESTAMP>", "$As" : "DateTime"}` |

If a template has both the old and the new placeholder (`<TIMESTAMP>` and `<DATETIME>`), give the converted one an `$Alias`, and use the alias in the template:
`{"$Alias" : "DATETIME", "$Field" : "<TIMESTAMP>", "$As" : "DateTime"}` keeps `<DATETIME>` working.

### Point members

A member of a `PointTranslationMap` entry that isn't one of the names below is an *extra field*, as it is now. These are the reserved names:

| Reserved | Meaning |
|---|---|
| `Index`, `Range`, `Source` | Which point or points the entry is for (as now) |
| `Topic` (KafkaPort), `Channel` (C API) | The channel (as now) |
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

**The same, as `JSON`** (the messages differ: `Value` for a binary is `true`/`false` unless `$As` says otherwise, an analog is `230.5` and not `230.500000`, there's no extra spacing, and text is escaped):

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

(With `"$As" : "Number"` binaries stay `1`/`0`. An event that has no `Site`, `Device` or `Name` field isn't sent, with a warning, where the current template would put the placeholder text in `Id`.)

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

The default layout is no longer the positional array of six values: it is a map with the same members as the default template (see [the default event layout](#default-event-layout)). To keep a compact positional layout, give the codec that `Item` (`["<TIMESTAMP>","<EVENTTYPE_RAW>","<SOURCEPORT>","<INDEX>","<QUALITY_RAW>","<PAYLOAD>"]`), but the bytes still differ (definite-length array, smaller floats). Nothing is compatible with the 1.12 CBOR, which is intended.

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

The script is unchanged. (It could now publish its writes as the outstation confirms each one, with `odc.emit_events`.)

### C API

`translation_create(config_json, direction)` takes the same JSON, so it takes the new options. The functions that serialise and deserialise get callbacks instead of return values; see [the asynchronous interface](#for-port-authors-the-asynchronous-interface). A module that uses it has to change, and the C API version number says so.

## Status of the design decisions

The full list, with the reasons, is in [Plan.md](Plan.md#naming-and-key-design-d17-d18-d19).

* **Decided:** `PayloadCodec` and `Codecs` keep their names; `Inherits` works in `ConfOverrides` (D19); new enumerated values are PascalCase; layout directives start with `$` (D17c); a point's settings and extra fields stay in one flat namespace (D17d); keys can use creation-time `<PARAM:name>` values (D18); the default `JSON`/`CBOR` layout mirrors the default template (D15a); datetimes use RFC 3339 in UTC by default and chrono patterns only, and read up to nine fractional digits (D16); parts of a payload and quality flags, named conversions (including `Map` and `DateTime`) that a port can add to, and `Fields` with `$Alias` in every codec type, in place of the `_RAW`, `_STRING` and `<DATETIME>` placeholders (D20).
* **Not decided yet:**
  * How a port declares which variants it needs.
  * Numeric text formatting in the structured codecs (decimal places).
  * Declaratively building one item from several events (an interval from min, max and target power points, as in an outbound DOE message). That's a Lua job for now.
  * Looking up schema ids in a schema registry (a fixed id only, for now), and Avro.
