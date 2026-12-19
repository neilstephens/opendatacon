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
 * mock_c_transform.c
 *
 *  Created on: 24/05/2026
 *      Author: C API test mock
 *
 *  Copy-paste-able template for implementing a C transform library.
 *
 *  Key points:
 *    - odc_transform_event() receives a pass callback handle, which like a
 *      port's status callback must be invoked exactly once: with the
 *      (possibly modified) event to pass it downstream, or NULL to drop it.
 *      It can be invoked later, as the delayed event shows.
 */

#include <opendatacon/odc_c_api.h>

#include <stdlib.h>
#include <string.h>

struct mock_transform_state
{
	char name[64];
	int built;
	int enabled;
	int event_count;
};

extern struct C_ODC_HostAPI* c_odc; /* set by odc_library_init(), in mock_c_port.c */

void* odc_transform_create(const char* type, const char* name, const char* config_json)
{
	(void)type;
	(void)config_json;
	struct mock_transform_state* state = (struct mock_transform_state*)calloc(1, sizeof(struct mock_transform_state));
	if(state && name)
		strncpy(state->name, name, sizeof(state->name) - 1);
	return state;
}

void odc_transform_destroy(void* inst)
{
	if(inst)
		free(inst);
}

void odc_transform_enable(void* inst)
{
	if(!inst)
		return;
	((struct mock_transform_state*)inst)->enabled = 1;
}

void odc_transform_disable(void* inst)
{
	if(!inst)
		return;
	((struct mock_transform_state*)inst)->enabled = 0;
}

/* An event that's passed later: the callback is kept until a timer fires */
struct delayed
{
	C_PassCallback* cb;
	struct C_EventInfo event;
};

static void pass_delayed(uint8_t status, void* user)
{
	struct delayed* d = (struct delayed*)user;
	(void)status;
	d->event.index += 1000;
	c_odc->invoke_pass_callback(&d->cb, &d->event);
	free(d);
}

/* Index 666 is dropped, 777 is passed 10ms later (with 1000 added to its index), and the others are passed unchanged */
void odc_transform_event(void* inst, const struct C_EventInfo* event, C_PassCallback* cb)
{
	if(!inst || !cb)
		return;
	((struct mock_transform_state*)inst)->event_count++;
	if(event->index == 666)
		c_odc->invoke_pass_callback(&cb, NULL);
	else if(event->index == 777)
	{
		struct delayed* d = (struct delayed*)malloc(sizeof(struct delayed));
		d->cb = cb;
		d->event = *event;
		d->event.source_port = NULL; /* borrowed: only good for this call */
		c_odc->ms_timer_callback(inst, 10, pass_delayed, d);
	}
	else
		c_odc->invoke_pass_callback(&cb, event);
}
