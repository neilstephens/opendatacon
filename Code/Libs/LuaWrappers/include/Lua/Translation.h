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
 * Translation.h
 *
 *  Author: Neil Stephens
 */
/*
 *  Translation.h
 *
 *  The Lua codec type of libODC translation, and conversions written in Lua.
 *
 *  A Lua script (a codec's Code or File) defines some of these global functions:
 *
 *    serialise(event, sender_name, extra_fields, dyn, variant) -> string | nil
 *        Serialise an event to a message payload. extra_fields has the point's <POINT:...> values (strings), dyn the values that the port gave
 *        (<DYN:...>), and variant the layout that the port asks for. nil holds the event back: emit later with odc.emit().
 *
 *    deserialise(payload, key, hint, variant) -> event | list of events | nil
 *        Deserialise a message payload to an event table (or a list of them, all or nothing), or nil. key is the message key (a string),
 *        or nil if there wasn't one. hint is nil, or { EventType, Index, SourcePort } if the key identifies the point (the key wins).
 *
 *    key(event, sender_name, extra_fields) -> string
 *        The key for a point (it's needed now: it can't be held back). Without KeyClashDetection DYNAMIC it can only depend on the point's identity.
 *        It's called from any thread, so a key script has no odc.msTimerCallback, odc.msCoroutineLoop or odc.Translation (they call back on the strand).
 *
 *    flush()
 *        Optional. Release anything that's held back (call odc.emit()).
 *
 *  odc.emit(payload [, key]) and odc.emit_events(events [, envelope_values]) can be called at any time, from a timer too. The script runs on its own strand.
 *  Events are tables, as in the LuaPort. The odc table has FillTemplate() and CBOREncode().
 *
 *  A conversion: odc.register_conversion{ Name=, Compile=function(options), Write=function(state, v), Read=function(state, v) } in a script that
 *  the main config's TranslationLibraries lists. It has to be pure: each thread has its own Lua state.
 */
#ifndef LUA_TRANSLATION_H
#define LUA_TRANSLATION_H

//Registers the Lua translation method with the odc::TranslationFactory.
//	There's no need to call this: the factory loads LuaWrappers and calls it when Lua is first needed
//	(that's why it has C linkage - so it can be found by name). Linking to LuaWrappers and calling it
//	explicitly is fine too.
extern "C" void RegisterLuaTranslation();

#endif // LUA_TRANSLATION_H
