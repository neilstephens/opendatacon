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
   1.1: translation functions added to C_ODC_HostAPI
   1.2: datetime options added to C_ODC_HostAPI */
#define ODC_C_API_VERSION "1.2"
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
/*  (added in C API 1.1)                                               */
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

/* translation_deserialise() results */
enum C_TranslationResult
{
	C_TRANSLATION_OK       = 0,
	C_TRANSLATION_NO_MATCH = 1, /* no deserialiser for the channel/key */
	C_TRANSLATION_FAILED   = 2  /* a deserialiser was found, but it couldn't make an event */
};

/* translation_serialise() results other than 0 (success) and 1 (failure) */
enum C_TranslationSerialiseResult
{
	C_TRANSLATION_DEFERRED = 2 /* no message: the serialiser kept the event for a later one. Nothing to free */
};

/* A serialised message. Release with translation_free_message(). */
struct C_TranslationMessage
{
	char* channel; /* eg. topic. NUL terminated */
	uint8_t* key;
	size_t key_size;
	uint8_t* value;
	size_t value_size;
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

int odc_msSinceEpochToDateTimeEx(uint64_t ms, const struct C_DateTimeOptions* options, char* buf, size_t buflen);
int odc_DateTimeToMsSinceEpochEx(const char* datetime, const struct C_DateTimeOptions* options, uint64_t* out_ms);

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

	/* Convert ms-since-epoch to a datetime string (see odc_msSinceEpochToDateTime). */
	int (*ms_since_epoch_to_datetime)(uint64_t ms, const char* format,
		char* buf, size_t buflen);

	/* Parse a datetime string to ms-since-epoch. */
	int (*datetime_to_ms_since_epoch)(const char* datetime, const char* format,
		uint64_t* out_ms);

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

	/* ---- Translation (C API 1.1) ----
	   An engine maps events to/from messages with a channel, key and value. It holds the
	   point map, and builds the serialisers and deserialisers (Template, CBOR, and Lua when
	   a Lua-enabled module has made it available). */

	/* Create an engine. config_json is a JSON object with the same translation options and
	   "PointTranslationMap" as the KafkaPort (TranslationMethod, DefaultTemplate, DefaultCBORStructure,
	   DefaultKey, KeyTranslationMethod, DefaultKeyTemplate, KeyClashDetection, OctetStringFormat,
	   DateTimeFormat, PointTranslationSource, etc.), plus "DefaultChannel".
	   A point map entry's channel is its "Channel" member.
	   direction: a C_TranslationDirection.
	   Returns NULL on error: see translation_last_error(). */
	C_TranslationEngine* (*translation_create)(const char* config_json, int direction);

	/* Destroy an engine created by translation_create(). */
	void (*translation_destroy)(C_TranslationEngine* engine);

	/* Returns non-zero if the event's point is in the engine's point map (forward engines). */
	int (*translation_is_mapped)(C_TranslationEngine* engine,
		const struct C_EventInfo* event, const char* sender_name);

	/* Serialise an event to a message (forward engines). Returns 0 on success,
	   C_TRANSLATION_DEFERRED if the serialiser batches events and has no message yet,
	   otherwise non-zero: see translation_last_error().
	   Release the message with translation_free_message(). */
	int (*translation_serialise)(C_TranslationEngine* engine,
		const struct C_EventInfo* event, const char* sender_name,
		struct C_TranslationMessage* out_message);

	/* Release the memory in a message from translation_serialise(). */
	void (*translation_free_message)(struct C_TranslationMessage* message);

	/* Deserialise a message to an event (reverse engines). Returns a C_TranslationResult.
	   If the message holds more than one event, only the first is returned.
	   On C_TRANSLATION_OK, *out_event is filled in and *out_owner must be released with
	   translation_release_event(). *out_event's source_port and any octet string payload are
	   borrowed from the owner, so are valid until then. */
	int (*translation_deserialise)(C_TranslationEngine* engine,
		const char* channel,
		const uint8_t* key, size_t key_size,
		const uint8_t* value, size_t value_size,
		struct C_EventInfo* out_event, void** out_owner);

	/* Release what translation_deserialise() returned in out_owner. */
	void (*translation_release_event)(void* owner);

	/* The channels (eg. topics to subscribe to) the engine knows about: the default and any per-point.
	   The strings are owned by the engine. */
	size_t (*translation_channel_count)(C_TranslationEngine* engine);
	const char* (*translation_channel)(C_TranslationEngine* engine, size_t index);

	/* A description of the last translation error on the calling thread. Never NULL. */
	const char* (*translation_last_error)(void);

	int (*ms_since_epoch_to_datetime_ex)(uint64_t ms, const struct C_DateTimeOptions* options, char* buf, size_t buflen);
	int (*datetime_to_ms_since_epoch_ex)(const char* datetime, const struct C_DateTimeOptions* options, uint64_t* out_ms);
};

/* ------------------------------------------------------------------ */
/*  Required exports from a C Port library                            */
/* ------------------------------------------------------------------ */

/* Called exactly once by the host immediately after dlopen/LoadLibrary,
   before any odc_port_create() calls.  Provides the host API vtable so
   the library has zero link-time symbol dependencies on the host. */
void odc_library_init(struct C_ODC_HostAPI* odc_host_api);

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
