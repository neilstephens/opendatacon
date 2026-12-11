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
 * DNP3PointConf.cpp
 *
 *  Created on: 16/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "DNP3PointConf.h"
#include "OpenDNP3Helpers.h"
#include "Log.h"
#include <opendatacon/IOTypes.h>
#include <algorithm>
#include <opendatacon/util.h>
#include <opendnp3/app/ClassField.h>
#include <iterator>
#include <regex>


odc::EventType DNP3PointConf::CounterEventType(uint16_t index) const
{
	return std::binary_search(CounterIndexesAsAnalog.begin(),CounterIndexesAsAnalog.end(),index) ? odc::EventType::Analog : odc::EventType::Counter;
}

odc::EventType DNP3PointConf::FrozenCounterEventType(uint16_t index) const
{
	return std::binary_search(FrozenCounterIndexesAsAnalog.begin(),FrozenCounterIndexesAsAnalog.end(),index) ? odc::EventType::Analog : odc::EventType::FrozenCounter;
}

DNP3PointConf::DNP3PointConf(const std::string& FileName, const Json::Value& ConfOverrides):
	ConfigParser(FileName, ConfOverrides),
	// DNP3 Link Configuration
	LinkTimeoutms(1000),
	LinkKeepAlivems(10000),
	NackConfirmedUDWhenUnreset(true),
	// Common application stack configuration
	ServerAcceptMode(opendnp3::ServerAcceptMode::CloseNew),
	IPConnectRetryPeriodMinms(500),
	IPConnectRetryPeriodMaxms(30000),
	EnableUnsol(true),
	UnsolClass1(false),
	UnsolClass2(false),
	UnsolClass3(false),
	// Master Station configuration
	MasterResponseTimeoutms(5000), /// Application layer response timeout
	MasterRespondTimeSync(true),   /// If true, the master will do time syncs when it sees the time IIN bit from the outstation
	LANModeTimeSync(false),        /// If true, the master will use the LAN time sync mode
	DisableUnsolOnStartup(true),
	SetQualityOnLinkStatus(true),
	FlagsToSetOnLinkStatus(odc::QualityFlags::COMM_LOST),
	FlagsToClearOnLinkStatus(odc::QualityFlags::ONLINE),
	FlagsToSetOnStale(odc::QualityFlags::RESTART),
	FlagsToClearOnStale(odc::QualityFlags::ONLINE),
	CommsPointRideThroughTimems(0),
	CommsPointRideThroughDemandPause(true),
	CommsPointStaleTimems(1800000), // assume points are stale after half an hour by default
	CommsPointHeartBeatTimems(0),
	/// Which classes should be scanned if IIN 1.1/2/3 flags are set
	EventScanOnEventsAvailableClass1(false),
	EventScanOnEventsAvailableClass2(false),
	EventScanOnEventsAvailableClass3(false),
	/// Which classes should be requested in a startup integrity scans
	StartupIntegrityClass0(true),
	StartupIntegrityClass1(true),
	StartupIntegrityClass2(true),
	StartupIntegrityClass3(true),
	LinkUpIntegrityGracePeriodms(10000), /// Grace period to allow for startup integrity to be triggered by IIN flags to avoid redundant scan
	LinkUpIntegrityTrigger(LinkUpIntegrityTrigger_t::ON_FIRST),
	/// Which classes should be requested for forced integrity scans
	ForcedIntegrityClass0(true),
	ForcedIntegrityClass1(true),
	ForcedIntegrityClass2(true),
	ForcedIntegrityClass3(true),
	/// Defines whether an integrity scan will be performed when the EventBufferOverflow IIN is detected
	IntegrityOnEventOverflowIIN(true),
	/// Choose to ignore DEVICE_RESTART IIN flag. Warning: non compliant behaviour if set to true
	IgnoreRestartIIN(false),
	/// Whether to retry a integrity scan that is forced by IIN
	RetryForcedIntegrity(false),
	/// Time delay beforce retrying a failed task
	TaskRetryPeriodms(5000),
	TaskStartTimeoutms(10000),
	PeriodicEnableUnsolms(0),
	// Master Station scanning configuration
	IntegrityScanRatems(3600000),
	FreezeScanRatems(0),
	FreezeMode(FreezeMode_t::IMMED_FREEZE),
	EventClass1ScanRatems(1000),
	EventClass2ScanRatems(1000),
	EventClass3ScanRatems(1000),
	OverrideControlCode(std::pair<opendnp3::OperationType, opendnp3::TripCloseCode>(opendnp3::OperationType::Undefined, opendnp3::TripCloseCode::NUL)),
	DoAssignClassOnStartup(false),
	MaxCommandBatchCount(0),
	MaxCommandBatchPeriodms(0),
	CommandBatchResponseWeight(0.1),
	// Outstation configuration
	MaxControlsPerRequest(16),
	MaxTxFragSize(2048),
	SelectTimeoutms(10000),
	SolConfirmTimeoutms(5000),
	UnsolConfirmTimeoutms(5000),
	WaitForCommandResponses(false),
	TimeSyncOnStart(false),
	TimeSyncPeriodms(0),
	PassThroughTimeSync(false),
	PassThroughTimeSyncAction(false),
	MaxUpdateBatchCount(0),
	MaxUpdateBatchPeriodms(0),
	UpdateBatchResponseWeight(0.1),
	// Default Static Variations
	StaticBinaryResponse(opendnp3::StaticBinaryVariation::Group1Var2),
	StaticAnalogResponse(opendnp3::StaticAnalogVariation::Group30Var5),
	StaticCounterResponse(opendnp3::StaticCounterVariation::Group20Var1),
	StaticFrozenCounterResponse(opendnp3::StaticFrozenCounterVariation::Group21Var1),
	StaticAnalogOutputStatusResponse(opendnp3::StaticAnalogOutputStatusVariation::Group40Var4),
	StaticBinaryOutputStatusResponse(opendnp3::StaticBinaryOutputStatusVariation::Group10Var2),
	// Default Event Variations
	EventBinaryResponse(opendnp3::EventBinaryVariation::Group2Var2),
	EventAnalogResponse(opendnp3::EventAnalogVariation::Group32Var7),
	EventCounterResponse(opendnp3::EventCounterVariation::Group22Var1),
	EventFrozenCounterResponse(opendnp3::EventFrozenCounterVariation::Group23Var1),
	EventAnalogOutputStatusResponse(opendnp3::EventAnalogOutputStatusVariation::Group42Var8),
	EventBinaryOutputStatusResponse(opendnp3::EventBinaryOutputStatusVariation::Group11Var2),
	// Default Analog Control Type
	AnalogControlType(odc::EventType::BeforeRange),
	// Timestamp Override Alternatives
	TimestampOverride(TimestampOverride_t::ZERO),
	// Event buffer limits
	MaxBinaryEvents(1000),
	MaxAnalogEvents(1000),
	MaxCounterEvents(1000),
	MaxFrozenCounterEvents(1000),
	MaxOctetStringEvents(1000),
	MaxAnalogOutputStatusEvents(1000),
	MaxBinaryOutputStatusEvents(1000),
	AllowUnknownIndexes(true)
{
	ProcessFile();
}

opendnp3::ClassField DNP3PointConf::GetUnsolClassMask()
{
	return opendnp3::ClassField(true,UnsolClass1,UnsolClass2,UnsolClass3);
}

opendnp3::ClassField DNP3PointConf::GetEventScanOnEventsAvailableClassMask()
{
	return opendnp3::ClassField(false,EventScanOnEventsAvailableClass1,
		EventScanOnEventsAvailableClass2,EventScanOnEventsAvailableClass3);
}

opendnp3::ClassField DNP3PointConf::GetStartupIntegrityClassMask()
{
	return opendnp3::ClassField(StartupIntegrityClass0,StartupIntegrityClass1,
		StartupIntegrityClass2,StartupIntegrityClass3);
}

opendnp3::ClassField DNP3PointConf::GetForcedIntegrityClassMask()
{
	return opendnp3::ClassField(ForcedIntegrityClass0,ForcedIntegrityClass1,
		ForcedIntegrityClass2,ForcedIntegrityClass3);
}

opendnp3::PointClass GetClass(Json::Value JPoint)
{
	opendnp3::PointClass clazz = opendnp3::PointClass::Class1;
	if(JPoint.isMember("Class"))
	{
		if(JPoint["Class"].isUInt())
		{
			switch(JPoint["Class"].asUInt())
			{
				case 0:
					clazz = opendnp3::PointClass::Class0;
					break;
				case 1:
					clazz = opendnp3::PointClass::Class1;
					break;
				case 2:
					clazz = opendnp3::PointClass::Class2;
					break;
				case 3:
					clazz = opendnp3::PointClass::Class3;
					break;
				default:
					Log.Error("Invalid class for Point: '{}'", JPoint.toStyledString());
					break;
			}
		}
	}
	return clazz;
}

void DNP3PointConf::ProcessElements(const Json::Value& JSONRoot)
{
	if(!JSONRoot.isObject()) return;

	// DNP3 Link Configuration
	if (JSONRoot.isMember("LinkNumRetry"))
		Log.Error("Use of 'LinkNumRetry' is deprecated");
	if (JSONRoot.isMember("LinkTimeoutms"))
		LinkTimeoutms = JSONRoot["LinkTimeoutms"].asUInt();
	if (JSONRoot.isMember("LinkKeepAlivems"))
		LinkKeepAlivems = JSONRoot["LinkKeepAlivems"].asUInt();
	if (JSONRoot.isMember("NackConfirmedUDWhenUnreset"))
		NackConfirmedUDWhenUnreset = JSONRoot["NackConfirmedUDWhenUnreset"].asBool();
	if (JSONRoot.isMember("LinkUseConfirms"))
		Log.Error("Use of 'LinkUseConfirms' is deprecated, opendnp3 no long support data-link layer confirms. They're always off '{}'", JSONRoot["LinkUseConfirms"].toStyledString());
	if (JSONRoot.isMember("UseConfirms"))
		Log.Error("Use of 'UseConfirms' is deprecated, opendnp3 no long support data-link layer confirms. They're always off '{}'", JSONRoot["UseConfirms"].toStyledString());

	// Common application configuration
	if (JSONRoot.isMember("ServerAcceptMode"))
	{
		if(JSONRoot["ServerAcceptMode"].asString() == "CloseNew")
			ServerAcceptMode = opendnp3::ServerAcceptMode::CloseNew;
		else if(JSONRoot["ServerAcceptMode"].asString() == "CloseExisting")
			ServerAcceptMode = opendnp3::ServerAcceptMode::CloseExisting;
		else
			Log.Error("Invalid ServerAcceptMode : '{}'", JSONRoot["ServerAcceptMode"].asString());
	}
	if (JSONRoot.isMember("TCPConnectRetryPeriodMinms"))
	{
		IPConnectRetryPeriodMinms = JSONRoot["TCPConnectRetryPeriodMinms"].asUInt();
		Log.Warn("TCPConnectRetryPeriodMinms is deprecated, use IPConnectRetryPeriodMinms instead");
	}
	if (JSONRoot.isMember("TCPConnectRetryPeriodMaxms"))
	{
		IPConnectRetryPeriodMaxms = JSONRoot["TCPConnectRetryPeriodMaxms"].asUInt();
		Log.Warn("TCPConnectRetryPeriodMaxms is deprecated, use IPConnectRetryPeriodMaxms instead");
	}
	if (JSONRoot.isMember("IPConnectRetryPeriodMinms"))
		IPConnectRetryPeriodMinms = JSONRoot["IPConnectRetryPeriodMinms"].asUInt();
	if (JSONRoot.isMember("IPConnectRetryPeriodMaxms"))
		IPConnectRetryPeriodMaxms = JSONRoot["IPConnectRetryPeriodMaxms"].asUInt();
	if (JSONRoot.isMember("EnableUnsol"))
		EnableUnsol = JSONRoot["EnableUnsol"].asBool();
	if (JSONRoot.isMember("UnsolClass1"))
		UnsolClass1 = JSONRoot["UnsolClass1"].asBool();
	if (JSONRoot.isMember("UnsolClass2"))
		UnsolClass2 = JSONRoot["UnsolClass2"].asBool();
	if (JSONRoot.isMember("UnsolClass3"))
		UnsolClass3 = JSONRoot["UnsolClass3"].asBool();
	if (JSONRoot.isMember("TimeSyncOnStart"))
		TimeSyncOnStart = JSONRoot["TimeSyncOnStart"].asBool();
	if (JSONRoot.isMember("TimeSyncPeriodms"))
		TimeSyncPeriodms = JSONRoot["TimeSyncPeriodms"].asUInt64();
	if (JSONRoot.isMember("PassThroughTimeSync"))
		PassThroughTimeSync = JSONRoot["PassThroughTimeSync"].asBool();
	if (JSONRoot.isMember("PassThroughTimeSyncAction"))
		PassThroughTimeSyncAction = JSONRoot["PassThroughTimeSyncAction"].asBool();
	if (JSONRoot.isMember("MaxUpdateBatchCount"))
		MaxUpdateBatchCount = JSONRoot["MaxUpdateBatchCount"].asUInt();
	if (JSONRoot.isMember("MaxUpdateBatchPeriodms"))
		MaxUpdateBatchPeriodms = JSONRoot["MaxUpdateBatchPeriodms"].asUInt();
	if (JSONRoot.isMember("UpdateBatchResponseWeight"))
	{
		double val = JSONRoot["UpdateBatchResponseWeight"].asDouble();
		if(val < 0.0 || val > 1.0)
			Log.Error("UpdateBatchResponseWeight should be between 0.0 and 1.0, got {}", val);
		else
			UpdateBatchResponseWeight = val;
	}

	// Master Station configuration
	if (JSONRoot.isMember("MaxCommandBatchCount"))
		MaxCommandBatchCount = JSONRoot["MaxCommandBatchCount"].asUInt();
	if (JSONRoot.isMember("MaxCommandBatchPeriodms"))
		MaxCommandBatchPeriodms = JSONRoot["MaxCommandBatchPeriodms"].asUInt();
	if (JSONRoot.isMember("CommandBatchResponseWeight"))
	{
		double val = JSONRoot["CommandBatchResponseWeight"].asDouble();
		if(val < 0.0 || val > 1.0)
			Log.Error("CommandBatchResponseWeight should be between 0.0 and 1.0, got {}", val);
		else
			CommandBatchResponseWeight = val;
	}
	if (JSONRoot.isMember("MasterResponseTimeoutms"))
		MasterResponseTimeoutms = JSONRoot["MasterResponseTimeoutms"].asUInt();
	if (JSONRoot.isMember("MasterRespondTimeSync"))
		MasterRespondTimeSync = JSONRoot["MasterRespondTimeSync"].asBool();
	if (JSONRoot.isMember("LANModeTimeSync"))
		LANModeTimeSync = JSONRoot["LANModeTimeSync"].asBool();
	if (JSONRoot.isMember("DoUnsolOnStartup"))
	{
		Log.Warn("DoUnsolOnStartup is deprecated because it had a non-compliant default, use DisableUnsolOnStartup=false if you really want non-compliant behaviour");
	}
	/// If true, the master will disable unsol on startup (warning: setting false produces non-compliant behaviour)
	if (JSONRoot.isMember("DisableUnsolOnStartup"))
		DisableUnsolOnStartup = JSONRoot["DisableUnsolOnStartup"].asBool();
	if (JSONRoot.isMember("SetQualityOnLinkStatus"))
		SetQualityOnLinkStatus = JSONRoot["SetQualityOnLinkStatus"].asBool();
	if (JSONRoot.isMember("FlagsToSetOnLinkStatus"))
		FlagsToSetOnLinkStatus = odc::QualityFlagsFromString(JSONRoot["FlagsToSetOnLinkStatus"].asString());
	if (JSONRoot.isMember("FlagsToClearOnLinkStatus"))
		FlagsToClearOnLinkStatus = odc::QualityFlagsFromString(JSONRoot["FlagsToClearOnLinkStatus"].asString());
	if (JSONRoot.isMember("FlagsToSetOnStale"))
		FlagsToSetOnStale = odc::QualityFlagsFromString(JSONRoot["FlagsToSetOnStale"].asString());
	if (JSONRoot.isMember("FlagsToClearOnStale"))
		FlagsToClearOnStale = odc::QualityFlagsFromString(JSONRoot["FlagsToClearOnStale"].asString());

	/// Which classes should be scanned if IIN 1.1/2/3 flags are set
	if (JSONRoot.isMember("EventScanOnEventsAvailableClass1"))
		EventScanOnEventsAvailableClass1 = JSONRoot["EventScanOnEventsAvailableClass1"].asBool();
	if (JSONRoot.isMember("EventScanOnEventsAvailableClass2"))
		EventScanOnEventsAvailableClass2 = JSONRoot["EventScanOnEventsAvailableClass2"].asBool();
	if (JSONRoot.isMember("EventScanOnEventsAvailableClass3"))
		EventScanOnEventsAvailableClass3 = JSONRoot["EventScanOnEventsAvailableClass3"].asBool();

	/// Which classes should be requested in a startup integrity scan
	if (JSONRoot.isMember("StartupIntegrityClass0"))
		StartupIntegrityClass0 = JSONRoot["StartupIntegrityClass0"].asBool();
	if (JSONRoot.isMember("StartupIntegrityClass1"))
		StartupIntegrityClass1 = JSONRoot["StartupIntegrityClass1"].asBool();
	if (JSONRoot.isMember("StartupIntegrityClass2"))
		StartupIntegrityClass2 = JSONRoot["StartupIntegrityClass2"].asBool();
	if (JSONRoot.isMember("StartupIntegrityClass3"))
		StartupIntegrityClass3 = JSONRoot["StartupIntegrityClass3"].asBool();
	if (JSONRoot.isMember("LinkUpIntegrityGracePeriodms"))
		LinkUpIntegrityGracePeriodms = JSONRoot["LinkUpIntegrityGracePeriodms"].asUInt();
	if (JSONRoot.isMember("LinkUpIntegrityTrigger"))
	{
		auto trig_str = JSONRoot["LinkUpIntegrityTrigger"].asString();
		if(trig_str == "NEVER")
			LinkUpIntegrityTrigger = LinkUpIntegrityTrigger_t::NEVER;
		else if(trig_str == "ON_FIRST")
			LinkUpIntegrityTrigger = LinkUpIntegrityTrigger_t::ON_FIRST;
		else if(trig_str == "ON_DEMAND")
			LinkUpIntegrityTrigger = LinkUpIntegrityTrigger_t::ON_DEMAND;
		else if(trig_str == "ON_EVERY")
			LinkUpIntegrityTrigger = LinkUpIntegrityTrigger_t::ON_EVERY;
		else
		{
			Log.Error("Invalid LinkUpIntegrityTrigger: {}, should be NEVER, ON_FIRST, ON_DEMAND, or ON_EVERY - defaulting to ON_FIRST", trig_str);
		}
	}
	/// Which classes should be requested for forced integrity scans
	if (JSONRoot.isMember("ForcedIntegrityClass0"))
		ForcedIntegrityClass0 = JSONRoot["ForcedIntegrityClass0"].asBool();
	if (JSONRoot.isMember("ForcedIntegrityClass1"))
		ForcedIntegrityClass1 = JSONRoot["ForcedIntegrityClass1"].asBool();
	if (JSONRoot.isMember("ForcedIntegrityClass2"))
		ForcedIntegrityClass2 = JSONRoot["ForcedIntegrityClass2"].asBool();
	if (JSONRoot.isMember("ForcedIntegrityClass3"))
		ForcedIntegrityClass3 = JSONRoot["ForcedIntegrityClass3"].asBool();
	/// Defines whether an integrity scan will be performed when the EventBufferOverflow IIN is detected
	if (JSONRoot.isMember("IntegrityOnEventOverflowIIN"))
		IntegrityOnEventOverflowIIN = JSONRoot["IntegrityOnEventOverflowIIN"].asBool();
	/// Choose to ignore DEVICE_RESTART IIN flag. Warning: non compliant behaviour if set to true
	if (JSONRoot.isMember("IgnoreRestartIIN"))
		IgnoreRestartIIN = JSONRoot["IgnoreRestartIIN"].asBool();
	/// Whether to retry a integrity scan that is forced by IIN
	if (JSONRoot.isMember("RetryForcedIntegrity"))
		RetryForcedIntegrity = JSONRoot["RetryForcedIntegrity"].asBool();
	/// Time delay beforce retrying a failed task
	if (JSONRoot.isMember("TaskRetryPeriodms"))
		TaskRetryPeriodms = JSONRoot["TaskRetryPeriodms"].asUInt();
	// Master Station task start timeout
	if (JSONRoot.isMember("TaskStartTimeoutms"))
		TaskStartTimeoutms = JSONRoot["TaskStartTimeoutms"].asUInt();
	if (JSONRoot.isMember("PeriodicEnableUnsolms"))
		PeriodicEnableUnsolms = JSONRoot["PeriodicEnableUnsolms"].asUInt();

	// Comms Point Configuration
	if (JSONRoot.isMember("CommsPoint"))
	{
		if(JSONRoot["CommsPoint"].isMember("Index") && JSONRoot["CommsPoint"].isMember("FailValue"))
		{
			opendnp3::Flags flags;
			flags.Set(opendnp3::BinaryQuality::ONLINE);
			mCommsPoint.first = opendnp3::Binary(JSONRoot["CommsPoint"]["FailValue"].asBool(), flags);
			mCommsPoint.second = JSONRoot["CommsPoint"]["Index"].asUInt();
		}
		else
		{
			Log.Error("CommsPoint needs an 'Index' and a 'FailValue'.");
		}
		if(JSONRoot["CommsPoint"].isMember("RideThroughTimems"))
			CommsPointRideThroughTimems = JSONRoot["CommsPoint"]["RideThroughTimems"].asUInt();
		if(JSONRoot["CommsPoint"].isMember("RideThroughDemandPause"))
			CommsPointRideThroughDemandPause = JSONRoot["CommsPoint"]["RideThroughDemandPause"].asBool();
		if(JSONRoot["CommsPoint"].isMember("HeartBeatTimems"))
			CommsPointHeartBeatTimems = JSONRoot["CommsPoint"]["HeartBeatTimems"].asUInt();
		if(JSONRoot["CommsPoint"].isMember("StaleTimems"))
			CommsPointStaleTimems = JSONRoot["CommsPoint"]["StaleTimems"].asUInt();
	}

	// Master Station scanning configuration
	if (JSONRoot.isMember("IntegrityScanRatems"))
		IntegrityScanRatems = JSONRoot["IntegrityScanRatems"].asUInt();
	if (JSONRoot.isMember("FreezeScanRatems"))
		FreezeScanRatems = JSONRoot["FreezeScanRatems"].asUInt();
	if (JSONRoot.isMember("FreezeMode"))
	{
		const auto mode = JSONRoot["FreezeMode"].asString();
		if (mode == "IMMED_FREEZE")
			FreezeMode = FreezeMode_t::IMMED_FREEZE;
		else if (mode == "FREEZE_CLEAR")
			FreezeMode = FreezeMode_t::FREEZE_CLEAR;
		else
			Log.Error("Invalid FreezeMode: {}, should be IMMED_FREEZE or FREEZE_CLEAR - defaulting to IMMED_FREEZE", mode);
	}
	if (JSONRoot.isMember("EventClass1ScanRatems"))
		EventClass1ScanRatems = JSONRoot["EventClass1ScanRatems"].asUInt();
	if (JSONRoot.isMember("EventClass2ScanRatems"))
		EventClass2ScanRatems = JSONRoot["EventClass2ScanRatems"].asUInt();
	if (JSONRoot.isMember("EventClass3ScanRatems"))
		EventClass3ScanRatems = JSONRoot["EventClass3ScanRatems"].asUInt();

	if (JSONRoot.isMember("DoAssignClassOnStartup"))
		DoAssignClassOnStartup = JSONRoot["DoAssignClassOnStartup"].asBool();

	if (JSONRoot.isMember("OverrideControlCode"))
	{
		OverrideControlCode.second = opendnp3::TripCloseCode::NUL;
		if (JSONRoot["OverrideControlCode"].asString() == "PULSE_ON")
			OverrideControlCode.first = opendnp3::OperationType::PULSE_ON;
		if (JSONRoot["OverrideControlCode"].asString() == "PULSE_OFF")
			OverrideControlCode.first = opendnp3::OperationType::PULSE_OFF;
		if (JSONRoot["OverrideControlCode"].asString() == "PULSE")
			OverrideControlCode.first = opendnp3::OperationType::PULSE_ON;
		if (JSONRoot["OverrideControlCode"].asString() == "LATCH_OFF")
			OverrideControlCode.first = opendnp3::OperationType::LATCH_OFF;
		if (JSONRoot["OverrideControlCode"].asString() == "LATCH_ON")
			OverrideControlCode.first = opendnp3::OperationType::LATCH_ON;
		if (JSONRoot["OverrideControlCode"].asString() == "PULSE_CLOSE")
		{
			OverrideControlCode.first = opendnp3::OperationType::PULSE_ON;
			OverrideControlCode.second = opendnp3::TripCloseCode::TRIP;
		}
		if (JSONRoot["OverrideControlCode"].asString() == "PULSE_TRIP")
		{
			OverrideControlCode.first = opendnp3::OperationType::PULSE_ON;
			OverrideControlCode.second = opendnp3::TripCloseCode::CLOSE;
		}
		if (JSONRoot["OverrideControlCode"].asString() == "NUL")
			OverrideControlCode.first = opendnp3::OperationType::NUL;
	}

	// Outstation configuration
	if (JSONRoot.isMember("MaxControlsPerRequest"))
		MaxControlsPerRequest = JSONRoot["MaxControlsPerRequest"].asUInt();
	if (JSONRoot.isMember("MaxTxFragSize"))
		MaxTxFragSize = JSONRoot["MaxTxFragSize"].asUInt();
	if (JSONRoot.isMember("SelectTimeoutms"))
		SelectTimeoutms = JSONRoot["SelectTimeoutms"].asUInt();
	if (JSONRoot.isMember("SolConfirmTimeoutms"))
		SolConfirmTimeoutms = JSONRoot["SolConfirmTimeoutms"].asUInt();
	if (JSONRoot.isMember("UnsolConfirmTimeoutms"))
		UnsolConfirmTimeoutms = JSONRoot["UnsolConfirmTimeoutms"].asUInt();
	if (JSONRoot.isMember("WaitForCommandResponses"))
		WaitForCommandResponses = JSONRoot["WaitForCommandResponses"].asBool();

	// Default Static Variations
	if (JSONRoot.isMember("StaticBinaryResponse"))
		StaticBinaryResponse = StringToStaticBinaryResponse(JSONRoot["StaticBinaryResponse"].asString());
	if (JSONRoot.isMember("StaticAnalogResponse"))
		StaticAnalogResponse = StringToStaticAnalogResponse(JSONRoot["StaticAnalogResponse"].asString());
	if (JSONRoot.isMember("StaticCounterResponse"))
		StaticCounterResponse = StringToStaticCounterResponse(JSONRoot["StaticCounterResponse"].asString());
	if (JSONRoot.isMember("StaticFrozenCounterResponse"))
		StaticFrozenCounterResponse = StringToStaticFrozenCounterResponse(JSONRoot["StaticFrozenCounterResponse"].asString());
	if (JSONRoot.isMember("StaticAnalogOutputStatusResponse"))
		StaticAnalogOutputStatusResponse = StringToStaticAnalogOutputStatusResponse(JSONRoot["StaticAnalogOutputStatusResponse"].asString());
	if (JSONRoot.isMember("StaticBinaryOutputStatusResponse"))
		StaticBinaryOutputStatusResponse = StringToStaticBinaryOutputStatusResponse(JSONRoot["StaticBinaryOutputStatusResponse"].asString());

	// Default Event Variations
	if (JSONRoot.isMember("EventBinaryResponse"))
		EventBinaryResponse = StringToEventBinaryResponse(JSONRoot["EventBinaryResponse"].asString());
	if (JSONRoot.isMember("EventAnalogResponse"))
		EventAnalogResponse = StringToEventAnalogResponse(JSONRoot["EventAnalogResponse"].asString());
	if (JSONRoot.isMember("EventCounterResponse"))
		EventCounterResponse = StringToEventCounterResponse(JSONRoot["EventCounterResponse"].asString());
	if (JSONRoot.isMember("EventBinaryOutputStatusResponse"))
		EventBinaryOutputStatusResponse = StringToEventBinaryOutputStatusResponse(JSONRoot["EventBinaryOutputStatusResponse"].asString());
	if (JSONRoot.isMember("EventFrozenCounterResponse"))
		EventFrozenCounterResponse = StringToEventFrozenCounterResponse(JSONRoot["EventFrozenCounterResponse"].asString());
	if (JSONRoot.isMember("EventAnalogOutputStatusResponse"))
		EventAnalogOutputStatusResponse = StringToEventAnalogOutputStatusResponse(JSONRoot["EventAnalogOutputStatusResponse"].asString());

	//Default Analog Control Type
	if (JSONRoot.isMember("AnalogControlType"))
	{
		AnalogControlType = odc::EventTypeFromString(JSONRoot["AnalogControlType"].asString());
		if(AnalogControlType < odc::EventType::AnalogOutputInt16 || AnalogControlType > odc::EventType::AnalogOutputDouble64)
		{
			Log.Error("Invalid AnalogControlType: '{}', should be one of the following: AnalogOutputInt16, AnalogOutputInt32, AnalogOutputFloat32, AnalogOutputDouble64 - defaulting to pass-through", JSONRoot["AnalogControlType"].asString());
			AnalogControlType = odc::EventType::BeforeRange;
		}
	}

	// Timestamp Override Alternatives
	if (JSONRoot.isMember("TimestampOverride"))
	{
		if (JSONRoot["TimestampOverride"].asString() == "ALWAYS")
			TimestampOverride = DNP3PointConf::TimestampOverride_t::ALWAYS;
		else if (JSONRoot["TimestampOverride"].asString() == "ZERO")
			TimestampOverride = DNP3PointConf::TimestampOverride_t::ZERO;
		else if (JSONRoot["TimestampOverride"].asString() == "NEVER")
			TimestampOverride = DNP3PointConf::TimestampOverride_t::NEVER;
		else
		{
			Log.Error("Invalid TimestampOverride: {}, should be ALWAYS, ZERO, or NEVER - defaulting to ZERO", JSONRoot["TimestampOverride"].asString());
		}
	}

	// Event buffer limits
	auto cap_evenbuffer_size = [&](const std::string& eb_key) -> uint16_t
					   {
						   const auto EBsize = JSONRoot[eb_key].asUInt();
						   if(EBsize > std::numeric_limits<uint16_t>::max())
						   {
							   Log.Error("Max size for DNP3 event buffer capped. Reduced {} from {} to {}. Set in config to avoid this error.", eb_key, EBsize, std::numeric_limits<uint16_t>::max());
							   return std::numeric_limits<uint16_t>::max();
						   }
						   return EBsize;
					   };

	if (JSONRoot.isMember("MaxBinaryEvents"))
		MaxBinaryEvents = cap_evenbuffer_size("MaxBinaryEvents");
	if (JSONRoot.isMember("MaxAnalogEvents"))
		MaxAnalogEvents = cap_evenbuffer_size("MaxAnalogEvents");
	if (JSONRoot.isMember("MaxCounterEvents"))
		MaxCounterEvents = cap_evenbuffer_size("MaxCounterEvents");
	if (JSONRoot.isMember("MaxFrozenCounterEvents"))
		MaxFrozenCounterEvents = cap_evenbuffer_size("MaxFrozenCounterEvents");
	if (JSONRoot.isMember("MaxOctetStringEvents"))
		MaxOctetStringEvents = cap_evenbuffer_size("MaxOctetStringEvents");
	if (JSONRoot.isMember("MaxAnalogOutputStatusEvents"))
		MaxAnalogOutputStatusEvents = cap_evenbuffer_size("MaxAnalogOutputStatusEvents");
	if (JSONRoot.isMember("MaxBinaryOutputStatusEvents"))
		MaxBinaryOutputStatusEvents = cap_evenbuffer_size("MaxBinaryOutputStatusEvents");

	if (JSONRoot.isMember("AllowUnknownIndexes"))
		AllowUnknownIndexes = JSONRoot["AllowUnknownIndexes"].asBool();

	auto GetIndexRange = [](const auto& PointArrayElement) -> std::tuple<bool,size_t,size_t>
				   {
					   size_t start, stop;
					   if(PointArrayElement.isMember("Index"))
						   start = stop = PointArrayElement["Index"].asUInt();
					   else if(PointArrayElement["Range"].isMember("Start") && PointArrayElement["Range"].isMember("Stop"))
					   {
						   start = PointArrayElement["Range"]["Start"].asUInt();
						   stop = PointArrayElement["Range"]["Stop"].asUInt();
					   }
					   else
					   {
						   Log.Error("A point needs an \"Index\" or a \"Range\" with a \"Start\" and a \"Stop\" : '{}'", PointArrayElement.toStyledString());
						   return {false,0,0};
					   }
					   return {true,start,stop};
				   };

	//TODO: remove stale code from way back when removing a point on-the-fly was a thing
	// although overrides and inherits can process a point for a second time...
	auto InsertOrDeleteIndex = [](const auto& PointArrayElement, auto& IndexVec, auto index) -> bool
					   {
						   if (std::find(IndexVec.begin(),IndexVec.end(),index) == IndexVec.end())
							   IndexVec.push_back(index);

						   auto start_val = PointArrayElement["StartVal"].asString();
						   if (start_val == "D")
						   {
							   auto it = std::find(IndexVec.begin(),IndexVec.end(),index);
							   IndexVec.erase(it);
							   return false;
						   }
						   return true;
					   };

	//common point configuration
	if(JSONRoot.isMember("Analogs"))
	{
		const auto Analogs = JSONRoot["Analogs"];
		for(Json::ArrayIndex n = 0; n < Analogs.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(Analogs[n]);
			if(!success)
				continue;

			double deadband = 0;
			if(Analogs[n].isMember("Deadband"))
			{
				deadband = Analogs[n]["Deadband"].asDouble();
			}

			for(auto index = start; index <= stop; index++)
			{
				AnalogClasses[index] = GetClass(Analogs[n]);
				if (Analogs[n].isMember("StaticAnalogResponse"))
					StaticAnalogResponses[index] = StringToStaticAnalogResponse(Analogs[n]["StaticAnalogResponse"].asString());
				if (Analogs[n].isMember("EventAnalogResponse"))
					EventAnalogResponses[index] = StringToEventAnalogResponse(Analogs[n]["EventAnalogResponse"].asString());

				AnalogDeadbands[index] = deadband;

				if(!InsertOrDeleteIndex(Analogs[n],AnalogIndexes,index))
				{
					if(AnalogStartVals.count(index))
						AnalogStartVals.erase(index);
					if(AnalogClasses.count(index))
						AnalogClasses.erase(index);
					StaticAnalogResponses.erase(index);
					EventAnalogResponses.erase(index);
					AnalogDeadbands.erase(index);
					continue;
				}

				if(Analogs[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = Analogs[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::AnalogQuality::COMM_LOST);
						AnalogStartVals[index] = opendnp3::Analog(0,flags);
					}
					else
					{
						flags.Set(opendnp3::AnalogQuality::ONLINE);
						AnalogStartVals[index] = opendnp3::Analog(std::stod(start_val),flags);
					}
				}
				else if(AnalogStartVals.count(index))
					AnalogStartVals.erase(index);
			}
		}
		std::sort(AnalogIndexes.begin(),AnalogIndexes.end());
	}

	if(JSONRoot.isMember("Counters"))
	{
		const auto Counters = JSONRoot["Counters"];
		for(Json::ArrayIndex n = 0; n < Counters.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(Counters[n]);
			if(!success)
				continue;

			uint32_t deadband = 0;
			if(Counters[n].isMember("Deadband"))
				deadband = Counters[n]["Deadband"].asUInt();

			for(auto index = start; index <= stop; index++)
			{
				CounterClasses[index] = GetClass(Counters[n]);
				if (Counters[n].isMember("StaticCounterResponse"))
					StaticCounterResponses[index] = StringToStaticCounterResponse(Counters[n]["StaticCounterResponse"].asString());
				if (Counters[n].isMember("EventCounterResponse"))
					EventCounterResponses[index] = StringToEventCounterResponse(Counters[n]["EventCounterResponse"].asString());

				CounterDeadbands[index] = deadband;

				if(Counters[n].isMember("Type"))
				{
					if(Counters[n]["Type"].asString() == "Analog")
					{
						if(std::find(CounterIndexesAsAnalog.begin(),CounterIndexesAsAnalog.end(),index) == CounterIndexesAsAnalog.end())
							CounterIndexesAsAnalog.push_back(index);
					}
					else
						Log.Error("Invalid Counters Type: '{}', only 'Analog' is supported - leaving index {} native", Counters[n]["Type"].asString(), index);
				}

				if(!InsertOrDeleteIndex(Counters[n],CounterIndexes,index))
				{
					CounterIndexesAsAnalog.erase(std::remove(CounterIndexesAsAnalog.begin(),CounterIndexesAsAnalog.end(),index),CounterIndexesAsAnalog.end());
					CounterStartVals.erase(index);
					CounterClasses.erase(index);
					StaticCounterResponses.erase(index);
					EventCounterResponses.erase(index);
					CounterDeadbands.erase(index);
					continue;
				}

				if(Counters[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = Counters[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::CounterQuality::COMM_LOST);
						CounterStartVals[index] = opendnp3::Counter(0,flags);
					}
					else
					{
						flags.Set(opendnp3::CounterQuality::ONLINE);
						CounterStartVals[index] = opendnp3::Counter(static_cast<uint32_t>(std::stoul(start_val)),flags);
					}
				}
				else
					CounterStartVals.erase(index);
			}
		}
		std::sort(CounterIndexes.begin(),CounterIndexes.end());
		std::sort(CounterIndexesAsAnalog.begin(),CounterIndexesAsAnalog.end());
		CounterIndexesNative.clear();
		std::set_difference(CounterIndexes.begin(),CounterIndexes.end(),CounterIndexesAsAnalog.begin(),CounterIndexesAsAnalog.end(),std::back_inserter(CounterIndexesNative));
	}

	if(JSONRoot.isMember("FrozenCounters"))
	{
		const auto FrozenCounters = JSONRoot["FrozenCounters"];
		for(Json::ArrayIndex n = 0; n < FrozenCounters.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(FrozenCounters[n]);
			if(!success)
				continue;

			uint32_t deadband = 0;
			if(FrozenCounters[n].isMember("Deadband"))
				deadband = FrozenCounters[n]["Deadband"].asUInt();

			for(auto index = start; index <= stop; index++)
			{
				FrozenCounterClasses[index] = GetClass(FrozenCounters[n]);
				if (FrozenCounters[n].isMember("StaticFrozenCounterResponse"))
					StaticFrozenCounterResponses[index] = StringToStaticFrozenCounterResponse(FrozenCounters[n]["StaticFrozenCounterResponse"].asString());
				if (FrozenCounters[n].isMember("EventFrozenCounterResponse"))
					EventFrozenCounterResponses[index] = StringToEventFrozenCounterResponse(FrozenCounters[n]["EventFrozenCounterResponse"].asString());

				FrozenCounterDeadbands[index] = deadband;

				if(FrozenCounters[n].isMember("Type"))
				{
					if(FrozenCounters[n]["Type"].asString() == "Analog")
					{
						if(std::find(FrozenCounterIndexesAsAnalog.begin(),FrozenCounterIndexesAsAnalog.end(),index) == FrozenCounterIndexesAsAnalog.end())
							FrozenCounterIndexesAsAnalog.push_back(index);
					}
					else
						Log.Error("Invalid FrozenCounters Type: '{}', only 'Analog' is supported - leaving index {} native", FrozenCounters[n]["Type"].asString(), index);
				}

				if(!InsertOrDeleteIndex(FrozenCounters[n],FrozenCounterIndexes,index))
				{
					FrozenCounterIndexesAsAnalog.erase(std::remove(FrozenCounterIndexesAsAnalog.begin(),FrozenCounterIndexesAsAnalog.end(),index),FrozenCounterIndexesAsAnalog.end());
					FrozenCounterStartVals.erase(index);
					FrozenCounterClasses.erase(index);
					StaticFrozenCounterResponses.erase(index);
					EventFrozenCounterResponses.erase(index);
					FrozenCounterDeadbands.erase(index);
					continue;
				}

				if(FrozenCounters[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = FrozenCounters[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::CounterQuality::COMM_LOST);
						FrozenCounterStartVals[index] = opendnp3::FrozenCounter(0,flags);
					}
					else
					{
						flags.Set(opendnp3::CounterQuality::ONLINE);
						FrozenCounterStartVals[index] = opendnp3::FrozenCounter(static_cast<uint32_t>(std::stoul(start_val)),flags);
					}
				}
				else
					FrozenCounterStartVals.erase(index);
			}
		}
		std::sort(FrozenCounterIndexes.begin(),FrozenCounterIndexes.end());
		std::sort(FrozenCounterIndexesAsAnalog.begin(),FrozenCounterIndexesAsAnalog.end());
		FrozenCounterIndexesNative.clear();
		std::set_difference(FrozenCounterIndexes.begin(),FrozenCounterIndexes.end(),FrozenCounterIndexesAsAnalog.begin(),FrozenCounterIndexesAsAnalog.end(),std::back_inserter(FrozenCounterIndexesNative));
	}

	{
		std::vector<uint16_t> overlap;
		std::set_intersection(CounterIndexes.begin(),CounterIndexes.end(),FrozenCounterIndexes.begin(),FrozenCounterIndexes.end(),std::back_inserter(overlap));
		for(auto index : overlap)
			Log.Warn("Index {} is configured in both Counters and FrozenCounters - this outstation will report both Group20 and Group21 objects for this index in Class 0 responses, which is valid DNP3 but is often unintentional", index);
	}

	if(JSONRoot.isMember("Binaries"))
	{
		const auto Binaries = JSONRoot["Binaries"];
		for(Json::ArrayIndex n = 0; n < Binaries.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(Binaries[n]);
			if(!success)
				continue;
			for(auto index = start; index <= stop; index++)
			{
				BinaryClasses[index] = GetClass(Binaries[n]);
				if (Binaries[n].isMember("StaticBinaryResponse"))
					StaticBinaryResponses[index] = StringToStaticBinaryResponse(Binaries[n]["StaticBinaryResponse"].asString());
				if (Binaries[n].isMember("EventBinaryResponse"))
					EventBinaryResponses[index] = StringToEventBinaryResponse(Binaries[n]["EventBinaryResponse"].asString());

				if(!InsertOrDeleteIndex(Binaries[n],BinaryIndexes,index))
				{
					if(BinaryStartVals.count(index))
						BinaryStartVals.erase(index);
					if(BinaryClasses.count(index))
						BinaryClasses.erase(index);
					StaticBinaryResponses.erase(index);
					EventBinaryResponses.erase(index);
					continue;
				}

				if(Binaries[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = Binaries[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::BinaryQuality::COMM_LOST);
						BinaryStartVals[index] = opendnp3::Binary(false,flags);
					}
					else
					{
						flags.Set(opendnp3::BinaryQuality::ONLINE);
						BinaryStartVals[index] = opendnp3::Binary(Binaries[n]["StartVal"].asBool(),flags);
					}
				}
				else if(BinaryStartVals.count(index))
					BinaryStartVals.erase(index);
			}
		}
		std::sort(BinaryIndexes.begin(),BinaryIndexes.end());
	}

	if(JSONRoot.isMember("AnalogOutputStatuses"))
	{
		const auto AnalogOutputStatuses = JSONRoot["AnalogOutputStatuses"];
		for(Json::ArrayIndex n = 0; n < AnalogOutputStatuses.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(AnalogOutputStatuses[n]);
			if(!success)
				continue;

			double deadband = 0;
			if(AnalogOutputStatuses[n].isMember("Deadband"))
			{
				deadband = AnalogOutputStatuses[n]["Deadband"].asDouble();
			}

			for(auto index = start; index <= stop; index++)
			{
				AnalogOutputStatusClasses[index] = GetClass(AnalogOutputStatuses[n]);
				if (AnalogOutputStatuses[n].isMember("StaticAnalogOutputStatusResponse"))
					StaticAnalogOutputStatusResponses[index] = StringToStaticAnalogOutputStatusResponse(AnalogOutputStatuses[n]["StaticAnalogOutputStatusResponse"].asString());
				if (AnalogOutputStatuses[n].isMember("EventAnalogOutputStatusResponse"))
					EventAnalogOutputStatusResponses[index] = StringToEventAnalogOutputStatusResponse(AnalogOutputStatuses[n]["EventAnalogOutputStatusResponse"].asString());

				//TODO: make deadbands per point
				AnalogOutputStatusDeadbands[index] = deadband;

				if (std::find(AnalogOutputStatusIndexes.begin(),AnalogOutputStatusIndexes.end(),index) == AnalogOutputStatusIndexes.end())
					AnalogOutputStatusIndexes.push_back(index);

				if(AnalogOutputStatuses[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = AnalogOutputStatuses[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::AnalogOutputStatusQuality::COMM_LOST);
						AnalogOutputStatusStartVals[index] = opendnp3::AnalogOutputStatus(0,flags);
					}
					else
					{
						flags.Set(opendnp3::AnalogOutputStatusQuality::ONLINE);
						AnalogOutputStatusStartVals[index] = opendnp3::AnalogOutputStatus(std::stod(start_val),flags);
					}
				}
				else if(AnalogOutputStatusStartVals.count(index))
					AnalogOutputStatusStartVals.erase(index);
			}
		}
		std::sort(AnalogOutputStatusIndexes.begin(),AnalogOutputStatusIndexes.end());
	}

	if(JSONRoot.isMember("BinaryOutputStatuses"))
	{
		const auto BinaryOutputStatuses = JSONRoot["BinaryOutputStatuses"];
		for(Json::ArrayIndex n = 0; n < BinaryOutputStatuses.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(BinaryOutputStatuses[n]);
			if(!success)
				continue;
			for(auto index = start; index <= stop; index++)
			{
				BinaryOutputStatusClasses[index] = GetClass(BinaryOutputStatuses[n]);
				if (BinaryOutputStatuses[n].isMember("StaticBinaryOutputStatusResponse"))
					StaticBinaryOutputStatusResponses[index] = StringToStaticBinaryOutputStatusResponse(BinaryOutputStatuses[n]["StaticBinaryOutputStatusResponse"].asString());
				if (BinaryOutputStatuses[n].isMember("EventBinaryOutputStatusResponse"))
					EventBinaryOutputStatusResponses[index] = StringToEventBinaryOutputStatusResponse(BinaryOutputStatuses[n]["EventBinaryOutputStatusResponse"].asString());

				if (std::find(BinaryOutputStatusIndexes.begin(),BinaryOutputStatusIndexes.end(),index) == BinaryOutputStatusIndexes.end())
					BinaryOutputStatusIndexes.push_back(index);

				if(BinaryOutputStatuses[n].isMember("StartVal"))
				{
					opendnp3::Flags flags;
					std::string start_val = BinaryOutputStatuses[n]["StartVal"].asString();
					if(start_val == "X")
					{
						flags.Set(opendnp3::BinaryQuality::COMM_LOST);
						BinaryOutputStatusStartVals[index] = opendnp3::BinaryOutputStatus(false,flags);
					}
					else
					{
						flags.Set(opendnp3::BinaryQuality::ONLINE);
						BinaryOutputStatusStartVals[index] = opendnp3::BinaryOutputStatus(BinaryOutputStatuses[n]["StartVal"].asBool(),flags);
					}
				}
				else if(BinaryOutputStatusStartVals.count(index))
					BinaryOutputStatusStartVals.erase(index);
			}
		}
		std::sort(BinaryOutputStatusIndexes.begin(),BinaryOutputStatusIndexes.end());
	}

	if (JSONRoot.isMember("OctetStrings"))
	{
		const auto OctetStrings = JSONRoot["OctetStrings"];
		for (Json::ArrayIndex n = 0; n < OctetStrings.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(OctetStrings[n]);
			if(!success)
				continue;
			for (auto index = start; index <= stop; index++)
			{
				if(!InsertOrDeleteIndex(OctetStrings[n],OctetStringIndexes,index))
					continue;
				OctetStringClasses[index] = GetClass(OctetStrings[n]);
			}
		}
		std::sort(OctetStringIndexes.begin(), OctetStringIndexes.end());
	}

	if(JSONRoot.isMember("BinaryControls"))
	{
		const auto BinaryControls= JSONRoot["BinaryControls"];
		for(Json::ArrayIndex n = 0; n < BinaryControls.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(BinaryControls[n]);
			if(!success)
				continue;
			for(auto index = start; index <= stop; index++)
				InsertOrDeleteIndex(BinaryControls[n],ControlIndexes,index);
		}
		std::sort(ControlIndexes.begin(),ControlIndexes.end());
	}

	if (JSONRoot.isMember("AnalogControls"))
	{
		const auto AnalogControls = JSONRoot["AnalogControls"];
		for (Json::ArrayIndex n = 0; n < AnalogControls.size(); ++n)
		{
			auto [success, start, stop] = GetIndexRange(AnalogControls[n]);
			if(!success)
				continue;
			for (auto index = start; index <= stop; index++)
			{
				if (AnalogControls[n].isMember("Type"))
				{
					AnalogControlTypes[index] = odc::EventTypeFromString(AnalogControls[n]["Type"].asString());
					if(AnalogControlTypes[index] < odc::EventType::AnalogOutputInt16 || AnalogControlTypes[index] > odc::EventType::AnalogOutputDouble64)
					{
						Log.Error("Invalid AnalogControl Type: '{}', should be one of the following: AnalogOutputInt16, AnalogOutputInt32, AnalogOutputFloat32, AnalogOutputDouble64 - falling back to port setting", AnalogControls[n]["Type"].asString());
						AnalogControlTypes[index] = AnalogControlType;
					}
				}
				else
					AnalogControlTypes[index] = AnalogControlType;

				if(!InsertOrDeleteIndex(AnalogControls[n], AnalogControlIndexes, index))
					AnalogControlTypes.erase(index);
			}
		}
		std::sort(AnalogControlIndexes.begin(), AnalogControlIndexes.end());
	}
}



