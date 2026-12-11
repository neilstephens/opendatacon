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
// Minimal stand-in for the opendnp3 master command API, so BatchCommandBuilder
// can be tested without the stack. CommandSet records what was added.

#ifndef OPENDNP3_ICOMMANDPROCESSOR_H
#define OPENDNP3_ICOMMANDPROCESSOR_H

#include <cstdint>
#include <functional>
#include <vector>

namespace opendnp3
{

struct ControlRelayOutputBlock { uint8_t code = 0; };
struct AnalogOutputInt16 { int16_t value = 0; };
struct AnalogOutputInt32 { int32_t value = 0; };
struct AnalogOutputFloat32 { float value = 0; };
struct AnalogOutputDouble64 { double value = 0; };

template<class T> class Indexed
{
public:
	Indexed(const T& value_, uint16_t index_): value(value_), index(index_) {}
	T value;
	uint16_t index;
};

enum class CommandStatus : uint8_t { SUCCESS = 0, TIMEOUT = 1, NOT_SUPPORTED = 4, TOO_MANY_OPS = 8, UNDEFINED = 127 };
enum class CommandPointState : uint8_t { INIT = 0, SELECT_SUCCESS = 1, SELECT_MISMATCH = 2, SELECT_FAIL = 3, OPERATE_FAIL = 4, SUCCESS = 5 };
enum class TaskCompletion : uint8_t { SUCCESS = 0, FAILURE_BAD_RESPONSE = 1, FAILURE_RESPONSE_TIMEOUT = 2, FAILURE_START_TIMEOUT = 3, FAILURE_MESSAGE_FORMAT_ERROR = 4, FAILURE_NO_COMMS = 255 };

class CommandPointResult
{
public:
	CommandPointResult(uint32_t headerIndex_, uint16_t index_, CommandPointState state_, CommandStatus status_)
		: headerIndex(headerIndex_), index(index_), state(state_), status(status_)
	{}
	uint32_t headerIndex;
	uint16_t index;
	CommandPointState state;
	CommandStatus status;
};

class ICommandTaskResult
{
public:
	ICommandTaskResult(TaskCompletion result_, std::vector<CommandPointResult> points_ = {}): summary(result_), points(std::move(points_)) {}
	template<class Fun> void ForeachItem(const Fun& fun) const
	{
		for(const auto& p : points)
			fun(p);
	}
	TaskCompletion summary;
	std::vector<CommandPointResult> points;
};

template<class T> struct MockCommandType;
template<> struct MockCommandType<ControlRelayOutputBlock> { static constexpr const char* name = "CROB"; };
template<> struct MockCommandType<AnalogOutputInt16> { static constexpr const char* name = "AO16"; };
template<> struct MockCommandType<AnalogOutputInt32> { static constexpr const char* name = "AO32"; };
template<> struct MockCommandType<AnalogOutputFloat32> { static constexpr const char* name = "AOF32"; };
template<> struct MockCommandType<AnalogOutputDouble64> { static constexpr const char* name = "AOD64"; };

class CommandSet
{
public:
	struct Header
	{
		const char* type;
		std::vector<uint16_t> indexes;
	};

	CommandSet() = default;
	CommandSet(CommandSet&&) = default;
	CommandSet(const CommandSet&) = delete;

	template<class T> void Add(std::vector<Indexed<T>> items)
	{
		Header h{MockCommandType<T>::name,{}};
		for(auto& item : items)
			h.indexes.push_back(item.index);
		headers.push_back(std::move(h));
	}

	std::vector<Header> headers;
};

using CommandResultCallbackT = std::function<void (const ICommandTaskResult&)>;

class TaskConfig
{
public:
	static TaskConfig Default() { return TaskConfig(); }
};

class ICommandProcessor
{
public:
	virtual ~ICommandProcessor() = default;
	virtual void DirectOperate(CommandSet&& commands, const CommandResultCallbackT& callback, const TaskConfig& config = TaskConfig::Default()) = 0;
};

} // namespace opendnp3

#endif
