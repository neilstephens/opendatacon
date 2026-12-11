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
 * DNP3ClientPort.cpp
 *
 *  Created on: 15/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "DNP3MasterPort.h"
#include "ChannelStateSubscriber.h"
#include "ChannelHandler.h"
#include "TypeConversion.h"
#include <opendatacon/EventConversion.h>
#include <array>
#include <limits>
#include <opendnp3/master/IUTCTimeSource.h>
#include <opendatacon/util.h>
#include <opendnp3/app/ClassField.h>
#include <opendnp3/app/MeasurementTypes.h>
#include <opendnp3/app/IINField.h>


DNP3MasterPort::~DNP3MasterPort()
{
	pCommandBatcher.reset();
	if(pMaster)
	{
		pMaster->Shutdown();
		pMaster.reset();
	}
	pChanH.reset();
}

void DNP3MasterPort::Enable()
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());

	if(enabled)
		return;
	if(nullptr == pMaster)
	{
		Log.Error("{}: DNP3 stack not initialised.", Name);
		return;
	}

	if(!pCommsRideThroughTimer)
		pCommsRideThroughTimer = std::make_shared<CommsRideThroughTimer>(*pIOS,
			pConf->pPointConf->CommsPointRideThroughTimems,
			[this](){SetCommsGood();},
			[this](){SetCommsFailed();},
			[this](){SetPointsStale();},
			pConf->pPointConf->CommsPointStaleTimems,
			[this](bool f){CommsHeartBeat(f);},
			pConf->pPointConf->CommsPointHeartBeatTimems);

	pCommsRideThroughTimer->StartHeartBeat();

	enabled = true;

	//initialise as comms down - in case they never come up
	PortDown();
	if(pConf->OnDemand
	   && pConf->pPointConf->CommsPointRideThroughTimems > 0
	   && pConf->pPointConf->CommsPointRideThroughDemandPause)
		pCommsRideThroughTimer->Pause();

	PostToChannel([this,pConf]()
		{
			if(pConf->pPointConf->LinkUpIntegrityTrigger >= DNP3PointConf::LinkUpIntegrityTrigger_t::ON_FIRST)
			{
				Log.Debug("{}: Setting IntegrityScanNeeded for Enable.",Name);
				IntegrityScanNeeded = true;
			}
		});

	CheckStackState();

	PublishEvent(ConnectState::PORT_UP);
}
void DNP3MasterPort::Disable()
{
	if(!enabled)
		return;
	enabled = false;

	if(pCommandBatcher)
		pCommandBatcher->Cancel();

	pCommsRideThroughTimer->StopHeartBeat();
	pCommsRideThroughTimer->Resume();
	pCommsRideThroughTimer->FastForward();

	CheckStackState();

	PublishEvent(ConnectState::PORT_DOWN);
}

void DNP3MasterPort::PortUp()
{
	Log.Debug("{}: PortUp() called.", Name);

	//cancel the timer if we were riding through
	pCommsRideThroughTimer->Cancel();
}

void DNP3MasterPort::PortDown()
{
	Log.Debug("{}: PortDown() called.", Name);

	//trigger the ride through timer
	pCommsRideThroughTimer->Trigger();
	//but we don't want to wait if we're intentionally disabled
	if(!enabled)
		pCommsRideThroughTimer->FastForward();
}

void DNP3MasterPort::UpdateCommsPoint(bool isFailed)
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());

	// Update the comms state point if configured
	if (pConf->pPointConf->mCommsPoint.first.flags.IsSet(opendnp3::BinaryQuality::ONLINE))
	{
		Log.Debug("{}: Updating comms point ({}).", Name, isFailed ? "failed" : "good");

		auto commsEvent = std::make_shared<EventInfo>(EventType::Binary, pConf->pPointConf->mCommsPoint.second, Name);
		auto failed_val = pConf->pPointConf->mCommsPoint.first.value;
		commsEvent->SetPayload<EventType::Binary>(isFailed ? failed_val : !failed_val);
		commsEvent->SetTimestamp(msSinceEpoch()+sys_time_offset);
		PublishEvent(commsEvent);
		pDB->Set(commsEvent);
	}
}

void DNP3MasterPort::RePublishEvents()
{
	Log.Debug("{}: Re-publishing events.", Name);
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	for (auto index : pConf->pPointConf->BinaryIndexes)
	{
		auto ev = pDB->Get(EventType::Binary,index);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->AnalogIndexes)
	{
		auto ev = pDB->Get(EventType::Analog,index);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->CounterIndexes)
	{
		auto ev = pDB->Get(pConf->pPointConf->CounterEventType(index),index);
		if(ev && ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->FrozenCounterIndexes)
	{
		auto ev = pDB->Get(pConf->pPointConf->FrozenCounterEventType(index),index);
		if(ev && ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->OctetStringIndexes)
	{
		auto ev = pDB->Get(EventType::OctetString,index);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->AnalogOutputStatusIndexes)
	{
		auto ev = pDB->Get(EventType::AnalogOutputStatus,index);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
	for (auto index : pConf->pPointConf->BinaryOutputStatusIndexes)
	{
		auto ev = pDB->Get(EventType::BinaryOutputStatus,index);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
	if (pConf->pPointConf->mCommsPoint.first.flags.IsSet(opendnp3::BinaryQuality::ONLINE))
	{
		auto ev = pDB->Get(EventType::Binary,pConf->pPointConf->mCommsPoint.second);
		if(ev->HasPayload())
			PublishEvent(ev);
	}
}

void DNP3MasterPort::SetCommsGood()
{
	UpdateCommsPoint(false);
}

void DNP3MasterPort::SetCommsFailed()
{
	UpdateCommsPoint(true);

	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	if(pConf->pPointConf->SetQualityOnLinkStatus)
	{
		const auto& Set = pConf->pPointConf->FlagsToSetOnLinkStatus;
		const auto& Clear = pConf->pPointConf->FlagsToClearOnLinkStatus;
		Log.Debug("{}: SetCommsFailed(): Setting {}, clearing {}, point quality.", Name, ToString(Set), ToString(Clear));

		SetPointQuality<EventType::Binary, EventType::BinaryQuality>(pConf->pPointConf->BinaryIndexes, Set, Clear);
		SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->AnalogIndexes, Set, Clear);
		SetPointQuality<EventType::Counter, EventType::CounterQuality>(pConf->pPointConf->CounterIndexesNative, Set, Clear);
		SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->CounterIndexesAsAnalog, Set, Clear);
		SetPointQuality<EventType::FrozenCounter, EventType::FrozenCounterQuality>(pConf->pPointConf->FrozenCounterIndexesNative, Set, Clear);
		SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->FrozenCounterIndexesAsAnalog, Set, Clear);
		SetPointQuality<EventType::AnalogOutputStatus, EventType::AnalogOutputStatusQuality>(pConf->pPointConf->AnalogOutputStatusIndexes, Set, Clear);
		SetPointQuality<EventType::BinaryOutputStatus, EventType::BinaryOutputStatusQuality>(pConf->pPointConf->BinaryOutputStatusIndexes, Set, Clear);
		SetPointQuality<EventType::OctetString, EventType::OctetStringQuality>(pConf->pPointConf->OctetStringIndexes, Set, Clear);

		// An integrity scan will be needed when/if the link comes back
		// It's the only way to get the true state upstream
		// Can't just reset quality, because it would make new events for old values
		PostToChannel([this]()
			{
				Log.Debug("{}: Setting IntegrityScanNeeded for SetQualityOnLinkStatus.",Name);
				IntegrityScanNeeded = true;
			});
	}
}

void DNP3MasterPort::SetPointsStale()
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	const auto& Set = pConf->pPointConf->FlagsToSetOnStale;
	const auto& Clear = pConf->pPointConf->FlagsToClearOnStale;

	Log.Debug("{}: SetPointsStale(): Setting {}, clearing {}, point quality.", Name, ToString(Set), ToString(Clear));

	SetPointQuality<EventType::Binary, EventType::BinaryQuality>(pConf->pPointConf->BinaryIndexes, Set, Clear);
	SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->AnalogIndexes, Set, Clear);
	SetPointQuality<EventType::Counter, EventType::CounterQuality>(pConf->pPointConf->CounterIndexesNative, Set, Clear);
	SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->CounterIndexesAsAnalog, Set, Clear);
	SetPointQuality<EventType::FrozenCounter, EventType::FrozenCounterQuality>(pConf->pPointConf->FrozenCounterIndexesNative, Set, Clear);
	SetPointQuality<EventType::Analog, EventType::AnalogQuality>(pConf->pPointConf->FrozenCounterIndexesAsAnalog, Set, Clear);
	SetPointQuality<EventType::AnalogOutputStatus, EventType::AnalogOutputStatusQuality>(pConf->pPointConf->AnalogOutputStatusIndexes, Set, Clear);
	SetPointQuality<EventType::BinaryOutputStatus, EventType::BinaryOutputStatusQuality>(pConf->pPointConf->BinaryOutputStatusIndexes, Set, Clear);
	SetPointQuality<EventType::OctetString, EventType::OctetStringQuality>(pConf->pPointConf->OctetStringIndexes, Set, Clear);

	// Stale means we assume things have become out-of-date and changed in the meantime
	// An integrity scan will be needed on the next connection
	PostToChannel([this]()
		{
			Log.Debug("{}: Setting IntegrityScanNeeded after SetPointsStale().",Name);
			IntegrityScanNeeded = true;
		});
}

template <EventType etype, EventType qtype>
void DNP3MasterPort::SetPointQuality(const std::vector<uint16_t>& indexes, const QualityFlags FlagsToSet, const QualityFlags FlagsToClear)
{
	for (auto index : indexes)
	{
		auto last_event = pDB->Get(etype,index);
		auto new_qual = (last_event->GetQuality() | FlagsToSet) & ~FlagsToClear;

		auto event = std::make_shared<EventInfo>(qtype,index,Name);
		event->SetPayload<qtype>(QualityFlags(new_qual));
		event->SetTimestamp(msSinceEpoch()+sys_time_offset);
		PublishEvent(event);

		//update the EventDB event with the quality as well
		auto new_event = std::make_shared<EventInfo>(*last_event);
		new_event->SetQuality(std::move(new_qual));
		new_event->SetTimestamp(event->GetTimestamp());
		pDB->Set(new_event);
	}
}

void DNP3MasterPort::CommsHeartBeat(bool isFailed)
{
	if(isFailed)
		SetCommsFailed();
	else
		UpdateCommsPoint(isFailed); //don't call SetCommsFailed() because it does an integrity scan

	//just in case
	CheckStackState();
}

// Called by OpenDNP3 Thread Pool
// Called when a the reset/unreset status of the link layer changes (and on link up / channel down)
void DNP3MasterPort::OnStateChange(opendnp3::LinkStatus status)
{
	Log.Debug("{}: LinkStatus {}.", Name, opendnp3::LinkStatusSpec::to_human_string(status));
	pChanH->SetLinkStatus(status);
	//TODO: track a statistic - reset count
}
// Called by OpenDNP3 Thread Pool
// Called when a keep alive message (request link status) receives no response
void DNP3MasterPort::OnKeepAliveFailure()
{
	Log.Debug("{}: KeepAliveFailure() called.", Name);
	pChanH->LinkDown();
}

//calls to this will be synchronised
void DNP3MasterPort::LinkDeadnessChange(LinkDeadness from, LinkDeadness to)
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());

	if(to == LinkDeadness::LinkUpChannelUp) //must be on link up
	{
		// Update the comms state point
		PortUp();

		StartPeriodicEnableUnsol();
		StartPeriodicFreeze();

		if(pConf->pPointConf->LinkUpIntegrityTrigger == DNP3PointConf::LinkUpIntegrityTrigger_t::ON_EVERY)
		{
			Log.Debug("{}: Setting IntegrityScanNeeded for Link-up.",Name);
			IntegrityScanNeeded = true;
		}

		// Notify subscribers that a connect event has occured
		NotifyOfConnection();

		pStartupIntegrityGraceTimer->expires_from_now(std::chrono::milliseconds(pConf->pPointConf->LinkUpIntegrityGracePeriodms));
		pStartupIntegrityGraceTimer->async_wait([weak{weak_from_this()},this](asio::error_code err)
			{
				if(err) return;
				if(auto self = weak.lock())
					PostToChannel([this](){ LinkUpIntegrityIfNeeded(); });
			});

		return;
	}

	if(from == LinkDeadness::LinkUpChannelUp) //must be on link down
	{
		PortDown();

		// Notify subscribers that a disconnect event has occured
		NotifyOfDisconnection();

		StopPeriodicEnableUnsol();
		StopPeriodicFreeze();

		IntegrityScanDone = false;
		pStartupIntegrityGraceTimer->cancel();
		return;
	}
}

// Called by OpenDNP3 Thread Pool
// Called when a keep alive message receives a valid response
void DNP3MasterPort::OnKeepAliveSuccess()
{
	Log.Debug("{}: KeepAliveSuccess() called.", Name);
	pChanH->LinkUp();
}
// Called by OpenDNP3 Thread Pool
// Called when a valid response resets the keep alive timer
void DNP3MasterPort::OnKeepAliveReset()
{
	pChanH->LinkUp();
}
void DNP3MasterPort::OnReceiveIIN(const opendnp3::IINField& iin)
{
	if(Log.ShouldLog(spdlog::level::trace))
		Log.Trace("{}: OnReceiveIIN(MSB {}, LSB {}) called.", Name, iin.MSB, iin.LSB);
	pChanH->LinkUp();
	PostToChannel([this,iin]()
		{
			if(pChanH->GetLinkDeadness() == LinkDeadness::LinkUpChannelUp)
			{
				auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
				if((iin.IsSet(opendnp3::IINBit::EVENT_BUFFER_OVERFLOW) && pConf->pPointConf->IntegrityOnEventOverflowIIN) ||
				   (iin.IsSet(opendnp3::IINBit::DEVICE_RESTART) && pConf->pPointConf->IgnoreRestartIIN == false))
				{
					Log.Debug("{}: Stack executed IIN triggered integrity scan for this link session.",Name);
					IntegrityScanDone = true;
				}
				LinkUpIntegrityIfNeeded();
			}
		});
	if(iin.IsSet(opendnp3::IINBit::NEED_TIME))
	{
		//Stack did a time sync - reset the time
		last_time_sync = msSinceEpoch();
	}
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	if(pConf->pPointConf->TimeSyncPeriodms > 0 && (msSinceEpoch() - last_time_sync) > pConf->pPointConf->TimeSyncPeriodms)
	{
		last_time_sync = msSinceEpoch();
		pMaster->DoTimeSync();
	}
}

//Only to be called by posting on the pChanH strand
void DNP3MasterPort::LinkUpIntegrityIfNeeded()
{
	if(IntegrityScanNeeded)
	{
		IntegrityScanNeeded = false;
		if(IntegrityScanDone)
		{
			Log.Debug("{}: Skipping startup integrity scan (stack already did one).",Name);
			return;
		}
		Log.Debug("{}: Executing startup integrity scan.",Name);
		auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
		pMaster->ScanClasses(pConf->pPointConf->GetStartupIntegrityClassMask(),ISOEHandle);
		IntegrityScanDone = true;
	}
}

//Only call on pChanH strand - kicks off coroutine to enable unsol periodically while link is up
void DNP3MasterPort::StartPeriodicEnableUnsol()
{
	auto period = static_cast<DNP3PortConf*>(this->pConf.get())->pPointConf->PeriodicEnableUnsolms;
	auto classes = static_cast<DNP3PortConf*>(this->pConf.get())->pPointConf->GetUnsolClassMask();
	if(period == 0 || classes.IsEmpty())
		return;

	Log.Debug("{}: Starting periodic EnableUnsol (interval {}ms).", Name, period);

	std::vector<opendnp3::Header> headers;
	if(classes.HasClass1()) headers.push_back(opendnp3::Header::AllObjects(60,2));
	if(classes.HasClass2()) headers.push_back(opendnp3::Header::AllObjects(60,3));
	if(classes.HasClass3()) headers.push_back(opendnp3::Header::AllObjects(60,4));

	auto send_loop = [this,period,headers]() -> asio::awaitable<void>
			     {
				     while(pEnableUnsolTimer)
				     {
					     pEnableUnsolTimer->expires_after(std::chrono::milliseconds(period));
					     auto [ec] = co_await pEnableUnsolTimer->async_wait(asio::as_tuple(asio::use_awaitable));
					     if(ec) co_return; // cancelled

					     Log.Debug("{}: PeriodicEnableUnsol: sending ENABLE_UNSOLICITED.", Name);
					     pMaster->PerformFunction("PeriodicEnableUnsol", opendnp3::FunctionCode::ENABLE_UNSOLICITED,headers);
				     }
			     };

	pEnableUnsolTimer = pIOS->make_steady_timer();
	pIOS->co_spawn(send_loop,asio::detached);
}

//Only call on pChanH strand
void DNP3MasterPort::StopPeriodicEnableUnsol()
{
	if(pEnableUnsolTimer)
	{
		Log.Debug("{}: Stopping periodic EnableUnsol.", Name);
		pEnableUnsolTimer->cancel();
		pEnableUnsolTimer.reset();
	}
}

//Only call on pChanH strand - kicks off coroutine to freeze counters periodically while link is up
void DNP3MasterPort::StartPeriodicFreeze()
{
	const auto& pPointConf = static_cast<DNP3PortConf*>(this->pConf.get())->pPointConf;
	auto period = pPointConf->FreezeScanRatems;
	if(period == 0)
		return;

	const auto func = pPointConf->FreezeMode == DNP3PointConf::FreezeMode_t::FREEZE_CLEAR ?
	                  opendnp3::FunctionCode::FREEZE_CLEAR : opendnp3::FunctionCode::IMMED_FREEZE;

	Log.Debug("{}: Starting periodic freeze (interval {}ms).", Name, period);

	// Freeze requests always use variation 0 of the live counter group
	std::vector<opendnp3::Header> headers{opendnp3::Header::AllObjects(20,0)};

	auto send_loop = [this,period,func,headers]() -> asio::awaitable<void>
			     {
				     while(pFreezeTimer)
				     {
					     pFreezeTimer->expires_after(std::chrono::milliseconds(period));
					     auto [ec] = co_await pFreezeTimer->async_wait(asio::as_tuple(asio::use_awaitable));
					     if(ec) co_return; // cancelled

					     Log.Debug("{}: PeriodicFreeze: sending counter freeze request.", Name);
					     pMaster->PerformFunction("PeriodicFreeze", func, headers);
				     }
			     };

	pFreezeTimer = pIOS->make_steady_timer();
	pIOS->co_spawn(send_loop,asio::detached);
}

//Only call on pChanH strand
void DNP3MasterPort::StopPeriodicFreeze()
{
	if(pFreezeTimer)
	{
		Log.Debug("{}: Stopping periodic freeze.", Name);
		pFreezeTimer->cancel();
		pFreezeTimer.reset();
	}
}

TCPClientServer DNP3MasterPort::ClientOrServer()
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	if(pConf->mAddrConf.ClientServer == TCPClientServer::DEFAULT)
		return TCPClientServer::CLIENT;
	return pConf->mAddrConf.ClientServer;
}

void DNP3MasterPort::Build()
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());

	if(pConf->pPointConf->TimeSyncOnStart)
		last_time_sync = msSinceEpoch() - pConf->pPointConf->TimeSyncPeriodms - 1;

	if (!pChanH->SetChannel())
	{
		Log.Error("{}: Channel not found for masterstation.", Name);
		return;
	}

	InitEventDB();

	opendnp3::MasterStackConfig StackConfig;
	opendnp3::LinkConfig link(true);

	// Link layer configuration
	link.LocalAddr = pConf->mAddrConf.MasterAddr;
	link.RemoteAddr = pConf->mAddrConf.OutstationAddr;
	link.Timeout = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->LinkTimeoutms);
	if(pConf->pPointConf->LinkKeepAlivems == 0)
		link.KeepAliveTimeout = opendnp3::TimeDuration::Max();
	else
		link.KeepAliveTimeout = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->LinkKeepAlivems);
	link.NackConfirmedUDWhenUnreset = pConf->pPointConf->NackConfirmedUDWhenUnreset;

	StackConfig.link = link;

	// Master station configuration
	StackConfig.master.responseTimeout = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->MasterResponseTimeoutms);
	StackConfig.master.timeSyncMode = pConf->pPointConf->MasterRespondTimeSync ?
	                                  (pConf->pPointConf->LANModeTimeSync ? opendnp3::TimeSyncMode::LAN : opendnp3::TimeSyncMode::NonLAN)
	                                  : opendnp3::TimeSyncMode::None;
	StackConfig.master.disableUnsolOnStartup = pConf->pPointConf->DisableUnsolOnStartup;
	StackConfig.master.unsolClassMask = pConf->pPointConf->GetUnsolClassMask();

	//set the internal sizes of the ADPU buffers - we make it symetric by using MaxTxFragSize for both
	//	but maybe we should have separate setting???
	StackConfig.master.maxTxFragSize = pConf->pPointConf->MaxTxFragSize;
	StackConfig.master.maxRxFragSize = pConf->pPointConf->MaxTxFragSize;

	StackConfig.master.eventScanOnEventsAvailableClassMask = pConf->pPointConf->GetEventScanOnEventsAvailableClassMask();

	if(pConf->pPointConf->LinkUpIntegrityTrigger == DNP3PointConf::LinkUpIntegrityTrigger_t::NEVER)
		StackConfig.master.startupIntegrityClassMask = opendnp3::ClassField::None();
	else
		StackConfig.master.startupIntegrityClassMask = pConf->pPointConf->GetStartupIntegrityClassMask();

	//Configure mandatory integrity scans separately to the startup scan
	StackConfig.master.useAlternateMaskForForcedIntegrity = true;
	StackConfig.master.alternateIntegrityClassMask = pConf->pPointConf->GetForcedIntegrityClassMask();
	StackConfig.master.integrityOnEventOverflowIIN = pConf->pPointConf->IntegrityOnEventOverflowIIN;
	StackConfig.master.ignoreRestartIIN = pConf->pPointConf->IgnoreRestartIIN;
	StackConfig.master.retryForcedIntegrity = pConf->pPointConf->RetryForcedIntegrity;

	//TODO?: have a separate max retry time to pass to opendnp3
	StackConfig.master.taskRetryPeriod = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->TaskRetryPeriodms);
	StackConfig.master.maxTaskRetryPeriod = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->TaskRetryPeriodms);
	StackConfig.master.taskStartTimeout = opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->TaskStartTimeoutms);

	//FIXME?: hack to create a toothless shared_ptr
	//	this is needed because the main exe manages our memory
	auto wont_free = std::shared_ptr<DNP3MasterPort>(this,[](void*){});
	ISOEHandle = std::dynamic_pointer_cast<opendnp3::ISOEHandler>(wont_free);
	MasterApp = std::dynamic_pointer_cast<opendnp3::IMasterApplication>(wont_free);

	pMaster = pChanH->GetChannel()->AddMaster(Name, ISOEHandle, MasterApp, StackConfig);

	if (pMaster == nullptr)
	{
		Log.Error("{}: Error creating masterstation.", Name);
		return;
	}

	// Master Station scanning configuration
	if(pConf->pPointConf->IntegrityScanRatems > 0)
		pMaster->AddClassScan(pConf->pPointConf->GetStartupIntegrityClassMask(), opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->IntegrityScanRatems),ISOEHandle);
	if(pConf->pPointConf->EventClass1ScanRatems > 0)
		pMaster->AddClassScan(opendnp3::ClassField(opendnp3::PointClass::Class1), opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->EventClass1ScanRatems),ISOEHandle);
	if(pConf->pPointConf->EventClass2ScanRatems > 0)
		pMaster->AddClassScan(opendnp3::ClassField(opendnp3::PointClass::Class2), opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->EventClass2ScanRatems),ISOEHandle);
	if(pConf->pPointConf->EventClass3ScanRatems > 0)
		pMaster->AddClassScan(opendnp3::ClassField(opendnp3::PointClass::Class3), opendnp3::TimeDuration::Milliseconds(pConf->pPointConf->EventClass3ScanRatems),ISOEHandle);

	if(pConf->pPointConf->MaxCommandBatchPeriodms > 0 && pConf->pPointConf->MaxCommandBatchCount > 0)
	{
		CheckCommandBatchLimits();
		pCommandBatcher = std::make_shared<BatchCommandBuilder>(pMaster,
			pConf->pPointConf->MaxCommandBatchPeriodms,
			pConf->pPointConf->MaxCommandBatchCount,
			pConf->pPointConf->CommandBatchResponseWeight);
	}
}

// Warn if a full command batch is likely to be rejected or truncated
void DNP3MasterPort::CheckCommandBatchLimits()
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	const auto batchCount = pConf->pPointConf->MaxCommandBatchCount;

	// A batch is a single type, so the largest configured type sets the limit
	size_t objSize = 0;
	std::string objType;
	auto consider = [&](size_t size, const char* type)
			    {
				    if(size > objSize)
				    {
					    objSize = size;
					    objType = type;
				    }
			    };
	if(!pConf->pPointConf->ControlIndexes.empty())
		consider(CommandObjectSize<opendnp3::ControlRelayOutputBlock>::value, "CROB");
	for(auto index : pConf->pPointConf->AnalogControlIndexes)
	{
		auto it = pConf->pPointConf->AnalogControlTypes.find(index);
		auto type = (it == pConf->pPointConf->AnalogControlTypes.end()) ? EventType::BeforeRange : it->second;
		switch(type)
		{
			case EventType::AnalogOutputInt16:
				consider(CommandObjectSize<opendnp3::AnalogOutputInt16>::value, "AnalogOutputInt16");
				break;
			case EventType::AnalogOutputInt32:
				consider(CommandObjectSize<opendnp3::AnalogOutputInt32>::value, "AnalogOutputInt32");
				break;
			case EventType::AnalogOutputFloat32:
				consider(CommandObjectSize<opendnp3::AnalogOutputFloat32>::value, "AnalogOutputFloat32");
				break;
			default: //passed through as received, so could be any type
				consider(CommandObjectSize<opendnp3::AnalogOutputDouble64>::value, "AnalogOutputDouble64");
				break;
		}
	}
	if(objSize == 0)
	{
		Log.Warn("{}: Command batching is enabled, but no controls are configured.", Name);
		return;
	}

	const auto maxPerFrag = MaxCommandsPerFragment(pConf->pPointConf->MaxTxFragSize, objSize);
	if(batchCount > maxPerFrag)
		Log.Warn("{}: MaxCommandBatchCount ({}) exceeds the {} {} commands that fit in a fragment of MaxTxFragSize ({}). Large batches will fail.",
			Name, batchCount, maxPerFrag, objType, pConf->pPointConf->MaxTxFragSize);

	if(batchCount > pConf->pPointConf->MaxControlsPerRequest)
		Log.Warn("{}: MaxCommandBatchCount ({}) exceeds MaxControlsPerRequest ({}). The outstation may reject excess controls with TOO_MANY_OPS. Set MaxControlsPerRequest to the outstation's limit.",
			Name, batchCount, pConf->pPointConf->MaxControlsPerRequest);
}

template<typename T>
void DNP3MasterPort::DoDirectOperate(const T& command, uint16_t index, const opendnp3::CommandResultCallbackT& DNP3Callback, const SharedStatusCallback_t& pStatusCallback)
{
	if(pCommandBatcher)
		pCommandBatcher->DirectOperate(command, index, [pStatusCallback](CommandStatus status){ (*pStatusCallback)(status); });
	else
		pMaster->DirectOperate(command, index, DNP3Callback);
}

// Called by OpenDNP3 Thread Pool
//implement ISOEHandler
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::Binary> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::DoubleBitBinary> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::Analog> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::Counter> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::FrozenCounter> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::BinaryOutputStatus> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::AnalogOutputStatus> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::OctetString> >& meas){ LoadT(meas); }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::TimeAndInterval> >& meas){ /*LoadT(meas);*/ }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::BinaryCommandEvent> >& meas){ /*LoadT(meas);*/ }
void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::Indexed<opendnp3::AnalogCommandEvent> >& meas){ /*LoadT(meas);*/ }

template<typename T>
inline void DNP3MasterPort::LoadT(const opendnp3::ICollection<opendnp3::Indexed<T> >& meas)
{
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
	meas.ForeachItem([this,pConf](const opendnp3::Indexed<T>&pair)
		{
			auto TSO = pConf->pPointConf->TimestampOverride;
			auto event = ToODC(pair.value, pair.index, Name);
			if constexpr(!std::is_same<decltype(pair.value),opendnp3::OctetString>()) //OctetString has no time
				if (TSO == DNP3PointConf::TimestampOverride_t::ALWAYS
				    || (TSO == DNP3PointConf::TimestampOverride_t::ZERO && pair.value.time.value == 0))
					event->SetTimestamp(msSinceEpoch()+sys_time_offset);

			std::shared_ptr<const EventInfo> final_event = event;
			if constexpr(std::is_same<T,opendnp3::Counter>())
			{
				if(pConf->pPointConf->CounterEventType(pair.index) == EventType::Analog)
					final_event = ConvertEvent(event,EventType::Analog);
			}
			else if constexpr(std::is_same<T,opendnp3::FrozenCounter>())
			{
				if(pConf->pPointConf->FrozenCounterEventType(pair.index) == EventType::Analog)
					final_event = ConvertEvent(event,EventType::Analog);
			}

			bool unknown_point = !pDB->Set(final_event);
			bool publish = true;
			if(unknown_point)
			{
				auto log_level = spdlog::level::err;
				if(pConf->pPointConf->AllowUnknownIndexes)
					log_level = spdlog::level::warn;
				else
					publish = false;

				if(auto log = Log.GetLog())
					log->log(log_level, "{}: Received {} from stack for unconfigured index ({})",
						Name, ToString(final_event->GetEventType()), final_event->GetIndex());
			}

			//log an error if we get a binary that clashes with the index of our comms point
			if(pConf->pPointConf->mCommsPoint.first.flags.IsSet(opendnp3::BinaryQuality::ONLINE)
			   && final_event->GetEventType() == EventType::Binary
			   && final_event->GetIndex() == pConf->pPointConf->mCommsPoint.second)
			{
				publish = false;
				Log.Error("{}: Received Binary that clashes with comms point index ({})", Name, final_event->GetIndex());
			}

			if(publish)
				PublishEvent(final_event);
		});
}

void DNP3MasterPort::Process(const opendnp3::HeaderInfo& info, const opendnp3::ICollection<opendnp3::DNPTime>& values)
{
	values.ForeachItem([](const opendnp3::DNPTime time)
		{
			//TODO: master received time...
		});
}

void DNP3MasterPort::Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback)
{
	// If the port is disabled, fail the command
	if(!enabled)
	{
		(*pStatusCallback)(CommandStatus::UNDEFINED);
		return;
	}
	pDB->Set(event);

	if(event->GetEventType() == EventType::ConnectState)
	{
		auto state = event->GetPayload<EventType::ConnectState>();

		if(state == ConnectState::PORT_UP)
		{
			Log.Info("{}: Upstream port enabled.", Name);
			RePublishEvents();
		}

		CheckStackState();

		(*pStatusCallback)(CommandStatus::SUCCESS);
		return;
	}

	if(event->GetEventType() == EventType::TimeSync)
	{
		if(event->HasPayload())
		{
			// upstream port sync'd it's time with an external source
			// the absolute time (payload.first) is the time point that was sync'd to
			// the offset (payload.second) is what needs adding to a system clock time point to be in sync
			auto offset = event->GetPayload<EventType::TimeSync>().second;
			auto abs_time = event->GetPayload<EventType::TimeSync>().first;
			Log.Debug("{}: TimeSync event from upstream sync @ {}. System clock offset {} ms.", Name, since_epoch_to_datetime(abs_time, m_localDateTimeOptions), sys_time_offset);
			auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());
			if(pConf->pPointConf->PassThroughTimeSync)
				sys_time_offset = offset;
			if(pConf->pPointConf->PassThroughTimeSyncAction)
				pMaster->DoTimeSync();
			(*pStatusCallback)(CommandStatus::SUCCESS);
		}
		else
		{
			Log.Warn("{}: TimeSync event without payload recieved from SourcePort {}", Name, event->GetSourcePort());
			(*pStatusCallback)(CommandStatus::UNDEFINED);
		}
		return;
	}

	auto index = event->GetIndex();
	auto pConf = static_cast<DNP3PortConf*>(this->pConf.get());

	auto DNP3Callback = [=](const opendnp3::ICommandTaskResult& response)
				  {
					  auto status = CommandStatus::UNDEFINED;
					  switch (response.summary)
					  {
						  case opendnp3::TaskCompletion::SUCCESS:
							  response.ForeachItem([&](const opendnp3::CommandPointResult& point)
								  {
									  status = static_cast<odc::CommandStatus>(point.status);
								  });
							  break;
						  case opendnp3::TaskCompletion::FAILURE_RESPONSE_TIMEOUT:
							  status = CommandStatus::TIMEOUT;
							  break;
						  case opendnp3::TaskCompletion::FAILURE_BAD_RESPONSE:
						  case opendnp3::TaskCompletion::FAILURE_NO_COMMS:
						  default:
							  status = CommandStatus::UNDEFINED;
							  break;
					  }
					  (*pStatusCallback)(status);
					  return;
				  };

	switch(event->GetEventType())
	{
		case odc::EventType::ControlRelayOutputBlock:
			if(std::find(pConf->pPointConf->ControlIndexes.begin(), pConf->pPointConf->ControlIndexes.end(), index) != pConf->pPointConf->ControlIndexes.end())
			{
				Log.Debug("{}: Executing direct operate to index: {}", Name, index);

				auto lCommand = FromODC<opendnp3::ControlRelayOutputBlock>(event);
				DoOverrideControlCode(lCommand);
				DoDirectOperate(lCommand, index, DNP3Callback, pStatusCallback);
				return;
			}
			Log.Warn("{}: CROB Control sent to invalid DNP3 index: {}", Name, index);
			break;
		case odc::EventType::AnalogOutputInt16:
		case odc::EventType::AnalogOutputInt32:
		case odc::EventType::AnalogOutputFloat32:
		case odc::EventType::AnalogOutputDouble64:
			if(std::find(pConf->pPointConf->AnalogControlIndexes.begin(), pConf->pPointConf->AnalogControlIndexes.end(), index) != pConf->pPointConf->AnalogControlIndexes.end())
			{
				Log.Debug("{}: Executing analog control to index: {}", Name, index);

				// The master station may be configured to send a fixed type of analog command
				auto new_event_type = pConf->pPointConf->AnalogControlTypes[index];

				// Pass through as the same type if override isn't valid/configured
				if(new_event_type < EventType::AnalogOutputInt16 || new_event_type > EventType::AnalogOutputDouble64)
					new_event_type = event->GetEventType();

				try
				{
					// Convert to the new type if required
					auto newevent = ConvertEvent(event, new_event_type);

					switch(new_event_type)
					{
						case EventType::AnalogOutputInt16:
							DoDirectOperate(FromODC<EventType::AnalogOutputInt16>(newevent), index, DNP3Callback, pStatusCallback);
							break;
						case EventType::AnalogOutputInt32:
							DoDirectOperate(FromODC<EventType::AnalogOutputInt32>(newevent), index, DNP3Callback, pStatusCallback);
							break;
						case EventType::AnalogOutputFloat32:
							DoDirectOperate(FromODC<EventType::AnalogOutputFloat32>(newevent), index, DNP3Callback, pStatusCallback);
							break;
						case EventType::AnalogOutputDouble64:
							DoDirectOperate(FromODC<EventType::AnalogOutputDouble64>(newevent), index, DNP3Callback, pStatusCallback);
							break;
						default:
							(*pStatusCallback)(CommandStatus::NOT_SUPPORTED);
					}
				}
				catch(const std::exception& e)
				{
					Log.Error("{}: Error converting event for analog control: {}", Name, e.what());
					(*pStatusCallback)(CommandStatus::NOT_SUPPORTED);
				}
				return;
			}
			Log.Warn("{}: Analog Control sent to invalid DNP3 index: {}", Name, index);
			break;
		default:
			break;
	}
	(*pStatusCallback)(CommandStatus::NOT_SUPPORTED);
}

//DataPort function for UI
const Json::Value DNP3MasterPort::GetStatistics() const
{
	Json::Value event;

	if (auto pChan = pChanH->GetChannel())
	{
		auto ChanStats = pChan->GetStatistics();
		event["parser"]["numHeaderCrcError"] = Json::UInt(ChanStats.parser.numHeaderCrcError);
		event["parser"]["numBodyCrcError"] = Json::UInt(ChanStats.parser.numBodyCrcError);
		event["parser"]["numLinkFrameRx"] = Json::UInt(ChanStats.parser.numLinkFrameRx);
		event["parser"]["numBadLength"] = Json::UInt(ChanStats.parser.numBadLength);
		event["parser"]["numBadFunctionCode"] = Json::UInt(ChanStats.parser.numBadFunctionCode);
		event["parser"]["numBadFCV"] = Json::UInt(ChanStats.parser.numBadFCV);
		event["parser"]["numBadFCB"] = Json::UInt(ChanStats.parser.numBadFCB);
		event["channel"]["numOpen"] = Json::UInt(ChanStats.channel.numOpen);
		event["channel"]["numOpenFail"] = Json::UInt(ChanStats.channel.numOpenFail);
		event["channel"]["numClose"] = Json::UInt(ChanStats.channel.numClose);
		event["channel"]["numBytesRx"] = Json::UInt(ChanStats.channel.numBytesRx);
		event["channel"]["numBytesTx"] = Json::UInt(ChanStats.channel.numBytesTx);
		event["channel"]["numLinkFrameTx"] = Json::UInt(ChanStats.channel.numLinkFrameTx);
	}
	if (pMaster != nullptr)
	{
		auto StackStats = this->pMaster->GetStackStatistics();
		event["link"]["numBadMasterBit"] = Json::UInt(StackStats.link.numBadMasterBit);
		event["link"]["numUnexpectedFrame"] = Json::UInt(StackStats.link.numUnexpectedFrame);
		event["link"]["numUnknownDestination"] = Json::UInt(StackStats.link.numUnknownDestination);
		event["link"]["numUnknownSource"] = Json::UInt(StackStats.link.numUnknownSource);
		event["transport"]["numTransportBufferOverflow"] = Json::UInt(StackStats.transport.rx.numTransportBufferOverflow);
		event["transport"]["numTransportDiscard"] = Json::UInt(StackStats.transport.rx.numTransportDiscard);
		event["transport"]["numTransportErrorRx"] = Json::UInt(StackStats.transport.rx.numTransportErrorRx);
		event["transport"]["numTransportIgnore"] = Json::UInt(StackStats.transport.rx.numTransportIgnore);
		event["transport"]["numTransportRx"] = Json::UInt(StackStats.transport.rx.numTransportRx);
		event["transport"]["numTransportTx"] = Json::UInt(StackStats.transport.tx.numTransportTx);
	}

	return event;
}
