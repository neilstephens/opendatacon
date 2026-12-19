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
 * LuaCodecs.h
 *
 *  Author: Neil Stephens
 */
/*
 *  LuaCodecs.h
 *
 *  The LuaCodecs plugin: the Lua codec type of libODC translation, and conversions written in Lua.
 *  A "Plugins" entry for it adds the type, and the conversions of the scripts in its ConversionScripts list.
 *
 *  A Lua script (a codec's Code or File) defines some of these global functions, named after the methods of ISerialiser and IDeserialiser:
 *
 *    serialise(context [, done])
 *        An event to messages. context is { event, sender, point_fields, dynamic, variant }: point_fields has the point's <POINT:...> values
 *        (strings), dynamic the values that the port gave (<DYN:...>), and variant the layout that the port asks for.
 *
 *    serialise_batch(items, envelope, variant [, done])
 *        Events to one message: items is a list of contexts, envelope the port's values for the message. Optional: a script that only has serialise()
 *        is given the events one at a time, with the envelope as their dynamic values.
 *
 *    serialise_key(context) -> string
 *        The key for a point (it's needed now: it can't be held back). Without KeyClashDetection DYNAMIC it can only depend on the point's identity.
 *        It's called from any thread, so a key script has no odc.msTimerCallback, odc.msCoroutineLoop or odc.Translation (they call back on the strand).
 *
 *    deserialise(payload, key, variant [, done])
 *        A message to events. key is { bytes, hint }: the message's key (a string, or absent) and, if the key identifies the point,
 *        hint = { EventType, Index, SourcePort } (the key wins).
 *
 *    flush()
 *        Optional. Release anything that's held back (emit it), or abandon what it's waiting for.
 *
 *  The results go to the output: odc.emit_message{ payload =, key =, variant = } and
 *  odc.emit_events{ envelope = {name = value}, items = { { event =, dynamic = {}, on_status = function(status) end }, ... } },
 *  any time, from a timer too. From inside serialise() the message is for that event; otherwise it goes to the default channel.
 *  on_status is called with the status of the event when a port has published it (a KafkaConsumer does), so a script can wait for a command's result.
 *
 *  A function that takes the done argument says when its input is dealt with: done(ok), now or later, once. A function without it is done when it
 *  returns (an error is done(false)). A script that has deserialise and serialise (or serialise_batch) is one codec for both: a consumer gives it the
 *  events that it's given, as well as the messages. The script runs on its own strand. Events are tables, as in the LuaPort.
 *  The odc table has FillTemplate() and CBOREncode(), and params: the codec's parameters (a table of name to value), which tell apart
 *  the instances of one script (a reference with other Params is another instance, with its own state), and are there when the script is loaded.
 *
 *  A conversion: odc.register_conversion{ Name=, Compile=function(options), Write=function(state, v), Read=function(state, v) } in a script in a LuaCodecs plugin's
 *  ConversionScripts. It has to be pure: each thread has its own Lua state.
 */
#ifndef LUACODECS_H
#define LUACODECS_H

#include <string>

//Adds the Lua codec type to the odc::TranslationFactory, if it isn't there
void RegisterLuaCodec();

//Adds the conversions that a script registers. Throws std::runtime_error if it can't.
void LoadConversionScript(const std::string& path);

#endif // LUACODECS_H
