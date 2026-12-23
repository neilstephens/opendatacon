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

/*
 *
 * Version is "major.minor".
 * A library can be loaded by a host if the major versions are equal, and the library's minor
 * version is not greater than the host's.
 *   - minor is bumped for backward compatible additions (eg. new C_ODC_HostAPI members,
 *     which are only ever appended to the end of the struct)
 *   - major is bumped when structs change, something is removed, reordered or changes signature
 *
 * Vesion 2.0:
 *      - Supports port or transform; C plugins (user interfaces) are gone: they were never fully supported.
 *      - Transform event callback pattern changed to match port event status callbacks
 *      - More consistent C_<Enum>_<Value> names.
 *      - The datetime functions take C_DateTimeOptions instead of a format string.
 *      - A port can translate: the host builds the engine from the port's config, and the port gets the results in
 *        odc_port_serialised() and odc_port_deserialised(). Every call into a port or transform runs on its strand.
 *
 */
#define ODC_C_API_VERSION "2.0"

/* -------------------------------------------------------------------- */
/*  Mandatory: C module returns which API version it was built against. */
/* -------------------------------------------------------------------- */
const char* odc_c_api_version(void);

/* -------------------------------------------------------------------- */
/* Optional: C module version, for display in the version UI command.   */
/* -------------------------------------------------------------------- */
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

/* -------------------------------------------------------------------- */
/* Log levels — values match spdlog::level_enum                         */
/* -------------------------------------------------------------------- */
enum C_LogLevel
{
	C_LogLevel_Trace    = 0,
	C_LogLevel_Debug    = 1,
	C_LogLevel_Info     = 2,
	C_LogLevel_Warn     = 3,
	C_LogLevel_Error    = 4,
	C_LogLevel_Critical = 5,
	C_LogLevel_Off      = 6
};

/* Convenience log macros for native C modules.
 * These assume the module stores its host API vtable pointer as 'odc'
 * (the conventional name set by odc_library_init).  A module that uses a
 * different variable name can define its own equivalents. */
#define odc_LogTrace(inst, msg)    odc->log((inst), C_LogLevel_Trace,    (msg))
#define odc_LogDebug(inst, msg)    odc->log((inst), C_LogLevel_Debug,    (msg))
#define odc_LogInfo(inst, msg)     odc->log((inst), C_LogLevel_Info,     (msg))
#define odc_LogWarn(inst, msg)     odc->log((inst), C_LogLevel_Warn,     (msg))
#define odc_LogError(inst, msg)    odc->log((inst), C_LogLevel_Error,    (msg))
#define odc_LogCritical(inst, msg) odc->log((inst), C_LogLevel_Critical, (msg))

/* --------------------------------------------------------------------------------------------------- */
/* Bit flags — values match odc::QualityFlags (the quality of an event is a uint16_t bitmask of these) */
/* --------------------------------------------------------------------------------------------------- */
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

/* -------------------------------------------------------------------- */
/* Tagged union covering every EventType payload.                       */
/* The tag is the C_EventType stored in C_EventInfo.event_type.         */
/* -------------------------------------------------------------------- */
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
	int connect_state; /* C_ConnectState */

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

/* To make an event: struct C_EventInfo evt = C_EVENT_INFO_INIT; then set what it has */
#define C_EVENT_INFO_INIT { 0, 0, 0, 0, NULL, { 0 }\
}

/* Opaque status callback handle, passed to odc_port_event().
   Invoke exactly once via invoke_status_callback(); it is then released and zeroed. */
typedef struct C_StatusCallback C_StatusCallback;

/* Status/timer callback. status: a C_CommandStatus. handle: the caller's context pointer. */
typedef void (*C_StatusCallbackFunc_t)(uint8_t status, void* handle);

/* Opaque pass callback handle, passed to odc_transform_event().
   Invoke exactly once via invoke_pass_callback(); it is then released and zeroed. */
typedef struct C_PassCallback C_PassCallback;

/* Repeating timer callback: returns ms until the next call, or negative to stop. */
typedef int64_t (*C_RepeatingCallbackFunc_t)(void* handle);

/* ------------------------------------------------------------------- */
/*  Translation: (de)serialisation of events to/from keyed messages    */
/*  (a port's results go to its odc_port_serialised() and              */
/*  odc_port_deserialised())                                           */
/* ------------------------------------------------------------------- */

/* translation_deserialise() results */
enum C_TranslationResult
{
	C_TranslationResult_Ok      = 0, /* the events (or an error) go to odc_port_deserialised() (or odc_port_translation_error()) */
	C_TranslationResult_NoMatch = 1  /* no deserialiser for the channel/key */
};

/* A per-message value for <DYN:name> placeholders */
enum C_DynamicValueType
{
	C_DynamicValueType_Bool = 1,
	C_DynamicValueType_Int  = 2,
	C_DynamicValueType_UInt = 3,
	C_DynamicValueType_Double = 4,
	C_DynamicValueType_Text = 5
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

/* A serialised message. Only valid for the call to odc_port_serialised(). */
struct C_TranslationMessage
{
	const char* channel; /* eg. topic. NUL terminated */
	const uint8_t* key;
	size_t key_size;
	const uint8_t* value;
	size_t value_size;
	const char* variant; /* NUL terminated, empty for the base layout */
	/* the translation_serialise() cookie of the source event (NULL if it came later, eg. from a script) */
	void* cookie;
};

/* Events from a message. Only valid for the call to odc_port_deserialised(). */
struct C_TranslationEvents
{
	/* the translation_deserialise() cookie of the source message (NULL if it came later, eg. from a script) */
	void* cookie;
	size_t event_count;
	/* in publish order; source_port and octet strings are borrowed */
	const struct C_EventInfo* events;
	/* the envelope's <DYN:> values */
	size_t dynamic_count;
	const struct C_DynamicValue* dynamic;
	/* NULL, or event_count callbacks (an entry is NULL if its result isn't wanted). Each non-NULL one MUST be invoked
	   exactly once via invoke_status_callback(), from any thread. The array is only valid for the call: copy the pointers. */
	C_StatusCallback* const* status_callbacks;
};

enum C_DateTimeFormatStyle
{
	C_DateTimeFormatStyle_Chrono = 0,
	C_DateTimeFormatStyle_Legacy = 1
};

enum C_DateTimeAmbiguous
{
	C_DateTimeAmbiguous_Reject   = 0,
	C_DateTimeAmbiguous_Earliest = 1,
	C_DateTimeAmbiguous_Latest   = 2
};

/* NULL options select UTC and RFC 3339. Functions return 0 on success, -1 on failure. */
struct C_DateTimeOptions
{
	const char* zone;
	const char* format;
	int style;     /* a C_DateTimeFormatStyle */
	int ambiguous; /* a C_DateTimeAmbiguous */
};

#define C_DATETIME_OPTIONS_INIT { NULL, NULL, C_DateTimeFormatStyle_Chrono, C_DateTimeAmbiguous_Reject }

/* ------------------------------------------------------------------- */
/*  Host API vtable                                                    */
/*  Populated by the host (CAPI) and passed to each library via        */
/*  odc_library_init().  Module code calls host services through this  */
/*  struct; no link-time dependency on the host binary is required.    */
/*  inst is the pointer that the library's odc_<kind>_create() made.   */
/*  Functions are safe to call from any thread, unless it says not.    */
/* ------------------------------------------------------------------- */
struct C_ODC_HostAPI
{

	/* ---- Any kind of module ---- */

	/* Log a message.  level: a C_LogLevel. */
	void (*log)(void* inst, int level, const char* message);

	/* Returns non-zero if the given log level will produce output. */
	int (*should_log)(void* inst, int level);

	/* Retrieve the full resolved config JSON of an instance (what odc_<kind>_create() was given).
	   Returned string is owned by the host; valid for the instance's lifetime. */
	const char* (*get_config_json)(void* inst);

	/* One-shot timer; returns a handle or NULL on error. callback gets C_CommandStatus_SUCCESS, in order with the instance's other calls. */
	void* (*ms_timer_callback)(void* inst, uint64_t ms,
		C_StatusCallbackFunc_t callback, void* handle);

	/* Cancel a timer created by ms_timer_callback() or ms_repeating_callback(). */
	void (*cancel_timer)(void* timer_handle);

	/* Repeating timer; returns a handle. */
	void* (*ms_repeating_callback)(void* inst, uint64_t initial_ms,
		C_RepeatingCallbackFunc_t callback, void* handle);

	/* ---- Ports ---- */

	/* Publish an event from this port to all subscribers. callback (can be NULL) gets the status. */
	void (*publish_event)(void* inst, const struct C_EventInfo* event,
		C_StatusCallbackFunc_t callback, void* handle);

	/* Publish a connection-state change: a C_ConnectState. */
	void (*publish_connect_state)(void* inst, int state);

	/* Returns non-zero if the port has at least one event subscriber. */
	int (*in_demand)(void* inst);

	/* Invoke a status callback (once only); nulls *cb. */
	void (*invoke_status_callback)(C_StatusCallback** cb, uint8_t status);

	/* ---- Transforms ---- */

	/* Invoke a pass callback (once only); nulls *cb. The event is copied; NULL drops it. */
	void (*invoke_pass_callback)(C_PassCallback** cb, const struct C_EventInfo* event);

	/* ---- Utilities ---- */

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
	const char* (*connect_state_to_string)(int state);
	int (*quality_flags_to_string)(uint16_t flags, char* buf, size_t buflen);

	/* ---- Translation ----
	   A port whose config has a "PointTranslationMap" or "DefaultPayloadCodec" has an engine, which the host builds before
	   odc_port_build() and drains and destroys. A port with an engine must export odc_port_serialised() and/or
	   odc_port_deserialised(). These functions fail if the port has no engine. */

	/* Returns non-zero if the event's point is in the port's point map. */
	int (*translation_is_mapped)(void* inst,
		const struct C_EventInfo* event, const char* sender_name);

	/* 0..n messages go to odc_port_serialised(), now or later. dynamic and variant can be NULL.
	   cookie comes back in those messages. Returns 0 if taken, else non-zero (see translation_last_error()). */
	int (*translation_serialise)(void* inst,
		const struct C_EventInfo* event, const char* sender_name,
		const struct C_DynamicValue* dynamic, size_t dynamic_count,
		const char* variant, void* cookie);

	/* The events go to odc_port_deserialised() (or an error to odc_port_translation_error()), now or later.
	   The key's point is ignored if the message holds more than one event. Returns a C_TranslationResult. */
	int (*translation_deserialise)(void* inst,
		const char* channel,
		const uint8_t* key, size_t key_size,
		const uint8_t* value, size_t value_size,
		const char* variant, void* cookie);

	/* Ask codecs that hold events back to emit them */
	void (*translation_flush)(void* inst);

	/* The engine's channels (eg. topics): the default and any per-point. Strings are owned by the engine. */
	size_t (*translation_channel_count)(void* inst);
	const char* (*translation_channel)(void* inst, size_t index);

	/* Error of the calling thread's last failed translation call (empty if none). Never NULL. */
	const char* (*translation_last_error)(void);
};

/* Optional. Called once by the host after it loads the library, before any odc_<kind>_create().
   It provides the host API vtable, so the library has no link-time dependency on the host. */
void odc_library_init(struct C_ODC_HostAPI* odc_host_api);

/* ------------------------------------------------------------------ */
/*  Mandatory functions for implementing a port type                  */
/* ------------------------------------------------------------------ */

/* Create an instance. Returns the library's own per-instance state, as an opaque pointer that the host uses as the key for host calls. */
void* odc_port_create(const char* type, const char* name, const char* config_json);

/* Destroy an instance created by odc_port_create(). */
void odc_port_destroy(void* inst);

/* Build/initialise the port (parse config, open sockets, etc.). */
void odc_port_build(void* inst);

void odc_port_enable(void* inst);
void odc_port_disable(void* inst);

/* Receive an event from other ports. cb MUST be invoked exactly once via invoke_status_callback(&cb, status)
   (SUCCESS if there's nothing to report); *cb is then nulled. */
void odc_port_event(void* inst,
	const struct C_EventInfo* event,
	const char* sender,
	C_StatusCallback* cb);

/* Required for a port with an engine, for the direction(s) it translates. Called on the port's strand, never inside the call that caused them. */

/* A message that the engine made: send it. */
void odc_port_serialised(void* inst, const struct C_TranslationMessage* message);

/* Publish the events with publish_event(). If events->status_callbacks isn't NULL, pass each one to the publish callback (or invoke it with the status). */
void odc_port_deserialised(void* inst, const struct C_TranslationEvents* events);

/* Optional. Serialising or reading failed; the host has logged it. */
void odc_port_translation_error(void* inst, const char* error);

/* Optional: JSON strings allocated with malloc/strdup; the host releases them with odc_port_free_string() */
const char* odc_port_stats_json(void* inst);
const char* odc_port_state_json(void* inst);
const char* odc_port_status_json(void* inst);
void        odc_port_free_string(const char* str);

/* ------------------------------------------------------------------ */
/*  Transform                                                         */
/* ------------------------------------------------------------------ */

/* As odc_port_create(), for a "Transforms" entry of a connector (config_json is its Parameters) */
void* odc_transform_create(const char* type, const char* name, const char* config_json);
void  odc_transform_destroy(void* inst);
void  odc_transform_enable(void* inst);
void  odc_transform_disable(void* inst);

/* cb MUST be invoked exactly once, via invoke_pass_callback(&cb, event), to pass the (possibly modified) event
   downstream, or with a NULL event to drop it. It can be invoked later, from any thread. *cb is then nulled. */
void odc_transform_event(void* inst,
	const struct C_EventInfo* event,
	C_PassCallback* cb);

#ifdef __cplusplus
}
#endif

#endif /* ODC_C_API_H */
