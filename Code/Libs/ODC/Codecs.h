/*
 * Codecs.h
 *
 *  The built in codec types: Template, JSON, CBOR and Literal. Registered in the TranslationFactory when it's first used.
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
std::shared_ptr<ISerialiser> CreateLiteralSerialiser(const Json::Value& definition, const CodecEnv& env);

} //namespace odc

#endif // ODC_CODECS_H
