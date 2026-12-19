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
 * CTestModule.c
 *
 *  A C API transform library, for the tests to load the way opendatacon does.
 *  It appends what it's called with, and what the host gives it, to the file named by its config's "Record".
 *
 *  Author: Neil Stephens
 */

#include <opendatacon/odc_c_api.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* On Windows, the symbols that a library exports have to say so */
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif

static struct C_ODC_HostAPI* odc = NULL;

struct state
{
	char kind[16];
	char path[256];
};

static void record(const char* path, const char* fmt, ...)
{
	FILE* f = fopen(path, "a");
	if(!f)
		return;
	va_list args;
	va_start(args, fmt);
	vfprintf(f, fmt, args);
	va_end(args);
	fputc('\n', f);
	fclose(f);
}

/* The path in "Record":"..." of a compact JSON config */
static void find_record(const char* config_json, char* path, size_t size)
{
	const char* key = strstr(config_json, "\"Record\":\"");
	path[0] = 0;
	if(!key)
		return;
	key += strlen("\"Record\":\"");
	const char* end = strchr(key, '"');
	size_t len = end ? (size_t)(end - key) : strlen(key);
	if(len >= size)
		len = size - 1;
	memcpy(path, key, len);
	path[len] = 0;
}

static void* make(const char* kind, const char* type, const char* name, const char* config_json)
{
	struct state* s = (struct state*)calloc(1, sizeof(struct state));
	if(!s)
		return NULL;
	strcpy(s->kind, kind);
	find_record(config_json, s->path, sizeof(s->path));
	record(s->path, "%s_create %s %s", kind, type, name);
	return s;
}

static void timer_fired(uint8_t status, void* user)
{
	struct state* s = (struct state*)user;
	record(s->path, "%s_timer %d", s->kind, (int)status);
}

EXPORT const char* odc_c_api_version(void) { return ODC_C_API_VERSION; }
EXPORT const char* odc_module_version(void) { return "1.2.3"; }
EXPORT void odc_library_init(struct C_ODC_HostAPI* host_api) { odc = host_api; }

/* ---- Transform ---- */

EXPORT void* odc_transform_create(const char* type, const char* name, const char* config_json)
{
	return make("transform", type, name, config_json);
}

EXPORT void odc_transform_destroy(void* inst)
{
	struct state* s = (struct state*)inst;
	record(s->path, "transform_destroy");
	free(s);
}

EXPORT void odc_transform_enable(void* inst)
{
	struct state* s = (struct state*)inst;
	record(s->path, "transform_enable %s", odc->get_config_json(inst) ? "config" : "no_config");
	odc->ms_timer_callback(inst, 10, timer_fired, s);
}

EXPORT void odc_transform_disable(void* inst)
{
	record(((struct state*)inst)->path, "transform_disable");
}

EXPORT void odc_transform_event(void* inst, const struct C_EventInfo* event, C_PassCallback* cb)
{
	(void)inst;
	odc->invoke_pass_callback(&cb, event);
}
