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
 * DNP3Port.h
 *
 *  Created on: 18/07/2014
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#ifndef DNP3PORT_H_
#define DNP3PORT_H_
#include "DNP3PortConf.h"
#include "DNP3Log2spdlog.h"
#include "ChannelHandler.h"
#include <unordered_map>
#include <opendatacon/DataPort.h>
#include <opendatacon/util.h>
#include <opendnp3/DNP3Manager.h>

using namespace odc;

class DNP3Port: public DataPort
{
	friend class ChannelHandler;
	friend class ChannelLinksWatchdog;
public:
	DNP3Port(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides, bool isMaster);
	~DNP3Port() override;

	void Enable() override = 0;
	void Disable() override = 0;
	void Build() override = 0;

	//Override DataPort for UI
	const Json::Value GetCurrentState() const override;
	const Json::Value GetStatus() const override;

	void Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback) override = 0;

	void ProcessElements(const Json::Value& JSONRoot) override;

protected:
	void InitEventDB();
	std::optional<DateTimeOptions> m_localDateTimeOptions;
	void NotifyOfConnection();
	void NotifyOfDisconnection();
	void CheckStackState();
	//Post to the channel strand; the handler is skipped if the port has gone by the time it runs
	template<typename F>
	inline void PostToChannel(F f)
	{
		pChanH->Post([weak{weak_from_this()},f{std::move(f)}]()
			{
				if(auto self = weak.lock())
					f();
			});
	}

	inline std::weak_ptr<DataPort> ptr()
	{
		return weak_from_this();
	}
	std::shared_ptr<ChannelHandler> pChanH;
	std::shared_ptr<asio::steady_timer> pConnectionStabilityTimer;
	std::atomic<msSinceEpoch_t> last_time_sync;

	virtual void ExtendCurrentState(Json::Value& state) const {}
	virtual void LinkDeadnessChange(LinkDeadness from, LinkDeadness to) = 0;
	virtual TCPClientServer ClientOrServer() = 0;
	virtual void EnableStack(bool watchdog = false) = 0;
	virtual void DisableStack(bool watchdog = false) = 0;

private:
	void ChannelWatchdogTrigger(bool on);
	std::shared_ptr<opendnp3::DNP3Manager> IOMgr;
	std::atomic_bool stack_enabled;
	std::unique_ptr<odc::strand_t, odc::deleter> pStackSyncStrand;
	std::mutex StackSyncWatchdogMtx;
	bool connection_notification_pending;
};

#endif /* DNP3PORT_H_ */
