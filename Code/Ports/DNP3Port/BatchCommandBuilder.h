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
 * BatchCommandBuilder.h
 *
 *  Created on: 11/12/2026
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef BATCHCOMMANDBUILDER_H
#define BATCHCOMMANDBUILDER_H

#include "AdaptiveBatcher.h"
#include <opendnp3/master/ICommandProcessor.h>
#include <opendatacon/IOTypes.h>
#include <functional>
#include <memory>
#include <variant>
#include <vector>

/*  Accumulates master direct operate commands and sends them as a single
 *  CommandSet (see AdaptiveBatcher), saving round trips on high latency links.
 *
 *  A batch only ever holds one command type, so it's always a single object header.
 *  The batch is flushed early if:
 *    - a command of a different type arrives (preserves ordering across types)
 *    - a command for an index already in the batch arrives (preserves ordering per point)
 *
 *  Each command keeps its own result callback, which gets the outstation's
 *  status for that point, or the task failure if the whole request failed.
 */

// Wire-size of each command object, used to estimate how many fit in a fragment
template<typename T> struct CommandObjectSize;
template<> struct CommandObjectSize<opendnp3::ControlRelayOutputBlock> { static constexpr size_t value = 11; }; // g12v1
template<> struct CommandObjectSize<opendnp3::AnalogOutputInt32> { static constexpr size_t value = 5; };        // g41v1
template<> struct CommandObjectSize<opendnp3::AnalogOutputInt16> { static constexpr size_t value = 3; };        // g41v2
template<> struct CommandObjectSize<opendnp3::AnalogOutputFloat32> { static constexpr size_t value = 5; };      // g41v3
template<> struct CommandObjectSize<opendnp3::AnalogOutputDouble64> { static constexpr size_t value = 9; };     // g41v4

// How many commands of a given object size fit in one fragment.
// The operate response echoes the request plus IIN, so it's the larger of the two:
//   response header (4) + object header with 2 byte count (5) + n * (2 byte index + object)
inline size_t MaxCommandsPerFragment(const size_t fragSize, const size_t objSize)
{
	constexpr size_t overhead = 4 + 5;
	constexpr size_t indexSize = 2;
	if(fragSize <= overhead) return 0;
	return (fragSize - overhead) / (indexSize + objSize);
}

class BatchCommandBuilder: public AdaptiveBatcher
{
public:
	using ResultCallback = std::function<void (odc::CommandStatus)>;

private:
	template<typename T> using Header = std::vector<opendnp3::Indexed<T>>;
	using Batch = std::variant<std::monostate,
		Header<opendnp3::ControlRelayOutputBlock>,
		Header<opendnp3::AnalogOutputInt16>,
		Header<opendnp3::AnalogOutputInt32>,
		Header<opendnp3::AnalogOutputFloat32>,
		Header<opendnp3::AnalogOutputDouble64>>;
	using Callbacks = std::vector<std::pair<uint16_t,ResultCallback>>;

	const std::weak_ptr<opendnp3::ICommandProcessor> wMaster;
	Batch batch;
	Callbacks callbacks;

	//Give tests internal access - no effect outside test binary
	friend struct BatchCommandBuilderTest;
public:
	BatchCommandBuilder(
		const std::weak_ptr<opendnp3::ICommandProcessor> aMaster,
		const size_t amaxBatchPeriodms,
		const size_t amaxBatchCount,
		const double aEmaWeight
		):
		AdaptiveBatcher(amaxBatchPeriodms, amaxBatchCount, aEmaWeight),
		wMaster(aMaster)
	{}

	// Commands still pending at destruction are cancelled, not sent
	~BatchCommandBuilder() override
	{
		CancelPending();
	}

	template<typename T>
	void DirectOperate(const T& command, uint16_t index, ResultCallback cb)
	{
		auto weak_self = weak_from_this();
		pSyncStrand->post([weak_self,command,index,cb{std::move(cb)}]() mutable
			{
				auto self = std::static_pointer_cast<BatchCommandBuilder>(weak_self.lock());
				if(!self)
				{
					cb(odc::CommandStatus::CANCELLED);
					return;
				}
				if(self->wMaster.expired())
				{
					cb(odc::CommandStatus::UNDEFINED);
					return;
				}

				if(!self->callbacks.empty() && (!std::holds_alternative<Header<T>>(self->batch) || self->HasIndex(index)))
					self->FlushNow();

				if(!std::holds_alternative<Header<T>>(self->batch))
					self->batch.template emplace<Header<T>>();
				std::get<Header<T>>(self->batch).emplace_back(command, index);
				self->callbacks.emplace_back(index, std::move(cb));

				self->Arrived();
			});
	}

	// Send any pending commands now
	void Flush()
	{
		auto weak_self = weak_from_this();
		pSyncStrand->post([weak_self]()
			{
				if(auto self = std::static_pointer_cast<BatchCommandBuilder>(weak_self.lock()))
					if(!self->callbacks.empty())
						self->FlushNow();
			});
	}

	// Drop any pending commands without sending, reporting them CANCELLED
	void Cancel()
	{
		auto weak_self = weak_from_this();
		pSyncStrand->post([weak_self]()
			{
				if(auto self = std::static_pointer_cast<BatchCommandBuilder>(weak_self.lock()))
					self->CancelPending();
			});
	}

	static odc::CommandStatus ToODCStatus(const opendnp3::TaskCompletion summary)
	{
		switch(summary)
		{
			case opendnp3::TaskCompletion::SUCCESS:
				return odc::CommandStatus::SUCCESS;
			case opendnp3::TaskCompletion::FAILURE_RESPONSE_TIMEOUT:
				return odc::CommandStatus::TIMEOUT;
			default:
				return odc::CommandStatus::UNDEFINED;
		}
	}

	// Route the result for each point back to the callback for the command
	static void DispatchResults(const opendnp3::ICommandTaskResult& result, const Callbacks& cbs)
	{
		std::vector<bool> done(cbs.size(),false);
		if(result.summary == opendnp3::TaskCompletion::SUCCESS)
		{
			result.ForeachItem([&](const opendnp3::CommandPointResult& point)
				{
					for(size_t i = 0; i < cbs.size(); i++)
					{
						if(done[i] || cbs[i].first != point.index)
							continue;
						done[i] = true;
						// The outstation's status is only valid if the point response was matched
						// odc::CommandStatus uses the DNP3 wire values, so it maps directly
						cbs[i].second(point.state == opendnp3::CommandPointState::SUCCESS
							? static_cast<odc::CommandStatus>(point.status)
							: odc::CommandStatus::UNDEFINED);
						break;
					}
				});
		}
		const auto status = result.summary == opendnp3::TaskCompletion::SUCCESS
		                    ? odc::CommandStatus::UNDEFINED // no response for this point
		                    : ToODCStatus(result.summary);
		for(size_t i = 0; i < cbs.size(); i++)
			if(!done[i])
				cbs[i].second(status);
	}

private:
	bool HasIndex(uint16_t index) const
	{
		for(const auto& [idx,cb] : callbacks)
			if(idx == index)
				return true;
		return false;
	}

	void DoFlush() override
	{
		if(callbacks.empty())
			return;

		auto pCallbacks = std::make_shared<Callbacks>(std::move(callbacks));
		callbacks.clear();
		auto commands = std::move(batch);
		batch.emplace<std::monostate>();

		auto master = wMaster.lock();
		if(!master)
		{
			for(auto& [idx,cb] : *pCallbacks)
				cb(odc::CommandStatus::UNDEFINED);
			return;
		}

		opendnp3::CommandSet set;
		std::visit([&set](auto& header)
			{
				if constexpr(!std::is_same_v<std::decay_t<decltype(header)>,std::monostate>)
					set.Add(std::move(header));
			}, commands);

		master->DirectOperate(std::move(set),[pCallbacks](const opendnp3::ICommandTaskResult& result)
			{
				DispatchResults(result,*pCallbacks);
			});
	}

	void CancelPending()
	{
		InvalidateTimer();
		auto cbs = std::move(callbacks);
		callbacks.clear();
		batch.emplace<std::monostate>();
		batchCount = 0;
		for(auto& [idx,cb] : cbs)
			cb(odc::CommandStatus::CANCELLED);
	}
};

#endif // BATCHCOMMANDBUILDER_H
