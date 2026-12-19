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
 * TranslationObject.h
 *
 *  Author: Neil Stephens
 */

/*
 *  odc.Translation: the libODC translation engine (point map, codecs, (de)serialisation) as an object for Lua scripts.
 *  The Lua equivalent of the translation functions of the C API. ExportWrappersToLua() registers it.
 *
 *    local t, err = odc.Translation{
 *      config = <table, or JSON text>,   -- what a port's translation config has: Codecs, PointTranslationMap, DefaultChannel ...
 *      direction = "forward" | "reverse" | "both",   -- default "both"
 *      on_message = function(t, msg) end,            -- msg: channel, key, value (strings), variant, cookie
 *      on_events = function(t, events, dynamic, cookie, callbacks) end, -- events: a list of events (empty for a message that is only an envelope); dynamic: the <DYN:> values of its envelope; cookie: from deserialise() (or nil);
 *                                                    -- callbacks: only if a codec waits for a result (on_status in a Lua codec): callbacks[i] is a function(status) for events[i]
 *                                                    -- (or nil), as odc.PublishEvent(event, callback) takes
 *      on_error = function(t, err) end }
 *
 *  Methods (true, or nil and an error string, unless said):
 *    t:serialise(event [, sender [, dynamic [, variant [, cookie]]]])    events to messages
 *    t:deserialise(channel, key, value [, variant [, cookie]])      messages to events; false, "no_match" if there's no deserialiser for them
 *    t:is_mapped(event [, sender]) -> boolean
 *    t:flush()
 *    t:drain(fn)                                                    calls fn(t) when what was fed so far has been processed
 *    t:channels() -> list of strings
 *    t:on(name, fn)                                                 set a callback ("message", "events", "error")
 *    t:close()
 */
#ifndef TRANSLATIONOBJECT_H
#define TRANSLATIONOBJECT_H

#include <Lua/CLua.h>
#include <opendatacon/asio.h>
#include <cstddef>
#include <memory>
#include <string>

//Register odc.Translation in the global 'odc' table (which must exist). The strand and tracker are the Lua host's own, as for ExportWrappersToLua().
void ExportTranslationObjects(lua_State* const L,
	std::shared_ptr<odc::strand_t> pSyncStrand,
	std::shared_ptr<void> handler_tracker,
	const std::string& Name,
	const std::string& LogName);

//The number of native translation objects that exist (created and not yet destroyed): for tests.
size_t TranslationObjectCount();

#endif // TRANSLATIONOBJECT_H
