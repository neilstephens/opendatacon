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
 * AdaptiveBatcher.h
 *
 *  Created on: 11/12/2026
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef ADAPTIVEBATCHER_H
#define ADAPTIVEBATCHER_H

#include <opendatacon/asio.h>
#include <memory>
#include <algorithm>
#include <chrono>

/*  Dynamic batching with Exponential Moving Average (EMA) based rate tracking
 *  --------------------------------------------------------------------------
 *  The batch window grows proportionally to the smoothed message arrival rate,
 *  so high sustained rates produce fewer, larger batches,
 *  while low rates shrink the window (minimises latency).
 *
 *  Rate is sampled on each arrival (inter-arrival time).
 *  The EMA timer zeroes the rate sample if silence exceeds maxBatchPeriodms,
 *  ensuring the EMA decays to zero during quiet periods.
 *
 *  This class only handles the timing. Derived classes own the accumulated
 *  batch: they add an item, then call Arrived(), all from within pSyncStrand.
 *  DoFlush() is called (on the strand) to emit and reset the batch.
 *  Derived destructors are responsible for any pending batch, because
 *  DoFlush() can't be dispatched virtually from here once they're gone.
 */

class AdaptiveBatcher: public std::enable_shared_from_this<AdaptiveBatcher>
{
protected:
	const std::shared_ptr<odc::strand_t> pSyncStrand;
	const std::shared_ptr<asio::steady_timer> pFlushTimer;
	const std::shared_ptr<asio::steady_timer> pRateTimer;

	// Parameters
	const size_t maxBatchPeriodms;
	const size_t maxBatchCount;
	const double emaWeight;

	// State
	double smoothedArrivalRate;
	double instantRate;
	std::chrono::time_point<std::chrono::steady_clock> lastArrivalTime;
	size_t batchCount;
	size_t flushSeq;
	bool samplingActive;

	AdaptiveBatcher(
		const size_t amaxBatchPeriodms,
		const size_t amaxBatchCount,
		const double aEmaWeight
		):
		pSyncStrand(odc::asio_service::Get()->make_strand()),
		pFlushTimer(odc::asio_service::Get()->make_steady_timer()),
		pRateTimer(odc::asio_service::Get()->make_steady_timer()),
		maxBatchPeriodms(amaxBatchPeriodms),
		maxBatchCount(amaxBatchCount),
		emaWeight(aEmaWeight),
		smoothedArrivalRate(0.0),
		instantRate(0.0),
		lastArrivalTime(std::chrono::steady_clock::now()-std::chrono::milliseconds(maxBatchPeriodms)),
		batchCount(0),
		flushSeq(0),
		samplingActive(false)
	{}

public:
	virtual ~AdaptiveBatcher()
	{
		pFlushTimer->cancel();
		pRateTimer->cancel();
	}

protected:
	// Emit the accumulated batch and reset the accumulator. Called on the strand.
	virtual void DoFlush() = 0;

	// Call on the strand after adding an item to the batch
	void Arrived()
	{
		static constexpr auto tick_s = std::chrono::duration<double>(std::chrono::steady_clock::duration(1)).count();

		batchCount++;

		const auto now = std::chrono::steady_clock::now();
		const auto dt_s = std::chrono::duration<double>(now - lastArrivalTime).count();
		lastArrivalTime = now;
		instantRate = 1.0 / (dt_s > 0.0 ? dt_s : tick_s);

		if(!samplingActive)
		{
			samplingActive = true;
			emaSample();
		}

		if(batchCount >= maxBatchCount)
			FlushNow();
		else if(batchCount == 1)
		{
			auto weak_self = weak_from_this();
			pFlushTimer->expires_from_now(std::chrono::milliseconds(BatchPeriodms()));
			pFlushTimer->async_wait(pSyncStrand->wrap([weak_self,seq{flushSeq}](const asio::error_code&)
				{
					auto self = weak_self.lock();
					if(!self) return;
					if(seq == self->flushSeq)
						self->FlushBatch();
				}));
		}
		// else: timer already running for this batch
	}

	// Call on the strand to flush ahead of the timer
	void FlushNow()
	{
		InvalidateTimer();
		FlushBatch();
	}

	// Call on the strand to stop a pending timer from flushing
	void InvalidateTimer()
	{
		flushSeq++;
		pFlushTimer->cancel();
	}

	size_t BatchPeriodms() const
	{
		auto periodms = static_cast<size_t>(smoothedArrivalRate/maxBatchCount*maxBatchPeriodms);
		return std::min(periodms, maxBatchPeriodms);
	}

	void emaSample()
	{
		auto weak_self = weak_from_this();
		pRateTimer->expires_from_now(std::chrono::milliseconds(maxBatchPeriodms/maxBatchCount));
		pRateTimer->async_wait(pSyncStrand->wrap([weak_self](const asio::error_code&)
			{
				auto self = weak_self.lock();
				if(!self) return;

				const auto now = std::chrono::steady_clock::now();
				const auto silence_ms = std::chrono::duration<double,std::milli>(now - self->lastArrivalTime).count();
				const double rate = (silence_ms > self->maxBatchPeriodms) ? 0.0 : self->instantRate;
				self->smoothedArrivalRate = self->emaWeight * rate
				                            + (1.0 - self->emaWeight) * self->smoothedArrivalRate;
				if(self->BatchPeriodms() > 0)
					self->emaSample();
				else
					self->samplingActive = false;
			}));
	}

private:
	void FlushBatch()
	{
		DoFlush();
		batchCount = 0;
	}
};

#endif // ADAPTIVEBATCHER_H
