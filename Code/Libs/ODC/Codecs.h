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
 *
 *  The built in codec types: Template, JSON, CBOR, Protobuf and Literal. Registered in the TranslationFactory when it's first used.
 */

#ifndef ODC_CODECS_H
#define ODC_CODECS_H

#include "Layout.h"
#include <atomic>
#include <mutex>

namespace odc
{

//Where the inputs of a translator that doesn't hold state are run: on a strand of its own, so that the outputs are in the order of the inputs, or on the io pool, in parallel.
//	It knows when the work that was posted is all done.
class PostedWork: public std::enable_shared_from_this<PostedWork>
{
public:
	void SetPublishSequenceGuarantee(bool guarantee);
	//Runs work on the strand or the pool. Its argument is true if the translator has been shut down, when the work shouldn't do anything.
	void Post(std::function<void (bool closed)> work);
	void Close() { Closed = true; }
	//Calls done once nothing is pending, so inputs have to stop first: ones that keep arriving can postpone it indefinitely
	void Drain(DoneCallback done);

private:
	void Complete();
	void FireWaiters();
	std::atomic<bool> Closed {false};
	std::atomic<size_t> Pending {0};
	bool Ordered = false;
	std::once_flag StrandMade;
	std::shared_ptr<strand_t> Strand; //made when it's first needed. None: the pool
	std::mutex Mutex;
	std::vector<DoneCallback> Waiters;
};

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
