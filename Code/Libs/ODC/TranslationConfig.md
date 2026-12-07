# Event translation configuration reference

This describes how opendatacon events are translated to and from messages, and how that is configured, as it works in 1.12.
It covers the shared engine in libODC (`opendatacon/TranslationEngine.h`), which the **KafkaPort** uses, and which is also available to C API modules.
**Lua** scripts are part of it too: a [Lua translation script](#lua-translation) is one of the ways to translate, and any Lua script (in the **LuaPort**, a transform, ...) can use the same template and CBOR encoders directly with `odc.FillTemplate()` and `odc.CBOREncode()`. The LuaPort itself doesn't use the engine, so it has no PTM or per-point settings: see [Using the encoders from any Lua script](#using-the-encoders-from-any-lua-script).

The behaviour described here is pinned by the regression tests in `Code/tests/ODC_tests/TranslationGoldenTests.cpp`,
`Code/tests/ODC_tests/TranslationTests.cpp`, `Code/tests/libLua_tests/LuaTranslation.cpp` and `Code/tests/KafkaPort_tests/Config.cpp`.

A [roadmap](#roadmap) at the end describes a redesign that is planned.

## Contents

* [Concepts](#concepts)
* [Quick examples](#quick-examples)
* [Port level options](#port-level-options)
* [The point translation map (PTM)](#the-point-translation-map-ptm)
* [Template translation](#template-translation)
* [CBOR translation](#cbor-translation)
* [Lua translation](#lua-translation)
* [Keys, channels and finding the point for a message](#keys-channels-and-finding-the-point-for-a-message)
* [Batching and multiple events per message](#batching-and-multiple-events-per-message)
* [Date and time](#date-and-time)
* [KafkaPort](#kafkaport)
* [C API](#c-api)
* [Known limitations and quirks](#known-limitations-and-quirks)
* [Roadmap](#roadmap)

## Concepts

**Event.** An opendatacon `EventInfo`: an event type (`Analog`, `Binary`, ...), a point index, an *event payload* (the data: a value, a control, ...), quality flags, a timestamp and a source port.

**Message.** What a protocol carries: a *channel* (a Kafka topic), a *key* and a *message payload* (the bytes of the record's value).

**Two kinds of payload.** The *event payload* is the data in an event, and is `<PAYLOAD>` in templates. The *message payload* is what is sent in the message. Translation is the job of making one from the other, so where it isn't obvious from the context, this document says which one it means.

**Serialising** (forward, producing) turns an event into a message. **Deserialising** (reverse, consuming) turns a message into an event, or several.

**Point.** An event type and index, and optionally a *source*.

**PTM.** The *point translation map* (**PTM**, the `PointTranslationMap` member of a port's config) lists points, and gives each its own settings and *extra fields* (arbitrary name/value strings, available to templates as `<POINT:name>`).
Events for points that aren't in the PTM are still translated, using the port level defaults. This document says PTM from here on.

**Translation methods.** There are three ways to say what the message looks like:

| Method | The message is described by | Good for |
|---|---|---|
| `Template` | A text template with `<PLACEHOLDERS>` in it | JSON, CSV, or any text format. Works in both directions. |
| `CBOR` | A JSON document with the same shape as the CBOR, with placeholders as string values | Compact binary messages. Works in both directions. |
| `Lua` | A script with `serialise()`, `deserialise()` and `key()` functions | Anything else, or anything that needs logic. |

The method is chosen once per port (`TranslationMethod`), but each point can have its own template, CBOR structure or script.
Keys have their own method (`KeyTranslationMethod`), see [Keys](#keys-channels-and-finding-the-point-for-a-message).

## Quick examples

A producer that sends each event as the default JSON, to the topic `events`:

```json
{
	"DefaultTopic" : "events",
	"NativeKafkaProperties" : { "bootstrap.servers" : "127.0.0.1:9092" }
}
```

A producer with its own template, and a name for each point in the message (see [Template translation](#template-translation)):

```json
{
	"DefaultTopic" : "events",
	"DefaultTemplate" : "{\"Id\":\"<POINT:Site>.<POINT:Name>\",\"Value\":<PAYLOAD>,\"TS\":<TIMESTAMP>}",
	"PointTranslationMap" :
	{
		"Analog" :
		[
			{"Index" : 0, "Site" : "ES1", "Name" : "SetPoint"},
			{"Index" : 1, "Site" : "ES1", "Name" : "Power"}
		]
	}
}
```

A consumer can use the *same* template and PTM. It finds the point from the `Id` in each message (see [Finding the point from fields](#finding-the-point-from-fields-in-the-message-payload)).

The same thing, as CBOR:

```json
{
	"TranslationMethod" : "CBOR",
	"DefaultCBORStructure" : "[\"TIMESTAMP\",\"EVENTTYPE_RAW\",\"SOURCEPORT\",\"INDEX\",\"QUALITY_RAW\",\"PAYLOAD\"]"
}
```

More complete examples are in `ExampleConfig/`: `Kafka-Template-PointFields`, `Kafka-Route-By-Id`, `Sim-Kafka-JSON`, `EverythingInOne` and `Kafka-DOE-DNP3` (Lua).

## Port level options

These are members of the port's configuration, as the defaults for all points.

| Option | Values | Default | Meaning |
|---|---|---|---|
| `TranslationMethod` | `"Template"`, `"CBOR"`, `"Lua"` | `"Template"` | How message payloads are translated. An unknown value is logged as an error and `Template` is used. |
| `DefaultTemplate` | string | [the default template](#the-default-template) | Template for message payloads. |
| `DefaultCBORStructure` | **string** containing JSON | [the default structure](#the-default-structure) | CBOR structure for message payloads. |
| `DefaultLua` | string | | Lua code for message payloads. |
| `DefaultLuaFile` | file name | | A Lua file instead of inline code. If both are set, the file is used. |
| `KeyTranslationMethod` | `"Literal"`, `"Template"`, `"CBOR"`, `"Lua"` | `"Literal"` | How message keys are made. |
| `DefaultKey` | string | empty | The key, for `Literal` keys. |
| `DefaultKeyTemplate` | string | empty | Template for keys, when the key method is `Template`. |
| `DefaultKeyCBORStructure` | **string** containing JSON | empty | CBOR structure for keys, when the key method is `CBOR`. |
| `DefaultKeyLua`, `DefaultKeyLuaFile` | string, file name | | Lua code or file for keys, when the key method is `Lua`. Keys don't use `DefaultLua`, but can use the same file. |
| `KeyClashDetection` | `"WARN"`, `"STRICT"`, `"DYNAMIC"` | `"WARN"` | What to do when messages can't be told apart, and whether keys may change from message to message. See [Key clashes](#key-clashes). |
| `PointTranslationSource` | `"None"`, `"SenderName"`, `"SourcePort"` | `"None"` | Which part of an event, as well as its type and index, is used to find its point. See [Point identity](#point-identity-and-pointtranslationsource). |
| `OctetStringFormat` | `"Base64"`, `"Hex"`, `"Raw"` | `"Base64"` | How octet string event payloads are written as text (`Template`, and `PAYLOAD_STRING` in CBOR). `Hex` is lower case with no separators. Anything else is logged as an error and the default is used. |
| `DateTimeFormat` | string | `"%Y-%m-%d %H:%M:%S.%e"` | Format of `<DATETIME>` (legacy style). See [Date and time](#date-and-time). |
| `DateTimeIsUTC` | `true`, `false` | `false` | Whether `<DATETIME>` is UTC (`false` is local time). |
| `DateTimeOptions` | object | | Full datetime options, which take precedence over the two above. |
| `RegexEscapeTemplates` | `true`, `false` | `true` | Whether the literal text in a template is matched literally when deserialising. See [Deserialising](#deserialising-templates). |

And two that name where messages go (these are different names for the same thing, depending on the user of the engine):

| Option | Used by | Default | Meaning |
|---|---|---|---|
| `DefaultTopic` | KafkaPort | `"opendatacon"` | The Kafka topic (the *channel*) for points that don't say. |
| `DefaultChannel` | C API | empty | The same. |

A port reads its config file, then applies `ConfOverrides` on top, so any of these can be set in a shared file and overridden per port. Options can also be shared through `Inherits` (see the main README).

Note that the CBOR structure options take a *string* of JSON at port level (so the JSON has to be escaped), but a [point's](#per-point-settings) `CBORStructure` is the JSON itself.

### The default template

If `DefaultTemplate` isn't set, the default is this JSON:

```
{
	"EventType": "<EVENTTYPE>",
	"NumericEventType": <EVENTTYPE_RAW>,
	"Index": <INDEX>,
	"Description": "<POINT:Name>",
	"Timestamp": <TIMESTAMP>,
	"DateTime": "<DATETIME>",
	"Quality": "<QUALITY>",
	"NumericQuality": <QUALITY_RAW>,
	"Payload": <PAYLOAD>,
	"SourcePort": "<SOURCEPORT>",
	"SenderName": "<SENDERNAME>"
}
```

(`Description` is only filled in for points that have a `Name` extra field, otherwise the text `<POINT:Name>` is left as it is. An octet string event payload isn't quoted, so isn't valid JSON, see [limitations](#known-limitations-and-quirks).)

### The default structure

If `DefaultCBORStructure` isn't set, the default is `["TIMESTAMP","EVENTTYPE_RAW","SOURCEPORT","INDEX","QUALITY_RAW","PAYLOAD"]`.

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
			{"Index" : 0, "Template" : "{\"v\":<PAYLOAD>}"},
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
| `Template` | The message payload template, if `TranslationMethod` is `Template`. |
| `CBORStructure` | The message payload structure, if it is `CBOR`. This is JSON, not a string of JSON. |
| `Lua`, `LuaFile` | The script, if it is `Lua`. A point with either replaces *both* of the port level defaults. |
| `Key` | A literal key. |
| `KeyTemplate`, `KeyCBORStructure`, `KeyLua`, `KeyLuaFile` | For keys, with the same rules. |

Points that give the same template, structure or script share a single serialiser and deserialiser.

An invalid `CBORStructure` or `KeyCBORStructure` is logged as an error and ignored (the default is used).
A point that gets a template of the wrong kind for the method (for example a `Template` when `TranslationMethod` is `CBOR`) just doesn't use it.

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

## Template translation

A template is text with placeholders in `<ANGLE BRACKETS>`. It's used in both directions. This is the whole of the format: there's no knowledge of JSON or anything else, so a template can be any text.

### Placeholders

| Placeholder | When serialising | When deserialising |
|---|---|---|
| `<EVENTTYPE>` | The event type name: `Analog`, `Binary`, ... | The event type, by name. |
| `<EVENTTYPE_RAW>` | The event type number (`Analog` is 3). | The event type, by number. Takes precedence over `<EVENTTYPE>`. |
| `<INDEX>` | The point index. | The point index. |
| `<PAYLOAD>` | The event payload as text. See [Event payload text](#event-payload-text). | The event payload, parsed according to the event type. |
| `<TIMESTAMP>` | Milliseconds since the Unix epoch. | The same. Takes precedence over `<DATETIME>`. |
| `<DATETIME>` | The timestamp as a date and time. See [Date and time](#date-and-time). | The same. |
| `<QUALITY>` | The quality flags as text, like `\|ONLINE\|RESTART\|`. | Parsed from text (any flag name found in it is set). |
| `<QUALITY_RAW>` | The quality flags as a number. | The same. Takes precedence over `<QUALITY>`. |
| `<SOURCEPORT>` | The event's source port. | The event's source port. |
| `<SENDERNAME>` | The name of the sender: the port or connector that passed the event to this port (normally the connector). | Matches anything, and is ignored. |
| `<POINT:name>` | The point's extra field `name`. If the point doesn't have it, the text `<POINT:name>` is left as it is. | Captured, to [find the point](#finding-the-point-from-fields-in-the-message-payload). |

Any other text is literal, including other `<...>` text. Placeholders can be repeated: when deserialising, the first one captures and the others match anything.

### Event payload text

When serialising, event payloads are written as text like this:

| Event type | Text |
|---|---|
| `Binary`, `BinaryOutputStatus` | `1` or `0` (not `true` and `false`) |
| `Analog`, `AnalogOutputStatus` | a number with 6 decimal places, like `230.500000` |
| `Counter`, `FrozenCounter` | an integer |
| `ControlRelayOutputBlock` | like `\|PULSE_ON\|Count 2\|ON 150ms\|OFF 250ms\|` (the status isn't included) |
| `AnalogOutputInt16`, `AnalogOutputInt32`, `AnalogOutputFloat32`, `AnalogOutputDouble64` | the value, with 6 decimal places for the floating point ones (the command status isn't included) |
| `OctetString` | encoded as `OctetStringFormat` says |
| `ConnectState` | `PORT_UP`, `CONNECTED`, `DISCONNECTED` or `PORT_DOWN` |
| Quality events, like `AnalogQuality` (but not `OctetStringQuality`) | the quality flags, like `\|ONLINE\|RESTART\|` |
| `TimeSync` | the time and offset, like `1700000000123;-5` |
| `DoubleBitBinary`, `BinaryCommandEvent`, `AnalogCommandEvent`, `OctetStringQuality`, `TimeAndInterval`, `SecurityStat`, and the file and reserved types | there's no text form: the text `<no_string_representation>`. Use CBOR or Lua for these. |

There is no quoting or escaping, so a template has to put quotes around a text event payload (an octet string, say) if the format needs them: `"Value":"<PAYLOAD>"`.

When deserialising, `<PAYLOAD>` is parsed by the event type, which has to be known (from the template, the key or the point). Booleans accept `true`/`false` or `1`/`0`; numbers are read like `std::stod` and `std::stoul` do.

### Deserialising templates

To deserialise, the template is turned into a regular expression. Each placeholder becomes a capture, and:

* The template has to match the *whole* message.
* Literal text in the template is matched literally, unless `RegexEscapeTemplates` is `false`. In that case the template is a regular expression, which can match things that a template can't (like optional text, or sub-millisecond digits after a `<DATETIME>`). Take care not to use groups of your own, as that confuses the capture.
* Whitespace in the template matches any amount of whitespace (including none) in the message. Whitespace that isn't in the template doesn't match anything.
* Captures are as short as they can be, so a placeholder ends at the first place that lets the rest of the template match.
* A number that's captured is read leniently: text after it is ignored, which is only a matter for a placeholder that's last in the template (`5 and more` is read as 5).

Without a key or `<POINT:>` fields that say which point it is, a template needs `<EVENTTYPE>` (or `<EVENTTYPE_RAW>`) and `<INDEX>` to make an event. Everything else is optional, with these defaults:

| Missing | Default |
|---|---|
| Quality | `ONLINE` |
| Timestamp | now (when the message is deserialised) |
| Source port | empty (the KafkaPort consumer then uses its own name) |
| Payload | the event has no payload |

A message that doesn't match, or that has a value that can't be read, is logged and gives no event.

## CBOR translation

A CBOR structure is a JSON document with the same shape as the CBOR that's wanted: arrays, maps, and values. The values that are strings and that match a placeholder name are replaced with that field of the event. All the other values (numbers, booleans, null, and other strings) are literals.

```json
["TIMESTAMP", "EVENTTYPE_RAW", "SOURCEPORT", "INDEX", "QUALITY_RAW", "PAYLOAD"]
```

```json
{ "type" : "EVENTTYPE", "at" : "TIMESTAMP", "value" : "PAYLOAD", "version" : 1, "source" : "odc" }
```

Here `type`, `at`, `value` and `source` (as keys) are literal text, `version` is a literal number, and `"odc"` is a literal string. Only `EVENTTYPE`, `TIMESTAMP` and `PAYLOAD` are placeholders.

Note that here, unlike in a template, a placeholder has no `<` `>` around it.

### Placeholders

| Placeholder | CBOR it makes | May be a map key |
|---|---|---|
| `EVENTTYPE` | text, like `Analog` | yes |
| `EVENTTYPE_RAW` | unsigned integer | no |
| `INDEX` | unsigned integer | no |
| `TIMESTAMP` | unsigned integer, milliseconds since the Unix epoch | no |
| `DATETIME` | text, see [Date and time](#date-and-time) | yes |
| `QUALITY` | text, like `\|ONLINE\|` | yes |
| `QUALITY_RAW` | unsigned integer | no |
| `PAYLOAD` | the event payload as its natural CBOR type, see [below](#cbor-event-payloads) | no |
| `PAYLOAD_STRING` | the event payload as text, as for a template (octet strings as `OctetStringFormat`) | yes |
| `SOURCEPORT` | text | yes |
| `SENDERNAME` | text | yes |
| `POINT:name` | text: the point's extra field. If the point doesn't have it, the text `POINT:name`. | yes |

A placeholder that can't be a key (because the key has to be text) is logged as an error, and used as a literal.

### CBOR event payloads

Arrays and maps are written with indefinite length. A number that's a double is written as a 32 bit float if that doesn't lose anything (`230.5` and `1.0` are), and as a 64 bit float if it does (`0.1`).

| Event type | CBOR |
|---|---|
| `Binary`, `BinaryOutputStatus` | boolean |
| `DoubleBitBinary` | array of two booleans |
| `Analog`, `AnalogOutputStatus` | float |
| `Counter`, `FrozenCounter` | unsigned integer |
| `BinaryCommandEvent`, `AnalogCommandEvent` | unsigned integer: the command status |
| `OctetString` | byte string |
| `ControlRelayOutputBlock` | array of 5 integers: control code, count, on time ms, off time ms, command status |
| `AnalogOutputInt16`, `AnalogOutputInt32` | array: integer value, command status |
| `AnalogOutputFloat32`, `AnalogOutputDouble64` | array: float value, command status |
| `TimeAndInterval` | array of 3 integers |
| `SecurityStat` | array of 2 integers |
| `TimeSync` | array: absolute time, system offset |
| Quality events | unsigned integer: the quality flags |
| `ConnectState` | text: `PORT_UP`, `CONNECTED`, `DISCONNECTED` or `PORT_DOWN` |

### Deserialising CBOR

The message is read along with the structure, element by element, so:

* The shape has to match: the same arrays and maps, in the same order. Literals (including map keys that aren't placeholders) have to be equal to the structure's.
* The structure has to have a `PAYLOAD` (or `PAYLOAD_STRING`).
* The event type, index and source can come from placeholders in the structure, or from the key or `<POINT:>` fields that say which point it is. If the event type comes *after* the payload in the structure, the payload is read when the type is known.
* If there's no quality, it's `ONLINE`. If there's no `TIMESTAMP` or `DATETIME`, the timestamp is **0** (this differs from templates, where it is now).
* `SENDERNAME` is ignored.

A message that doesn't match, or that is malformed, is logged and gives no event.

## Lua translation

With `TranslationMethod` set to `Lua`, a script does the translation. The scripts are loaded from the `LuaWrappers` library, which is optional: if it isn't there, a port with Lua translation fails to build.

A script defines some of these global functions:

| Function | Purpose |
|---|---|
| `serialise(event, sender_name, extra_fields)` | Returns the message payload (a string). |
| `deserialise(payload, key, hint)` | Returns an event, or a list of events, or `nil`. |
| `key(event, sender_name, extra_fields)` | Returns the message key (a string), when `KeyTranslationMethod` is `Lua`. |

A message payload script needs `serialise` if it's used for producing and `deserialise` if it's for consuming. A key script needs `key`. A script that's missing the function it's needed for is a config error (a consumer only needs `deserialise`, and a producer only needs `serialise`). One file can have all of them, and be the payload script (`DefaultLuaFile`) and the key script (`DefaultKeyLuaFile`).

* `event` is a table like the one in the LuaPort (see [its documentation](../../Ports/LuaPort/README.md)): `EventType`, `Index`, `Payload`, `Quality`, `Timestamp`, `SourcePort`.
* `sender_name` is the name of the sender (see `<SENDERNAME>`), and `extra_fields` is a table of the point's extra fields (names to strings).
* `key` is the message key as a string, or `nil` if there wasn't one.
* `hint` is `nil`, or a table `{EventType, Index, SourcePort}` when the key says which point the message is for. Then the key wins: the returned event's `Index` and `SourcePort` are replaced with the hint's, and its `EventType` has to match.
* The `odc` table has the LuaWrappers functions, plus `odc.FillTemplate(template, event, sender, extra_fields)` and `odc.CBOREncode(structure, event, sender, extra_fields)` to make a template or CBOR with the same code as the other methods. Timer functions aren't available.
* The event given to `key()` only has the point's identity (a default payload, quality and timestamp), unless `KeyClashDetection` is `DYNAMIC`. The key has to depend on nothing else.

A script can be inline (`DefaultLua`, `Lua`) or a file (`DefaultLuaFile`, `LuaFile`). A syntax error, or a missing function, is found when the port is built.

Each script gets a separate Lua state for each job it does: serialising payloads, generating keys and deserialising. So global variables aren't shared between `serialise()`, `key()` and `deserialise()`, even if they're in one file. Calls into a state are one at a time. Points that use the same script share its states.

`ExampleConfig/Kafka-DOE-DNP3` is an example that turns one message into many events.

### Using the encoders from any Lua script

`odc.FillTemplate(template, event, sender, extra_fields)` and `odc.CBOREncode(structure, event, sender, extra_fields)` are available to every Lua script, not just translation scripts: in a **LuaPort**, a transform, and the other Lua plugins. They make a message payload from an event with the same Template and CBOR encoders (so the same placeholders), which is useful for a LuaPort that talks to a web API or another system with its own transport.
Outside a translation script there is no port translation config, so they use the default options (the default `DateTimeFormat`, Base64 octet strings) rather than any port's, and there's no PTM: the script passes the extra fields itself.

## Keys, channels and finding the point for a message

### Keys

The message key is made when serialising, by the key method:

| `KeyTranslationMethod` | The key is |
|---|---|
| `Literal` | The point's `Key`, or `DefaultKey`. Empty if neither is set. |
| `Template` | The point's `KeyTemplate`, or `DefaultKeyTemplate`, filled in. |
| `CBOR` | The point's `KeyCBORStructure`, or `DefaultKeyCBORStructure`. Keys can't have numbers as map keys, see [CBOR placeholders](#placeholders-1). |
| `Lua` | The result of `key()` in the point's script, or the default one. |

A key is made *once* for each point, when the port is built, and reused. That means a key can only depend on the point. A template or structure with something that changes from event to event (`TIMESTAMP`, `DATETIME`, `QUALITY`, `QUALITY_RAW`, `PAYLOAD`, and `SENDERNAME` or `SOURCEPORT` unless that's what `PointTranslationSource` uses) is a config error, unless `KeyClashDetection` is `DYNAMIC`.
With `DYNAMIC`, keys are made for each event (for Lua scripts, with the event's real quality, time and payload), and are never cached.

Events for points that aren't in the map use the default key.

### The key says which point

For a consumer, a point's key can identify it. When a message arrives, the engine looks up the channel and key, and finds the deserialiser (and so the template) and, for a key that's *generated* (not `Literal`) and only used by one point, the point itself. That's the point's *hint*.
So messages from a producer that has a key like `site/<EVENTTYPE>/<INDEX>` can have message payloads that are just a value.

A literal key never gives a hint. It does select the deserialiser, though.

When a message has a hint, the hint wins over what the message payload says: if it has a different event type, index or source, the hint's is used (with a warning; a Lua script that returns a different event type is dropped).

### Finding the point from fields in the message payload

If a template or structure has `<POINT:name>` placeholders, a consumer can find the point from them. That's for messages where the point is named by text in the message payload instead of an index, like `{"Id":"ES1.SetPoint","Value":1}`.

The *identity* of a point is then the values of **all** the `<POINT:name>` fields that its deserialiser captures, so a point that doesn't have all of them can't be found this way. The engine indexes the points by those values, and a message that has values with no point is logged and gives no event. Two points that have the same values clash.

The order of precedence for the point's type, index and source is:

1. the key's hint (if there is one),
2. what the message payload says (`<EVENTTYPE>`, `<INDEX>`, `<SOURCEPORT>`),
3. the point found from the `<POINT:>` fields.

With `PointTranslationSource` as `SourcePort`, the point's source goes into the identity, so points with the same type and index can be told apart by a different `Source`. See `ExampleConfig/Kafka-Route-By-Id`.

### How a consumer picks a deserialiser

The channel and key of the message pick it. A message with a channel and key that no point has gets no deserialiser, and is logged as such, unless `KeyClashDetection` is `DYNAMIC`, when the default one is used.

### Key clashes

Points that share a channel and key (all of them, with the default `Literal` keys) have to share a deserialiser, otherwise it isn't possible to say which to use for a message. That's a *clash*, and `KeyClashDetection` says what to do:

| `KeyClashDetection` | |
|---|---|
| `WARN` (default) | Log a warning, and use the first point's deserialiser. |
| `STRICT` | A config error. |
| `DYNAMIC` | No detection. Keys can change from event to event (see above), and a message that no point's key matches uses the default deserialiser. |

A clash only matters to consumers (producers don't deserialise).

## Batching and multiple events per message

The engine doesn't batch by itself, but a Lua script can:

* `serialise()` can return `nil`, to say that it has kept the event for later, and the engine sends no message. The script can then return a message with several events in it when it's ready. (A key script can't return `nil`.) The KafkaProducer answers the event with success when it's deferred.
* `deserialise()` can return a *list* of event tables, to make several events from one message. They are published in order. Either all of them are valid, or none are used. A hint is ignored for a list.

Templates and CBOR always make one event from a message.

## Date and time

`<DATETIME>` (and `DATETIME` in CBOR) is the timestamp as text. It's formatted by:

* `DateTimeOptions`, if it's configured, which is `{"Zone", "Format", "Style", "Ambiguous"}`. See [Datetime helpers](../../../README.md#datetime-helpers) in the main README. Otherwise,
* `DateTimeFormat` (default `%Y-%m-%d %H:%M:%S.%e`) and `DateTimeIsUTC` (default `false`: local time) as the *legacy* style, where `%e` is the milliseconds, as 3 digits.

When a `DateTimeOptions` (chrono style) pattern is used to *read* a time, `%S` and `%T` accept no fractional seconds, or up to nine digits of them (`…20.123456Z`); the value is truncated to milliseconds, not rounded. The legacy style doesn't do this: it needs exactly three digits, at the end.

For example `"DateTimeIsUTC" : true, "DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%eZ"` gives `2023-11-14T22:13:20.123Z`.

**A legacy format that is used to deserialise needs the `%e` to be at the very end**, so there can't be a `Z` after it. When producing it can be anywhere.
To consume messages that have a trailing `Z` (or more digits) after the milliseconds, make the `DateTimeFormat` end in `%e` and the template a regular expression that matches the rest:

```json
{
	"DateTimeIsUTC" : true,
	"DateTimeFormat" : "%Y-%m-%dT%H:%M:%S.%e",
	"RegexEscapeTemplates" : false,
	"DefaultTemplate" : "\\{\"Id\":\"<POINT:Id>\",\"Val\":<PAYLOAD>,\"TS\":\"<DATETIME>[0-9]{3}Z\"\\}"
}
```

A time that is out of range, or that can't be parsed, is logged and gives no event.

## KafkaPort

The KafkaPort library has two ports: `KafkaProducer` and `KafkaConsumer`. All of the above applies to both, with the topic as the channel.
The options that aren't translation options are:

| Option | Values | Default | Meaning |
|---|---|---|---|
| `NativeKafkaProperties` | object of strings, numbers and booleans | | Properties passed straight to librdkafka, like `bootstrap.servers`, `group.id`, `client.id`. A value that isn't a string, number or boolean is ignored, with an error. |
| `ServerType` | `"PERSISTENT"`, `"ONDEMAND"`, `"MANUAL"` | producer `PERSISTENT`, consumer `ONDEMAND` | When the port connects. `ONDEMAND` only connects while something downstream wants the events. |
| `ShareKafkaClient` | `true`, `false` | producer `true`, consumer `false` | Whether ports share one Kafka client. |
| `SharedKafkaClientKey` | string | empty | Ports with the same key share a client. |
| `MaxPollIntervalms` | integer | 100 | Consumer: the longest delay between polls when there's nothing to read. (The delay starts at 1 ms and doubles up to this.) |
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

C API modules (see `include/opendatacon/odc_c_api.h`) can use a translation engine through `C_ODC_HostAPI`:

* `translation_create(config_json, direction)` takes a JSON object with the options above, and `PointTranslationMap` (a point's channel is `Channel`, and the default is `DefaultChannel`). Direction is `C_TRANSLATION_FORWARD`, `C_TRANSLATION_REVERSE` or `C_TRANSLATION_BOTH`. It returns `NULL` for an error: see `translation_last_error()`.
* `translation_is_mapped`, `translation_serialise` (returns `0`, `C_TRANSLATION_DEFERRED` or an error), `translation_free_message`.
* `translation_deserialise` (returns `C_TRANSLATION_OK`, `C_TRANSLATION_NO_MATCH` or `C_TRANSLATION_FAILED`; if the message has several events only the first is returned), `translation_release_event`.
* `translation_channel_count` and `translation_channel` list the channels that were configured.
* `translation_destroy`.

Lua translation is there if the `LuaWrappers` library can be loaded.

## Known limitations and quirks

These are pinned by tests, so that a change to any of them is deliberate.

* **Template numbers are always text.** Analogs have 6 decimal places (`230.500000`, so very small values become `0.000000`), and binaries are `1`/`0`, not `true`/`false`.
* **The default template doesn't quote `<PAYLOAD>`**, so an octet string (or any payload that isn't a number) isn't valid JSON. Use a template with `"<PAYLOAD>"` for those.
* **A missing `<POINT:name>` is left in the message as text.** This is also true when the point isn't in the map at all (so `BlockUnknownPoints` is the way to avoid messages with placeholders in them). In CBOR it's the text `POINT:name`.
* **Templates read numbers leniently**: `5 and more` is the number 5.
* **The CBOR timestamp is 0** if the structure has no time, but a template's is the current time.
* **A legacy datetime format with `%e` can only be used to deserialise if `%e` is last.**
* **`CBORStructure` is JSON for a point, but a string of JSON at port level.**
* **`MustOverridePTMEntries` drops the points that `OverridesCreateNewPTMEntries` created**, because only points that already existed are marked as overridden. This is also how it worked in 1.11.0.
* **Lua `key()` can't return `nil`**, and a key has to be static unless `KeyClashDetection` is `DYNAMIC`.
* **Some payloads have no text form** (`DoubleBitBinary`, command events, ...), so a template gives `<no_string_representation>`.

## Roadmap

This is a description of the direction, not of anything that is implemented yet. Everything above continues to be correct until it's said otherwise in the release notes.

The aim is to make this tooling the common way for payload-agnostic ports (Kafka, MQTT, web APIs from Lua ports, and so on) to translate events, so that a port doesn't need its own serialisation code. Two use cases drive the design:

* **Dynamic operating envelopes (DOEs) as IEEE 1815.2 schedules over DNP3.** A DOE message (JSON, from Kafka for example) becomes the ordered writes that create and enable schedules in a DNP3 outstation, which is what `ExampleConfig/Kafka-DOE-DNP3` does today with a Lua script. It needs one message to become many ordered events, and logic that no fixed mapping can describe (so Lua stays the right tool for it), and it benefits from a translator that can pace its own output, for example publishing each write after the outstation has accepted the one before. The other direction, building a DOE message from events (where one item of the message is made from several events), is also in view.
* **Sparkplug B**, as an option of a generic MQTT port, so that there is one MQTT implementation and one set of serialisers to maintain. It needs protobuf messages built from a schema that is read when the port starts, many events batched into one message, values that the port supplies for each message (a sequence number), different layouts for birth and data messages, and points that are identified by an alias or by a name.

In outline:

* **Named codecs, in a `Codecs` block.** A codec is a named definition with a `Type` (`Template`, `CBOR`, a new structured `JSON`, `Protobuf`, `Lua`, ...) and its own settings. Points and defaults refer to codecs by name for the payload and the key. Types are registered by name, so new ones (Avro, ...) can be added as optional libraries without changing the core.
* **One placeholder syntax and one field model.** All codecs use `<NAME>` placeholders (so a CBOR structure's `"INDEX"` becomes `"<INDEX>"`), with typed values (a `<PAYLOAD>` that is a whole value stays a number or boolean), conversions with a stated policy when a value doesn't fit, and `<POINT:name>`, a new `<DYN:name>` for per-message values that a port supplies (like a sequence number), `<NOW>` and `<UUID>`.
* **Free structure.** A codec can describe a message with an *envelope* and a repeating *item*, with any nesting inside, conditional parts (`Switch` on the event type or a point field), reusable fragments, and named *variants* (like Sparkplug's birth and data messages) that a port selects. That covers batching many events into one message.
* **Protobuf**, with the schema loaded when the port starts from a compiled descriptor file (no code generation), as an optional library. A built-in **Sparkplug B** preset is planned.
* **Alternative ways to identify a point** from the message payload, in priority order (like an alias first, then a name).
* **An asynchronous interface.** Serialisers and deserialisers deliver their results to an output, instead of returning them. Stateful ones, such as Lua, run on their own strand with no locks, and can send messages when they like (after a timer, or once a control arrives). This replaces the `nil` return to defer a message, and lets a Lua deserialiser pace events. The C API gets callbacks to match.
* **CBOR is redesigned**, not preserved. Nothing uses CBOR translation yet, so the quirks described above (indefinite-length arrays, the choice of float size, text-only map keys, an in-order exact-shape reader, a required payload, a timestamp of 0 when missing) are not carried over: the new codec writes definite-length items, reads maps by key (in any order, ignoring extra members), treats the payload as optional, and defaults a missing timestamp to now, like the other codecs.
* **Dates and times use chrono patterns only** in translation: `DateTimeOptions` replaces `DateTimeFormat` and `DateTimeIsUTC`, and the legacy `%e` is not carried over, because `%S` already has the milliseconds (so a legacy format like `%Y-%m-%dT%H:%M:%S.%eZ` in UTC becomes `%Y-%m-%dT%H:%M:%SZ`, and writes the same text). The default becomes RFC 3339 in UTC. The other ports aren't affected.
* **Breaking changes.** The old keys (`TranslationMethod`, `DefaultTemplate`, `DefaultCBORStructure`, `DefaultLua`, `DefaultKey*`, and the per-point equivalents) are replaced. There's no compatibility mode: a config that uses them gets an error that says what to change, and the new reference has a migration guide.

The detail is in:

* [Design/PayloadSerialisation/TranslationConfig_v2.md](../../../Design/PayloadSerialisation/TranslationConfig_v2.md): the proposed configuration reference, with a migration guide from the options above.
* [Design/PayloadSerialisation/Plan.md](../../../Design/PayloadSerialisation/Plan.md): the design discussion, decisions and implementation phases.
