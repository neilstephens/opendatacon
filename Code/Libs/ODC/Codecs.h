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
 * Codecs.h
 *
 *  Author: Neil Stephens
 */

/*
 * Codecs.h
 *
 *  The built in codec types: Template, JSON, CBOR, Protobuf and Literal. Registered in the TranslationFactory when it's first used.
 */

#ifndef ODC_CODECS_H
#define ODC_CODECS_H

#include <opendatacon/Layout.h>

namespace odc
{

std::shared_ptr<ISerialiser> CreateTemplateSerialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<IDeserialiser> CreateTemplateDeserialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<ISerialiser> CreateJSONSerialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<IDeserialiser> CreateJSONDeserialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<ISerialiser> CreateCBORSerialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<IDeserialiser> CreateCBORDeserialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<ISerialiser> CreateProtobufSerialiser(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<IDeserialiser> CreateProtobufDeserialiser(const Json::Value& definition, const CodecEnv& env);
//The format of the Protobuf codec (what the two above are made of): Data to and from the wire
std::shared_ptr<const IWireFormat> CreateProtobufFormat(const Json::Value& definition, const CodecEnv& env);
std::shared_ptr<ISerialiser> CreateLiteralSerialiser(const Json::Value& definition, const CodecEnv& env);

} //namespace odc

#endif // ODC_CODECS_H
