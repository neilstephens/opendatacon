/*	opendatacon
 *
 *	Copyright (c) 2014:
 *
 *		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
 *		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
 *
 *	Licensed under the Apache License, Version 2.0 (the "License");
 *	you may not use this file except in compliance with the License.
 *	You may obtain a copy of the License at
 *
 *		http://www.apache.org/licenses/LICENSE-2.0
 *
 *	Unless required by applicable law or agreed to in writing, software
 *	distributed under the License is distributed on an "AS IS" BASIS,
 *	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *	See the License for the specific language governing permissions and
 *	limitations under the License.
 */
/*
 * odc_c_api.h
 *
 *  Author: Neil Stephens
 */

#ifndef ODC_C_API_H
#define ODC_C_API_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Version is "major.minor".
   A library can be loaded by a host if the major versions are equal, and the library's minor
   version is not greater than the host's.
     - minor is bumped for backward compatible additions (eg. new C_ODC_HostAPI members,
       which are only ever appended to the end of the struct)
     - major is bumped when something is removed, reordered or changes signature
   2.0: the datetime functions take C_DateTimeOptions instead of a format string. The translation functions have callbacks
        for their results (and a variant for each message): translation_create() takes the callbacks, and translation_feed(),
        translation_feed_payload(), translation_flush() and translation_drain() replace the serialise and deserialise functions */
#define ODC_C_API_VERSION "2.0"
/* ------------------------------------------------------------------ */
/*  Version detection                                                 */
/*  If a shared library exports this symbol, the loader treats it     */
/*  as a C API library and creates the appropriate C++ wrapper.       */
/* ------------------------------------------------------------------ */
const char* odc_c_api_version(void);

/* Optional module release version, for display in the version UI command.
   If omitted (or if it returns NULL), the host reports "unknown".
   The returned string must remain valid while the library is loaded. */
const char* odc_module_version(void);

/* ------------------------------------------------------------------ */
/*  Enums — values pinned to match odc::EventType etc.                */
/* ------------------------------------------------------------------ */
enum C_EventType
{
	C_EventType_Binary                  = 1,
	C_EventType_DoubleBitBinary         = 2,
	C_EventType_Analog                  = 3,
	C_EventType_Counter                 = 4,
	C_EventType_FrozenCounter           = 5,
	C_EventType_BinaryOutputStatus      = 6,
	C_EventType_AnalogOutputStatus      = 7,
	C_EventType_BinaryCommandEvent      = 8,
	C_EventType_AnalogCommandEvent      = 9,
	C_EventType_OctetString             = 10,
	C_EventType_TimeAndInterval         = 11,
	C_EventType_SecurityStat            = 12,
	C_EventType_ControlRelayOutputBlock = 16,
	C_EventType_AnalogOutputInt16       = 17,
	C_EventType_AnalogOutputInt32       = 18,
	C_EventType_AnalogOutputFloat32     = 19,
	C_EventType_AnalogOutputDouble64    = 20,
	C_EventType_TimeSync                = 22,
	C_EventType_BinaryQuality           = 24,
	C_EventType_DoubleBitBinaryQuality  = 25,
	C_EventType_AnalogQuality           = 26,
	C_EventType_CounterQuality          = 27,
	C_EventType_BinaryOutputStatusQuality = 28,
	C_EventType_FrozenCounterQuality    = 29,
	C_EventType_AnalogOutputStatusQuality = 30,
	C_EventType_OctetStringQuality      = 31,
	C_EventType_FileAuth                = 34,
	C_EventType_FileCommand             = 35,
	C_EventType_FileCommandStatus       = 36,
	C_EventType_FileTransport           = 37,
	C_EventType_FileTransportStatus     = 38,
	C_EventType_FileDescriptor          = 39,
	C_EventType_FileSpecString          = 40,
	C_EventType_ConnectState            = 44
};

enum C_CommandStatus
{
	C_CommandStatus_SUCCESS               = 0,
	C_CommandStatus_TIMEOUT               = 1,
	C_CommandStatus_NO_SELECT             = 2,
	C_CommandStatus_FORMAT_ERROR          = 3,
	C_CommandStatus_NOT_SUPPORTED         = 4,
	C_CommandStatus_ALREADY_ACTIVE        = 5,
	C_CommandStatus_HARDWARE_ERROR        = 6,
	C_CommandStatus_LOCAL                 = 7,
	C_CommandStatus_TOO_MANY_OPS          = 8,
	C_CommandStatus_NOT_AUTHORIZED        = 9,
	C_CommandStatus_AUTOMATION_INHIBIT    = 10,
	C_CommandStatus_PROCESSING_LIMITED    = 11,
	C_CommandStatus_OUT_OF_RANGE          = 12,
	C_CommandStatus_DOWNSTREAM_LOCAL      = 13,
	C_CommandStatus_ALREADY_COMPLETE      = 14,
	C_CommandStatus_BLOCKED               = 15,
	C_CommandStatus_CANCELLED             = 16,
	C_CommandStatus_BLOCKED_OTHER_MASTER  = 17,
	C_CommandStatus_DOWNSTREAM_FAIL       = 18,
	C_CommandStatus_NON_PARTICIPATING     = 126,
	C_CommandStatus_UNDEFINED             = 127
};

enum C_ControlCode
{
	C_ControlCode_NUL            = 1,
	C_ControlCode_PULSE_ON       = 3,
	C_ControlCode_PULSE_OFF      = 5,
	C_ControlCode_LATCH_ON       = 7,
	C_ControlCode_LATCH_OFF      = 9,
	C_ControlCode_CLOSE_PULSE_ON = 11,
	C_ControlCode_TRIP_PULSE_ON  = 13,
	C_ControlCode_UNDEFINED      = 15
};

enum C_ConnectState
{
	C_ConnectState_PORT_UP      = 0,
	C_ConnectState_CONNECTED    = 1,
	C_ConnectState_DISCONNECTED = 2,
	C_ConnectState_PORT_DOWN    = 3,
	C_ConnectState_UNDEFINED    = 4
};

/* Log levels — integer values match spdlog::level_enum                     */
#define C_LOG_LEVEL_TRACE     0
#define C_LOG_LEVEL_DEBUG     1
#define C_LOG_LEVEL_INFO      2
#define C_LOG_LEVEL_WARN      3
#define C_LOG_LEVEL_ERROR     4
#define C_LOG_LEVEL_CRITICAL  5
#define C_LOG_LEVEL_OFF       6

/* Convenience log macros for native C ports.
 * These assume the port stores its host API vtable pointer as 'odc'
 * (the conventional name set by odc_library_init).  A port that uses a
 * different variable name can define its own equivalents. */
#define odc_LogTrace(inst, msg)    odc->log((inst), C_LOG_LEVEL_TRACE,    (msg))
#define odc_LogDebug(inst, msg)    odc->log((inst), C_LOG_LEVEL_DEBUG,    (msg))
#define odc_LogInfo(inst, msg)     odc->log((inst), C_LOG_LEVEL_INFO,     (msg))
#define odc_LogWarn(inst, msg)     odc->log((inst), C_LOG_LEVEL_WARN,     (msg))
#define odc_LogError(inst, msg)    odc->log((inst), C_LOG_LEVEL_ERROR,    (msg))
#define odc_LogCritical(inst, msg) odc->log((inst), C_LOG_LEVEL_CRITICAL, (msg))

/* Bit flags — values match odc::QualityFlags */
enum C_QualityFlags
{
	C_QualityFlags_NONE          = 0,
	C_QualityFlags_ONLINE        = 1,
	C_QualityFlags_RESTART       = 2,
	C_QualityFlags_COMM_LOST     = 4,
	C_QualityFlags_REMOTE_FORCED = 8,
	C_QualityFlags_LOCAL_FORCED  = 16,
	C_QualityFlags_OVERRANGE     = 32,
	C_QualityFlags_REFERENCE_ERR = 64,
	C_QualityFlags_ROLLOVER      = 128,
	C_QualityFlags_DISCONTINUITY = 256,
	C_QualityFlags_CHATTER_FILTER = 512
};

/* ------------------------------------------------------------------ */
/*  Structs                                                           */
/* ------------------------------------------------------------------ */

struct C_ControlRelayOutputBlock
{
	uint8_t function_code; /* C_ControlCode */
	uint8_t count;
	uint32_t on_time_ms;
	uint32_t off_time_ms;
	uint8_t status; /* C_CommandStatus */
};

/* Tagged union covering every EventType payload.
   The tag is the C_EventType stored in C_EventInfo.event_type. */
union C_Payload
{
	/* Binary, BinaryOutputStatus */
	uint8_t binary_val;

	/* DoubleBitBinary */
	struct { uint8_t a; uint8_t b; } dbb_val;

	/* Analog, AnalogOutputStatus */
	double analog_val;

	/* Counter, FrozenCounter */
	uint32_t counter_val;

	/* BinaryCommandEvent, AnalogCommandEvent */
	uint8_t cmd_status; /* C_CommandStatus */

	/* OctetString — borrowed pointer, valid only during callback */
	struct { const uint8_t* data; size_t size; } octet_string;

	/* TimeAndInterval */
	struct { uint64_t time; uint32_t interval; uint8_t sequence; } tai;

	/* SecurityStat */
	struct { uint16_t assoc_id; uint32_t stat; } security_stat;

	/* ControlRelayOutputBlock */
	struct C_ControlRelayOutputBlock crob;

	/* AnalogOutputInt16 */
	struct { int16_t value; uint8_t status; } ao16;

	/* AnalogOutputInt32 */
	struct { int32_t value; uint8_t status; } ao32;

	/* AnalogOutputFloat32 */
	struct { float value; uint8_t status; } aof32;

	/* AnalogOutputDouble64 */
	struct { double value; uint8_t status; } aod64;

	/* Quality event types: BinaryQuality, DoubleBitBinaryQuality, etc. */
	uint16_t quality_val; /* C_QualityFlags */

	/* ConnectState */
	uint8_t connect_state; /* C_ConnectState */

	/* TimeSync */
	struct { uint64_t abs_time_ms; int64_t sys_offset_ms; } time_sync;

	/* Stub types (File*, Reserved*) — not commonly used */
	uint8_t stub;
};

struct C_EventInfo
{
	uint8_t event_type; /* C_EventType */
	size_t index;
	uint64_t timestamp;      /* ms since epoch */
	uint16_t quality;        /* C_QualityFlags bitmask */
	const char* source_port; /* borrowed, valid during callback */
	union C_Payload payload;
};

/* Opaque status callback handle.
   Created by the C++ wrapper, passed to C code in odc_port_event().
   Must be invoked exactly once via odc_InvokeStatusCallback(),
   then it is released and zeroed. */
typedef struct C_StatusCallback C_StatusCallback;

/* Function pointer for status/timer callbacks.
   status: a C_CommandStatus value.
   handle: user-provided context pointer (passed through from the caller). */
typedef void (*C_StatusCallbackFunc_t)(uint8_t status, void* handle);

/* Opaque pass context for transforms.
   Created by the C++ wrapper, passed to C code in odc_transform_event(). */
typedef struct C_PassContext C_PassContext;

/* ------------------------------------------------------------------- */
/*  Host API vtable                                                    */
/*  Populated by the host (CAPI) and passed to each library via       */
/*  odc_library_init().  Port code calls host services through this   */
/*  struct; no link-time dependency on the host binary is required.   */
/* ------------------------------------------------------------------- */

/* Callback for repeating timers — return ms to wait before next call, or
   a negative value to stop the repetition. */
typedef int64_t (*C_RepeatingCallbackFunc_t)(void* handle);

/* ------------------------------------------------------------------- */
/*  Translation: (de)serialisation of events to/from keyed messages    */
/*  (the results go to callbacks)                                      */
/* ------------------------------------------------------------------- */

/* Opaque translation engine. Created by translation_create(). */
typedef struct C_TranslationEngine C_TranslationEngine;

/* Which direction(s) an engine is built for (translation_create direction argument) */
enum C_TranslationDirection
{
	C_TRANSLATION_FORWARD = 1, /* events -> messages (producing) */
	C_TRANSLATION_REVERSE = 2, /* messages -> events (consuming) */
	C_TRANSLATION_BOTH    = 3
};

/* translation_feed_payload() results */
enum C_TranslationResult
{
	C_TRANSLATION_OK       = 0, /* the events (or an error) go to the callbacks */
	C_TRANSLATION_NO_MATCH = 1  /* no deserialiser for the channel/key */
};

/* A value that the port gives with each event, for the <DYN:name> placeholders (and that comes back
   with events that have them in their message) */
enum C_DynamicValueType
{
	C_DYNAMIC_BOOL   = 1,
	C_DYNAMIC_INT    = 2,
	C_DYNAMIC_UINT   = 3,
	C_DYNAMIC_DOUBLE = 4,
	C_DYNAMIC_TEXT   = 5
};
struct C_DynamicValue
{
	const char* name;
	int type; /* a C_DynamicValueType */
	union
	{
		int boolean;
		int64_t integer;
		uint64_t unsigned_integer;
		double real;
		const char* text;
	} value;
};

/* A message that a serialiser made. Everything in it is only good for the call to the callback. */
struct C_TranslationMessage
{
	const char* channel; /* eg. topic. NUL terminated */
	const uint8_t* key;
	size_t key_size;
	const uint8_t* value;
	size_t value_size;
	const char* variant; /* NUL terminated, empty for the base layout */
	/* the cookie that was given to translation_feed() for the event this is from (NULL if it came later, from a script, say) */
	void* cookie;
};

/* The events from a message. Only good for the call to the callback. */
struct C_TranslationEvents
{
	/* the cookie that was given to translation_feed_payload() for the message these are from (NULL if they came later, from a script, say) */
	void* cookie;
	size_t event_count;
	/* the events, in the order to publish them. An event's source_port and any octet string are borrowed. */
	const struct C_EventInfo* events;
	/* the <DYN:> values that the message had at the envelope level */
	size_t dynamic_count;
	const struct C_DynamicValue* dynamic;
	/* NULL unless a codec wants the result of publishing these events (a script that waits for a command's result). Otherwise event_count
	   status callbacks, one for each event (NULL for an event whose result isn't wanted). Like the cb of odc_port_event(): a non-NULL one MUST be
	   invoked exactly once via invoke_status_callback(), any time, from any thread. The array is only good for the call: copy the pointers. */
	C_StatusCallback* const* status_callbacks;
};

/* Where the results of an engine go. They can be called at any time, from any thread, and at the same time:
   a script can emit when a timer fires. translation_destroy() makes sure that none is called after it returns
   (so don't call it from a callback). Any of the callbacks can be NULL if the engine's direction doesn't need it. */
struct C_TranslationCallbacks
{
	size_t struct_size; /* sizeof(struct C_TranslationCallbacks) */
	void* user;
	void (*message)(void* user, const struct C_TranslationMessage* message);
	void (*events)(void* user, const struct C_TranslationEvents* events);
	/* an input failed: its message couldn't be read, or its event couldn't be written */
	void (*error)(void* user, const char* error);
};

enum C_DateTimeFormatStyle
{
	C_DATETIME_CHRONO = 0,
	C_DATETIME_LEGACY = 1
};

enum C_DateTimeAmbiguous
{
	C_DATETIME_REJECT = 0,
	C_DATETIME_EARLIEST = 1,
	C_DATETIME_LATEST = 2
};

/* NULL options select UTC and RFC 3339. Functions return 0 on success, -1 on failure. */
struct C_DateTimeOptions
{
	size_t struct_size;
	const char* zone;
	const char* format;
	int style;
	int ambiguous;
};

#define C_DATETIME_OPTIONS_INIT { sizeof(struct C_DateTimeOptions), NULL, NULL, C_DATETIME_CHRONO, C_DATETIME_REJECT }

/* A conversion that a library adds, for a field's "$As" (see the translation guide). It's global, and a name that's taken is an error.
   A conversion has to be pure, because its callbacks can be called from any thread at the same time. */
enum C_ValueType
{
	C_VALUE_NULL   = 0,
	C_VALUE_BOOL   = 1,
	C_VALUE_INT    = 2,
	C_VALUE_UINT   = 3,
	C_VALUE_DOUBLE = 4,
	C_VALUE_TEXT   = 5, /* the text of an event type, quality or other enumerated value too */
	C_VALUE_BYTES  = 6,
	C_VALUE_TIME   = 7 /* ms since the epoch, in unsigned_integer */
};
struct C_Value
{
	int type; /* a C_ValueType */
	union
	{
		int boolean;
		int64_t integer;
		uint64_t unsigned_integer;
		double real;
		struct
		{
			const char* data; /* size is the length: text is NUL terminated as well, but it can have NULs in it */
			size_t size;
		} bytes;
	} value;
};

/* Where write() and read() put what they make. A conversion calls set_value() at most once, or set_error() and returns non-zero. */
struct C_ConversionResult
{
	void* ctx;
	void (*set_value)(void* ctx, const struct C_Value* value); /* text and bytes are copied */
	void (*set_error)(void* ctx, const char* message);
};

struct C_ConversionType
{
	size_t struct_size; /* sizeof(struct C_ConversionType) */
	void* user;
	/* Called when a config uses the conversion. options_json has the other members of the field ("Factor", ...), as an object.
	   Returns the state for write() and read(), or NULL after writing the reason to error. */
	void* (*compile)(void* user, const char* options_json, char* error, size_t error_size);
	void (*free_state)(void* state);
	/* event to message, and message to event (NULL if it can't be read).
	   Return 0 for success, 1 for a value that's out of range (the field's OnRangeError says what happens), or another number for a failure. */
	int (*write)(void* state, const struct C_Value* in, const struct C_ConversionResult* result);
	int (*read)(void* state, const struct C_Value* in, const struct C_ConversionResult* result);
};

struct C_ODC_HostAPI
{
	/* Invoke a status callback exactly once (then nulls *cb). */
	void (*invoke_status_callback)(C_StatusCallback** cb, uint8_t status);

	/* Publish an event from this port to all subscribers. */
	void (*publish_event)(void* inst, const struct C_EventInfo* event,
		C_StatusCallbackFunc_t callback, void* handle);

	/* Publish a connection-state change. */
	void (*publish_connect_state)(void* inst, int state);

	/* Retrieve the full resolved config JSON for a port instance.
	   Returned string is owned by the host; valid for the port's lifetime. */
	const char* (*get_config_json)(void* inst);

	/* Log a message.  level: C_LOG_LEVEL_TRACE etc. */
	void (*log)(void* inst, uint8_t level, const char* message);

	/* Returns non-zero if the given log level will produce output. */
	int (*should_log)(void* inst, uint8_t level);

	/* Schedule a one-shot timer; returns opaque handle or NULL on error.
	   Cancel with cancel_timer(). */
	void* (*ms_timer_callback)(void* inst, uint64_t ms,
		C_StatusCallbackFunc_t callback, void* handle);

	/* Cancel a timer created by ms_timer_callback(). */
	void (*cancel_timer)(void* timer_handle);

	/* Schedule a repeating timer; returns opaque handle.
	   Cancel with cancel_timer(). */
	void* (*ms_repeating_callback)(void* inst, uint64_t initial_ms,
		C_RepeatingCallbackFunc_t callback, void* handle);

	/* Returns non-zero if the port has at least one event subscriber. */
	int (*in_demand)(void* inst);

	/* Current time as milliseconds since the Unix epoch. */
	uint64_t (*ms_since_epoch)(void);

	/* Convert ms-since-epoch to a datetime string. */
	int (*ms_since_epoch_to_datetime)(uint64_t ms, const struct C_DateTimeOptions* options, char* buf, size_t buflen);

	/* Parse a datetime string to ms-since-epoch. */
	int (*datetime_to_ms_since_epoch)(const char* datetime, const struct C_DateTimeOptions* options, uint64_t* out_ms);

	/* Binary → hex string. */
	size_t (*string2hex)(const uint8_t* data, size_t len,
		char* buf, size_t buflen);

	/* Hex string → binary. */
	int (*hex2string)(const char* hex, uint8_t* buf, size_t buflen);

	/* Write the canonical working-directory path into buf. */
	int (*get_working_dir)(char* buf, size_t buflen);

	/* Write the opendatacon executable directory into buf. */
	int (*get_executable_dir)(char* buf, size_t buflen);

	/* Spawn a detached process (no pipes). */
	int64_t (*spawn_detached)(const char* cmd, const char* const* argv);

	/* Spawn a process with stdin/stdout/stderr pipes. */
	int64_t (*spawn_attached)(const char* cmd, const char* const* argv,
		FILE** stdin_file, FILE** stdout_file, FILE** stderr_file);

	/* Send signal sig to process pid. */
	int (*kill_pid)(int64_t pid, int sig);

	/* Wait for process exit. */
	int (*wait_pid)(int64_t pid, int nohang, int* exit_code);

	/* Enum → string helpers. */
	const char* (*event_type_to_string)(uint8_t event_type);
	const char* (*command_status_to_string)(uint8_t status);
	const char* (*control_code_to_string)(uint8_t code);
	const char* (*connect_state_to_string)(uint8_t state);
	int (*quality_flags_to_string)(uint16_t flags, char* buf, size_t buflen);

	/* ---- Translation (C API 1.1, callbacks from 2.0) ----
	   An engine maps events to/from messages with a channel, key and value. It holds the
	   point map, and builds the codecs (Template, JSON, CBOR, Protobuf and Lua when the module that
	   has it is available). The results go to the callbacks that the engine is created with. */

	/* Create an engine. config_json is a JSON object with the same translation options and
	   "PointTranslationMap" as the KafkaPort (Codecs, DefaultPayloadCodec, DefaultKeyCodec,
	   KeyClashDetection, OctetStringFormat, DateTimeOptions, PointTranslationSource, etc.), plus "DefaultChannel".
	   A point map entry's channel is its "Channel" member.
	   direction: a C_TranslationDirection.
	   Returns NULL on error: see translation_last_error(). */
	C_TranslationEngine* (*translation_create)(const char* config_json, int direction, const struct C_TranslationCallbacks* callbacks);

	/* Destroy an engine created by translation_create(). No callback is called after it returns. */
	void (*translation_destroy)(C_TranslationEngine* engine);

	/* Returns non-zero if the event's point is in the engine's point map (forward engines). */
	int (*translation_is_mapped)(C_TranslationEngine* engine,
		const struct C_EventInfo* event, const char* sender_name);

	/* Feed an event to a forward engine. 0..n messages go to the message callback, now or later.
	   dynamic: values for <DYN:> placeholders (can be NULL). variant: which layout (NULL or "" for the base).
	   cookie comes back in the messages from this event. Returns 0 if the event was taken, otherwise
	   non-zero: see translation_last_error() */
	int (*translation_feed)(C_TranslationEngine* engine,
		const struct C_EventInfo* event, const char* sender_name,
		const struct C_DynamicValue* dynamic, size_t dynamic_count,
		const char* variant, void* cookie);

	/* Feed a message to a reverse engine. The events go to the events callback (an error to the error callback),
	   now or later. If the message holds more than one event, a key's point is ignored.
	   Returns a C_TranslationResult. */
	int (*translation_feed_payload)(C_TranslationEngine* engine,
		const char* channel,
		const uint8_t* key, size_t key_size,
		const uint8_t* value, size_t value_size,
		const char* variant, void* cookie);

	/* Ask the codecs that hold events back to emit them */
	void (*translation_flush)(C_TranslationEngine* engine);

	/* Flush, then call done(user) once everything fed has been processed and its callbacks made. Stop feeding first: done waits for nothing to be pending, so
	   input that keeps coming can postpone it indefinitely. done can be called from any thread, even
	   before this returns. A port does this in Disable(), and destroys the engine once done has been called: translation_destroy() drops what hasn't
	   been processed. Like the other callbacks, done can't call translation_destroy() itself: have it tell your own thread (a timer, say) to do it.
	   Nothing is called after translation_destroy() returns, done included. */
	void (*translation_drain)(C_TranslationEngine* engine, void (*done)(void* user), void* user);

	/* The channels (eg. topics to subscribe to) the engine knows about: the default and any per-point.
	   The strings are owned by the engine. */
	size_t (*translation_channel_count)(C_TranslationEngine* engine);
	const char* (*translation_channel)(C_TranslationEngine* engine, size_t index);

	/* A description of the error of the last translation call on the calling thread that failed (empty if it didn't). Never NULL. */
	const char* (*translation_last_error)(void);

	/* Add a conversion. Returns 0, or -1 if it can't be added: the name is taken, or an argument or the type isn't valid (translation_last_error() says which).
	   Call it from odc_translation_init(). */
	int (*register_conversion)(const char* name, const struct C_ConversionType* type);
};

/* ------------------------------------------------------------------ */
/*  Required exports from a C Port library                            */
/* ------------------------------------------------------------------ */

/* Called exactly once by the host immediately after dlopen/LoadLibrary,
   before any odc_port_create() calls.  Provides the host API vtable so
   the library has zero link-time symbol dependencies on the host. */
void odc_library_init(struct C_ODC_HostAPI* odc_host_api);

/* Optional, for a library that is named in the main config's "TranslationLibraries". Called after odc_library_init() (which can be
   absent), before any port is built, so that the library can add conversions. */
void odc_translation_init(void);

/* Create a port instance. Returns an opaque handle that is the C
   code's own per-instance state. The C++ side uses this same pointer
   as a lookup key for publish helpers.
   type and name are borrowed — copy if needed.
   type is the port type from the config (allows one library to
   handle multiple types). name is the port's unique name. */
void* odc_port_create(const char* type,
	const char* name);

/* Destroy a port instance created by odc_port_create(). */
void odc_port_destroy(void* inst);

/* Build/initialise the port (parse config, open sockets, etc.). */
void odc_port_build(void* inst);

void odc_port_enable(void* inst);
void odc_port_disable(void* inst);

/* Receive an event from other ports.
   cb is an opaque status callback handle. It MUST be invoked exactly
   once via odc_InvokeStatusCallback(&cb, status).
   After invocation, *cb is nulled.
   If C code does not need to report status, invoke with SUCCESS. */
void odc_port_event(void* inst,
	const struct C_EventInfo* event,
	const char* sender,
	C_StatusCallback* cb);

/* ------------------------------------------------------------------ */
/*  Optional exports from a C Port library — return JSON strings      */
/*  allocated by C (malloc/strdup). The C++ side will call            */
/*  odc_port_free_string() to release them.                           */
/* ------------------------------------------------------------------ */
const char* odc_port_stats_json(void* inst);
const char* odc_port_state_json(void* inst);
const char* odc_port_status_json(void* inst);
void        odc_port_free_string(const char* str);

/* ------------------------------------------------------------------ */
/*  Required exports from a C Transform library                       */
/* ------------------------------------------------------------------ */

void* odc_transform_create(const char* name, const char* params_json);
void  odc_transform_destroy(void* inst);
void  odc_transform_enable(void* inst);
void  odc_transform_disable(void* inst);

/* Transform an event. Call pass(pass_ctx, &event) to forward the
   (possibly modified) event downstream, or skip the call to drop it. */
void odc_transform_event(void* inst,
	struct C_EventInfo* event,
	C_PassContext* pass_ctx,
	void (*pass)(C_PassContext* ctx, struct C_EventInfo* evt));

/* ------------------------------------------------------------------ */
/*  Required exports from a C Plugin (IUI) library                    */
/* ------------------------------------------------------------------ */

void* odc_plugin_create(const char* name,
	const char* conf_filename,
	const char* conf_overrides_json);
void  odc_plugin_destroy(void* inst);
void  odc_plugin_build(void* inst);
void  odc_plugin_enable(void* inst);
void  odc_plugin_disable(void* inst);

#ifdef __cplusplus
}
#endif

#endif /* ODC_C_API_H */
