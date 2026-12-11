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
 * BatchUpdateBuilder.h
 *
 *  Created on: 11/05/2026
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef BATCHUPDATEBUILDER_H
#define BATCHUPDATEBUILDER_H

#include "AdaptiveBatcher.h"
#include <opendnp3/outstation/IOutstation.h>
#include <opendnp3/outstation/UpdateBuilder.h>
#include <memory>

// Accumulates outstation updates and applies them as a batch (see AdaptiveBatcher)
class BatchUpdateBuilder: public AdaptiveBatcher
{
private:
	const std::weak_ptr<opendnp3::IOutstation> wOutstation;
	std::shared_ptr<opendnp3::UpdateBuilder> pBuilder;

	//Give tests internal access - no effect outside test binary
	friend struct BatchUpdateBuilderTest;
public:
	BatchUpdateBuilder(
		const std::weak_ptr<opendnp3::IOutstation> aOutstation,
		const size_t amaxBatchPeriodms,
		const size_t amaxBatchCount,
		const double aEmaWeight
		):
		AdaptiveBatcher(amaxBatchPeriodms, amaxBatchCount, aEmaWeight),
		wOutstation(aOutstation),
		pBuilder(std::make_shared<opendnp3::UpdateBuilder>())
	{}

	~BatchUpdateBuilder() override
	{
		DoFlush();
	}

	template<typename T>
	inline void Event(T meas, uint16_t index, opendnp3::EventMode mode)
	{
		auto weak_self = weak_from_this();
		pSyncStrand->post([weak_self,meas,index,mode]()
			{
				auto self = std::static_pointer_cast<BatchUpdateBuilder>(weak_self.lock());
				if(!self) return;

				if(self->wOutstation.expired()) return;

				self->pBuilder->Update(meas, index, mode);
				self->Arrived();
			});
	}

private:
	void DoFlush() override
	{
		auto os = wOutstation.lock();
		if(!os) return;
		os->Apply(pBuilder->Build());
		pBuilder = std::make_shared<opendnp3::UpdateBuilder>();
	}
};

#endif // BATCHUPDATEBUILDER_H
