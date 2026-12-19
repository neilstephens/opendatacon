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
 * PortTranslationWrappers.h
 *
 *  Author: Neil Stephens
 */

/*
 *  The libODC translation engine (point map, codecs, (de)serialisation) of a LuaPort, for its script. The Lua equivalent of the translation
 *  functions of the C API: the port has an engine if its config has a PointTranslationMap or DefaultPayloadCodec, and the globals that the script defines say which way:
 *
 *    function Serialised(msg) end          events to messages: msg has channel, key, value (strings), variant, cookie
 *    function Deserialised(events, dynamic, cookie, callbacks) end
 *        messages to events: events is a list of events (empty for a message that is only an envelope); dynamic: the <DYN:> values of its envelope;
 *        cookie: from odc.Deserialise() (or nil); callbacks: only if a codec waits for a result (on_status in a Lua codec): callbacks[i] is
 *        a function(status) for events[i] (or nil), as odc.PublishEvent(event, callback) takes
 *    function TranslationError(err) end    optional: an input failed (it's logged anyway)
 *
 *  The functions the script calls (true, or nil and an error string, unless said):
 *    odc.Serialise(event [, sender [, dynamic [, variant [, cookie]]]])    events to messages
 *    odc.Deserialise(channel, key, value [, variant [, cookie]])      messages to events; false, "no_match" if there's no deserialiser for them
 *    odc.IsMapped(event [, sender]) -> boolean
 *    odc.TranslationFlush()
 *    odc.TranslationChannels() -> list of strings
 *
 *  The port calls the globals on its strand (never inside the call that caused them), and drains the engine before it calls Disable().
 */
#ifndef PORTTRANSLATIONWRAPPERS_H
#define PORTTRANSLATIONWRAPPERS_H

#include <Lua/CLua.h>
#include <opendatacon/PortTranslation.h>
#include <memory>
#include <string>

//Register the functions in the global 'odc' table (which must exist). The engine is made by the port later (and the port outlives the Lua state).
void ExportPortTranslation(lua_State* const L, const std::unique_ptr<odc::PortTranslation>* ppTranslation, const std::string& Name, const std::string& LogName);

//Push the arguments of Serialised(): returns how many
int PushTranslationMessage(lua_State* const L, const odc::TranslationEngine::Message& msg);

//Push the arguments of Deserialised(): returns how many
int PushTranslationEvents(lua_State* const L, const odc::EventsOut& events);

#endif // PORTTRANSLATIONWRAPPERS_H
