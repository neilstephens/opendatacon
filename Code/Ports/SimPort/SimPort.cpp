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
 * SimPort.cpp
 *
 *  Created on: 29/07/2015
 *      Author: Neil Stephens <dearknarl@gmail.com>
 */

#include "SimPort.h"
#include "SimPortCollection.h"
#include "SimPortConf.h"
#include "Log.h"
#include "sqlite3/sqlite3.h"
#include <opendatacon/IOTypes.h>
#include <opendatacon/util.h>
#include <opendatacon/version.h>
#include <chrono>
#include <limits>
#include <memory>
#include <random>

thread_local std::mt19937 SimPort::RandNumGenerator = std::mt19937(std::random_device()());

inline bool ValidEventType(EventType type)
{
	return type == EventType::Binary || type == EventType::Analog;
}

std::vector<std::string> split(const std::string& s, char delimiter)
{
	std::vector<std::string> tokens;
	std::string token;
	std::istringstream tokenStream(s);
	while (std::getline(tokenStream, token, delimiter))
	{
		tokens.push_back(token);
	}
	return tokens;
}

//Implement DataPort interface
SimPort::SimPort(const std::string& Name, const std::string& File, const Json::Value& Overrides):
	DataPort(Name, File, Overrides),
	SimCollection(nullptr),
	sys_time_offset(0)
{
	static std::atomic_flag init_flag = ATOMIC_FLAG_INIT;
	static std::weak_ptr<SimPortCollection> weak_collection;

	//if we're the first/only one on the scene,
	// init the SimPortCollection
	if(!init_flag.test_and_set(std::memory_order_acquire))
	{
		//make a custom deleter for the DNP3Manager that will also clear the init flag
		auto deinit_del = [](SimPortCollection* collection_ptr)
					{init_flag.clear(std::memory_order_release); delete collection_ptr;};
		this->SimCollection = std::shared_ptr<SimPortCollection>(new SimPortCollection(), deinit_del);
		weak_collection = this->SimCollection;
	}
	//otherwise just make sure it's finished initialising and take a shared_ptr
	else
	{
		while (!(this->SimCollection = weak_collection.lock()))
			std::this_thread::yield(); //init happens very seldom, so spin lock is good
	}

	pConf = std::make_unique<SimPortConf>();
	pSimConf = static_cast<SimPortConf*>(this->pConf.get());
	pSimConf->Name(Name);
	ProcessFile();
}

void SimPort::Enable()
{
	pEnableDisableSync->post([this]()
		{
			if(!enabled)
			{
				enabled = true;
				PortUp();
				if(!httpServerToken.ServerID.empty())
					HttpServerManager::StartConnection(httpServerToken);
			}
		});
}

void SimPort::Disable()
{
	pEnableDisableSync->post([this]()
		{
			if(enabled)
			{
				PortDown();
				if(!httpServerToken.ServerID.empty())
					HttpServerManager::StopConnection(httpServerToken);
				enabled = false;
			}
		});
}


// Just a way to keep the BinaryVals and Analog+*Vals up to date...
void SimPort::PostPublishEvent(std::shared_ptr<EventInfo> event, SharedStatusCallback_t pStatusCallback = std::make_shared<std::function<void(CommandStatus status)>>([](CommandStatus status) {}))
{
	// deep copy to store for statefulness
	auto cloned_event = std::make_shared<odc::EventInfo>(*event);
	PublishEvent(event, pStatusCallback);
	pSimConf->Event(cloned_event);
}

void SimPort::PublishBinaryEvents(const std::vector<std::size_t>& indexes, const std::string& payload)
{
	for (std::size_t i = 0; i < indexes.size(); ++i)
	{
		auto event = pSimConf->Event(odc::EventType::Binary, indexes[i]);
		event->SetPayload<odc::EventType::Binary>(std::move(payload[i] - '0'));
		event->SetTimestamp(msSinceEpoch()+sys_time_offset);
		PostPublishEvent(event);
	}
}

std::pair<std::string, const IUIResponder *> SimPort::GetUIResponder()
{
	return std::pair<std::string,const SimPortCollection*>("SimControl",this->SimCollection.get());
}

const Json::Value SimPort::GetCurrentState() const
{
	return pSimConf->CurrentState();
}

const Json::Value SimPort::GetStatistics() const
{
	Json::Value stats;
	return stats;
}
const Json::Value SimPort::GetStatus() const
{
	Json::Value status;
	return status;
}

std::vector<std::size_t> SimPort::IndexesFromString(const std::string& index_str, EventType type)
{
	std::vector<std::size_t> indexes;
	//Check for comma separated list,no white space
	std::regex comma_regx("^[0-9]+(?:,[0-9]+)*$");

	if(std::regex_match(index_str, comma_regx))
	{
		// We have matched the regex. Now split.
		auto idxstrings = split(index_str, ',');
		for(const auto& idxs : idxstrings)
		{
			std::size_t idx;
			try
			{
				idx = std::stoi(idxs);
			}
			catch(std::exception& e)
			{
				continue;
			}
			{
				if(pSimConf->IsIndex(type, idx))
					indexes.emplace_back(idx);
			}
		}
	}
	else //Not comma seaparated list
	{//use it as a regex
		try
		{
			std::regex ind_regex(index_str);
			const std::vector<std::size_t> allowed_indexes = pSimConf->Indexes(type);
			for(auto allowed : allowed_indexes)
			{
				if(std::regex_match(std::to_string(allowed),ind_regex))
					indexes.emplace_back(allowed);
			}
		}
		catch(std::exception& e)
		{}
	}

	return indexes;
}

bool SimPort::UILoad(EventType type, const std::string& index, const std::string& value, const std::string& quality, const std::string& timestamp, const bool force)
{
	Log.Debug("{} : UILoad : {}, {}, {}, {}, {}, {}", Name, ToString(type), index, value, quality, timestamp, force);

	if(!enabled)
	{
		Log.Error("{} : UILoad() when disabled.", Name);
		return false;
	}

	double val = 0.0f;
	msSinceEpoch_t ts = msSinceEpoch()+sys_time_offset;
	try
	{
		if(value != "StartVal")
			val = std::stod(value);
		if (!timestamp.empty())
		{
			if(pSimConf->GetDateTimeOptions())
			{
				std::size_t parsed = 0;
				const auto numeric_timestamp = std::stoull(timestamp, &parsed);
				ts = parsed == timestamp.size()
				  ? numeric_timestamp
				  : odc::datetime_to_since_epoch(timestamp, *pSimConf->GetDateTimeOptions());
			}
			else
				ts = std::stoull(timestamp);
		}
	}
	catch(std::exception& e)
	{
		return false;
	}

	QualityFlags Q = quality.empty() ?
	                 (value == "StartVal" ? QualityFlags::NONE : QualityFlags::ONLINE)
	                 : QualityFlagsFromString(quality);

	if (Q == QualityFlags::NONE && value != "StartVal")
		return false;

	auto indexes = IndexesFromString(index, type);
	if (ValidEventType(type) && (indexes.size() > 0))
	{
		auto point_qual = Q;
		for (std::size_t index : indexes)
		{
			if(force)
			{
				pSimConf->ForcedState(type, index, true);
			}
			else if(pSimConf->ForcedState(type, index))
				continue;

			if(value == "StartVal")
			{
				val = pSimConf->StartValue(type, index);
				if(Q == QualityFlags::NONE)
					point_qual = pSimConf->StartQuality(type, index);
			}
			auto event = std::make_shared<EventInfo>(type, index, Name, point_qual, ts);
			if (type == EventType::Binary)
				event->SetPayload<EventType::Binary>(std::move(val));
			if (type == EventType::Analog)
				event->SetPayload<EventType::Analog>(std::move(val));
			PostPublishEvent(event);
		}
	}
	else
	{
		return false;
	}

	return true;
}

bool SimPort::UISetUpdateInterval(EventType type, const std::string& index, const std::string& period)
{
	Log.Debug("{} : UISetUpdateInterval : {}, {}, {}", Name, ToString(type), index, period);

	unsigned int delta = 0;
	try
	{
		delta = std::stoi(period);
	}
	catch(std::exception& e)
	{
		return false;
	}

	auto indexes = IndexesFromString(index, type);
	if(!indexes.size())
		return false;

	if (ValidEventType(type))
	{
		for (std::size_t index : indexes)
		{
			pSimConf->UpdateInterval(type, index, delta);
			if(enabled)
			{
				auto ptimer = pSimConf->Timer(ToString(type) + std::to_string(index));
				if (!delta)
				{
					ptimer->cancel();
				}
				else
				{
					auto random_interval = std::uniform_int_distribution<unsigned int>(0, delta << 1)(RandNumGenerator);
					ptimer->expires_from_now(std::chrono::milliseconds(random_interval));
					ptimer->async_wait([=, this](asio::error_code err_code)
						{
							if(enabled && !err_code)
							{
								if (type == EventType::Binary)
									StartBinaryEvents(index);
								if (type == EventType::Analog)
									StartAnalogEvents(index);
							}
						});
				}
			}
		}
	}
	else
	{
		return false;
	}

	return true;
}

void SimPort::UISetStdDevScaling(double scale_factor)
{
	pSimConf->std_dev_scaling = scale_factor;
}
bool SimPort::UIToggleAbsAnalogs()
{
	pSimConf->abs_analogs = !pSimConf->abs_analogs;
	return pSimConf->abs_analogs;
}

bool SimPort::UIRelease(EventType type, const std::string& index)
{
	return SetForcedState(index, type, false);
}

bool SimPort::SetForcedState(const std::string& index, EventType type, bool forced)
{
	auto indexes = IndexesFromString(index, type);
	bool result = true;
	if (!index.empty() && ValidEventType(type))
	{
		for (auto idx : indexes)
			pSimConf->ForcedState(type, idx, forced);
	}
	else
	{
		result = false;
	}
	return result;
}

template<odc::EventType event_type>
void SimPort::ResetPoint(std::size_t index)
{
	auto event = pSimConf->Event(event_type, index);
	event->SetTimestamp(msSinceEpoch()+sys_time_offset);
	event->SetPayload<event_type>(pSimConf->StartValue(event_type, index));
	event->SetQuality(pSimConf->StartQuality(event_type, index));
	PostPublishEvent(event);
}

template<odc::EventType event_type>
void SimPort::ResetPoints()
{
	for(auto index : pSimConf->Indexes(event_type))
		ResetPoint<event_type>(index);
}

void SimPort::PortUp()
{
	PublishEvent(ConnectState::PORT_UP);
	PublishEvent(ConnectState::CONNECTED);
	auto now = msSinceEpoch()+sys_time_offset;

	for(const auto& type : {odc::EventType::Analog,odc::EventType::Binary})
	{
		std::vector<std::size_t> indexes = pSimConf->Indexes(type);
		for(auto index : indexes)
		{
			ptimer_t ptimer = pSimConf->Timer(ToString(type)+std::to_string(index));

			if(TryStartEventsFromDB(type,index,now,ptimer))
				continue;
			//else do random events

			auto event = pSimConf->Event(type, index);
			event->SetTimestamp(msSinceEpoch()+sys_time_offset);
			if(!pSimConf->ForcedState(type,index))
				PostPublishEvent(event);

			auto interval = pSimConf->UpdateInterval(type, index);
			if (interval)
			{
				auto random_interval = std::uniform_int_distribution<unsigned int>(0, interval << 1)(RandNumGenerator);
				ptimer->expires_from_now(std::chrono::milliseconds(random_interval));
				ptimer->async_wait([=, this](asio::error_code err_code)
					{
						if (enabled && !err_code)
						{
							if(type == odc::EventType::Analog)
								StartAnalogEvents(index);
							else if(type == odc::EventType::Binary)
								StartBinaryEvents(index, !event->GetPayload<odc::EventType::Binary>());
						}
					});
			}
		}
	}
}

void SimPort::PortDown()
{
	pSimConf->CancelTimers();
	PublishEvent(ConnectState::DISCONNECTED);
	PublishEvent(ConnectState::PORT_DOWN);
}

bool SimPort::TryStartEventsFromDB(const EventType type, const size_t index, const msSinceEpoch_t now, const ptimer_t ptimer)
{
	//Check if we're configured to load this point from DB
	auto db_stat = pSimConf->GetDBStat(type,index);
	if(db_stat)
	{
		auto event = std::make_shared<EventInfo>(type,index,Name);
		if(NextEventFromDB(event) == DBEventResult::Exhausted)
		{
			Log.Warn("{} : No events from DB query for {} {}.", Name, ToString(type), index);
			return true;
		}
		auto time_offset = InitDBTimestampHandling(event, now);

		msSinceEpoch_t delta;
		if(now > event->GetTimestamp()+time_offset)
			delta = 0;
		else
			delta = event->GetTimestamp()+time_offset - now;
		ptimer->expires_from_now(std::chrono::milliseconds(delta));
		ptimer->async_wait([=, this](asio::error_code err_code)
			{
				if(enabled && !err_code)
					SpawnEvent(event, ptimer, time_offset);
				//else - break timer cycle
			});

		return true;
	}
	return false;
}

SimPort::DBEventResult SimPort::NextEventFromDB(const std::shared_ptr<EventInfo>& event, bool allow_wrap)
{
	auto db_stat = pSimConf->GetDBStat(event->GetEventType(),event->GetIndex());

	//populate 'event' from the current row - only call after SQLITE_ROW
	auto populate_from_row = [&]()
					 {
						 auto t = static_cast<msSinceEpoch_t>(sqlite3_column_int64(db_stat.get(),0));
						 event->SetTimestamp(t);
						 switch(event->GetEventType())
						 {
							 case EventType::Analog:
							 {
								 event->SetPayload<EventType::Analog>(sqlite3_column_double(db_stat.get(),1));
								 break;
							 }
							 case EventType::Binary:
							 {
								 auto val = sqlite3_column_int(db_stat.get(),1);
								 event->SetPayload<EventType::Binary>(val != 0);
								 break;
							 }
							 default:
								 break;
						 }
					 };

	auto rv = sqlite3_step(db_stat.get());
	if(rv == SQLITE_ROW)
	{
		populate_from_row();
		return DBEventResult::Row;
	}
	else if(rv == SQLITE_DONE)
	{
		const auto timestamp_handling = pSimConf->TimestampHandling(event->GetEventType(),event->GetIndex());
		if(allow_wrap && !(timestamp_handling & TimestampMode::ABSOLUTE_T))
		{
			Log.Debug("{} : No more SQL records for {} {}, looping DB query back to start.", Name, ToString(event->GetEventType()), event->GetIndex());
			sqlite3_reset(db_stat.get());
			rv = sqlite3_step(db_stat.get());
			if(rv == SQLITE_ROW)
			{
				populate_from_row();
				return DBEventResult::WrappedRow;
			}
			else if(rv == SQLITE_DONE)
			{
				Log.Warn("{} : Zero SQL records for {} {}", Name, ToString(event->GetEventType()), event->GetIndex());
				return DBEventResult::Exhausted;
			}
			else
			{
				Log.Error("{} : sqlite3_step() error for {} {} : {}", Name, ToString(event->GetEventType()), event->GetIndex(), sqlite3_errstr(rv));
				return DBEventResult::Exhausted;
			}
		}
		Log.Debug("{} : No more SQL records for {} {}", Name, ToString(event->GetEventType()), event->GetIndex());
		return DBEventResult::Exhausted;
	}
	else
	{
		Log.Error("{} : sqlite3_step() error for {} {} : {}", Name, ToString(event->GetEventType()), event->GetIndex(), sqlite3_errstr(rv));
		return DBEventResult::Exhausted;
	}
}

int64_t SimPort::InitDBTimestampHandling(const std::shared_ptr<EventInfo>& event, const msSinceEpoch_t now)
{
	int64_t time_offset = 0;
	const auto timestamp_handling = pSimConf->TimestampHandling(event->GetEventType(),event->GetIndex());
	if(!(timestamp_handling & TimestampMode::ABSOLUTE_T))
	{
		if(!!(timestamp_handling & TimestampMode::FIRST))
		{
			time_offset = now - event->GetTimestamp();
		}
		else if(!!(timestamp_handling & TimestampMode::TOD))
		{
			//the day starts at midnight in the "DayStart" UTC offset (UTC itself by default)
			const auto day_start = std::chrono::milliseconds(pSimConf->DayStartOffsetMs(event->GetEventType(),event->GetIndex()));
			auto epoch_ts = std::chrono::milliseconds(event->GetTimestamp()) + day_start;
			auto epoch_now = std::chrono::milliseconds(now) + day_start;

			auto whole_days_ts = std::chrono::floor<days>(epoch_ts);
			auto whole_days_now = std::chrono::floor<days>(epoch_now);

			time_offset = std::chrono::duration_cast<std::chrono::milliseconds>(whole_days_now - whole_days_ts).count();
		}
		else
		{
			throw std::runtime_error("Invalid timestamp mode: Not absolute, but not relative either");
		}
	}
	if(!!(timestamp_handling & TimestampMode::FASTFORWARD))
	{
		//Find the first event that's not in the past
		bool day_advanced = false;
		while(now > (event->GetTimestamp()+time_offset))
		{
			if(NextEventFromDB(event, false) == DBEventResult::Row)
				continue;

			//time_offset is anchored to 'now', so one day-advance always clears the table
			if(!!(timestamp_handling & TimestampMode::TOD) && !day_advanced)
			{
				sqlite3_reset(pSimConf->GetDBStat(event->GetEventType(),event->GetIndex()).get());
				if(NextEventFromDB(event, false) != DBEventResult::Row)
					break; //table is genuinely empty

				time_offset += std::chrono::duration_cast<std::chrono::milliseconds>(days(1)).count();
				day_advanced = true;
				continue;
			}

			Log.Warn("{} : TimestampMode::FASTFORWARD exhausted events from DB query for {} {}.", Name, ToString(event->GetEventType()), event->GetIndex());
			break;
		}
	}
	return time_offset;
}

bool SimPort::PopulateNextEvent(const std::shared_ptr<EventInfo>& event, int64_t& time_offset)
{
	//Check if we're configured to load this point from DB
	auto db_stat = pSimConf->GetDBStat(event->GetEventType(),event->GetIndex());
	if(db_stat)
	{
		auto result = NextEventFromDB(event);
		if(result == DBEventResult::Exhausted)
		{
			Log.Warn("{} : No more events from DB query for {} {}.", Name, ToString(event->GetEventType()), event->GetIndex());
			return false;
		}
		if(result == DBEventResult::WrappedRow)
		{
			//re-anchor the relative offset to now
			auto now = msSinceEpoch()+sys_time_offset;
			time_offset = InitDBTimestampHandling(event, now);
			//time of day playback: the data has all been played for today, so the next cycle is tomorrow's
			//(otherwise every row is in the past and the table would be replayed with no delay, forever)
			const auto timestamp_handling = pSimConf->TimestampHandling(event->GetEventType(),event->GetIndex());
			if(!!(timestamp_handling & TimestampMode::TOD) && now > event->GetTimestamp()+time_offset)
				time_offset += std::chrono::duration_cast<std::chrono::milliseconds>(days(1)).count();
		}
		event->SetTimestamp(event->GetTimestamp()+time_offset);
		return true;
	}

	//Otherwise do random
	unsigned int interval;
	if(event->GetEventType() == EventType::Analog)
	{
		RandomiseAnalog(event);
		interval = pSimConf->UpdateInterval(event->GetEventType(), event->GetIndex());
	}
	else if(event->GetEventType() == EventType::Binary)
	{
		bool val = !event->GetPayload<EventType::Binary>();
		event->SetPayload<EventType::Binary>(std::move(val));
		interval = pSimConf->UpdateInterval(event->GetEventType(), event->GetIndex());
	}
	else
	{
		Log.Error("{} : Unsupported EventType : '{}'", Name, ToString(event->GetEventType()));
		return false;
	}

	auto random_interval = std::uniform_int_distribution<unsigned int>(0, interval << 1)(RandNumGenerator);
	event->SetTimestamp(msSinceEpoch()+random_interval+sys_time_offset);
	return true;
}

void SimPort::SpawnEvent(const std::shared_ptr<EventInfo>& event, ptimer_t pTimer, int64_t time_offset)
{
	//deep copy event to modify as next event
	auto next_event = std::make_shared<EventInfo>(*event);
	if (!pSimConf->ForcedState(event->GetEventType(), event->GetIndex()))
	{
		event->SetTimestamp(msSinceEpoch()+sys_time_offset);
		PostPublishEvent(event);
	}

	if(!PopulateNextEvent(next_event, time_offset))
		return;

	auto now = msSinceEpoch()+sys_time_offset;
	msSinceEpoch_t delta;
	if(now > next_event->GetTimestamp())
		delta = 0;
	else
		delta = next_event->GetTimestamp() - now;

	if(Log.ShouldLog(spdlog::level::trace))
		Log.Trace("{}: Waiting {} ms to spawn next event for {} {}", Name, delta, ToString(next_event->GetEventType()), next_event->GetIndex());
	pTimer->expires_from_now(std::chrono::milliseconds(delta));
	//wait til next time
	if(enabled)
		pTimer->async_wait([=, this](asio::error_code err_code)
			{
				if(enabled && !err_code)
					SpawnEvent(next_event, pTimer, time_offset);
				//else - break timer cycle
			});
}

/*
  Build is called from the main thread before any thread is spawned
  therefore, it is already synchronous code.
  No need to worry about protection
*/
void SimPort::Build()
{
	pSimConf->ProcessElements(JSONConf);

	pEnableDisableSync = pIOS->make_strand();
	auto shared_this = std::static_pointer_cast<SimPort>(shared_from_this());
	this->SimCollection->insert_or_assign(this->Name,shared_this);

	if ((pSimConf->HttpAddress().size() != 0) && (pSimConf->HttpPort().size() != 0))
	{
		httpServerToken = HttpServerManager::AddConnection(pIOS, pSimConf->HttpAddress(), pSimConf->HttpPort()); //Static method - creates a new HttpServerManager if required

		// Now add all the callbacks that we need - the root handler might be a duplicate, in which case it will be ignored!

		auto roothandler = [](std::shared_ptr<HttpServer::Response> response, std::shared_ptr<HttpServer::Request> /*request*/)
					 {
						 SimpleWeb::CaseInsensitiveMultimap headers;
						 headers.emplace("Content-Type", "text/html");
						 response->write("ERROR - You have reached the SimPort http interface.<br>To talk to a port the url must contain the SimPort name, which is case senstive.<br>The rest is formatted as if it were a console UI command.", headers);
					 };

		HttpServerManager::AddHandler(httpServerToken, "GET /", roothandler);

		std::string VersionResp = fmt::format("{{\"ODCVersion\":\"{}\",\"ConfigFileVersion\":\"{}\"}}", odc::version_string(), odc::GetConfigVersion());
		auto versionhandler = [=](std::shared_ptr<HttpServer::Response> response, std::shared_ptr<HttpServer::Request> /*request*/)
					    {
						    SimpleWeb::CaseInsensitiveMultimap headers;
						    headers.emplace("Content-Type", "application/json");
						    response->write(VersionResp, headers);
					    };

		HttpServerManager::AddHandler(httpServerToken, "GET /Version", versionhandler);

		auto gethandler = [this](std::shared_ptr<HttpServer::Response> response, std::shared_ptr<HttpServer::Request> request)
					{
						// So when we hit here, someone has made a Get request of our Named Port.
						// The parameters are type and index, we return value, quality and timestamp

						auto params = request->parse_query_string();

						std::string type = "";
						std::string index = "";
						std::string error = "";

						auto it_type = params.find("type");
						if (it_type != params.end())
							type = it_type->second;
						else
							error = "No 'type' parameter found";

						auto it_index = params.find("index");
						if (it_index != params.end())
							index = it_index->second;
						else
							error += " No 'index' parameter found";

						std::string result = "";
						std::string contenttype = "application/json";

						if (error.length() == 0)
						{
							if (to_lower(type) == "binary")
							{
								std::vector<std::size_t> indexes = IndexesFromString(index, EventType::Binary);
								result = pSimConf->CurrentState(EventType::Binary, indexes);
							}
							if (to_lower(type) == "analog")
							{
								std::vector<std::size_t> indexes = IndexesFromString(index, EventType::Analog);
								result = pSimConf->CurrentState(EventType::Analog, indexes);
							}
							if (to_lower(type) == "control")
							{
								std::vector<std::size_t> indexes = IndexesFromString(index, EventType::ControlRelayOutputBlock);
								result = pSimConf->CurrentState(EventType::ControlRelayOutputBlock, indexes);
							}
						}

						SimpleWeb::CaseInsensitiveMultimap headers;
						std::string body;
						SimpleWeb::StatusCode status;
						if (result.length() != 0)
						{
							status = SimpleWeb::StatusCode::success_ok;
							body = result;
						}
						else
						{
							status = SimpleWeb::StatusCode::client_error_not_found;
							contenttype = "text/html";
							body = "ERROR - You have reached the SimPort Instance with GET on " + Name + " Invalid Request " + type + ", " + index + " - " + error;
						}
						headers.emplace("Content-Type", contenttype);
						Log.Debug("{} Get Command {}, Resp {}", Name, request->path, body);
						response->write(status, body, headers);
					};
		HttpServerManager::AddHandler(httpServerToken, "GET /" + Name, gethandler);

		auto posthandler = [this](std::shared_ptr<HttpServer::Response> response, std::shared_ptr<HttpServer::Request> request)
					 {
						 // So when we hit here, someone has made a POST request of our Port.
						 // The UILoad checks the values past to it and sets sensible defaults if they are missing.

						 auto params = request->parse_query_string();

						 EventType type = EventType::BeforeRange;
						 std::string index = "";
						 std::string value = "";
						 std::string quality = "";
						 std::string timestamp = "";
						 std::string period = "";
						 std::string error = "";
						 std::string body = "";

						 auto it_type = params.find("type");
						 if (it_type != params.end())
							 type = EventTypeFromString(it_type->second);
						 else
							 error = "No 'type' parameter found";

						 auto it_index = params.find("index");
						 if (it_index != params.end())
							 index = it_index->second;
						 else
							 error += " No 'index' parameter found";

						 auto it_quality = params.find("quality");
						 if (it_quality != params.end())
							 quality = it_quality->second;

						 auto it_ts = params.find("timestamp");
						 if (it_ts != params.end())
							 timestamp = it_ts->second;

						 auto it_force = params.find("force");
						 if (it_force != params.end())
						 {
							 bool result = false;
							 if (((to_lower(it_force->second) == "true") || (it_force->second == "1")))
								 result = SetForcedState(index, type, true);
							 if (((to_lower(it_force->second) == "false") || (it_force->second == "0")))
								 result = SetForcedState(index, type, false);
							 if (result == false)
								 error += "  Unable to set forced";
							 else
								 body += "Set Period Command Accepted\n";
						 }

						 auto it_value = params.find("value");
						 if (it_value != params.end())
							 value = it_value->second;

						 auto it_period = params.find("period");
						 if (it_period != params.end())
							 period = it_period->second;

						 if ((error.length() == 0) && (value.length() != 0))
						 {
							 if (UILoad(type, index, value, quality, timestamp, false))
								 body += "Set Value Command Accepted\n";
							 else
								 error += " Unable to set value (invalid index?) ";
						 }

						 if ((error.length() == 0) && (period.length() != 0))
						 {
							 if (UISetUpdateInterval(type, index, period))
								 body += "Set Period Command Accepted\n";
							 else
								 error += " Unable to set Period (invalid index?) ";
						 }

						 if (!((value.length() > 0) || (period.length() > 0)))
							 error += " Missing a value or period (or both) parameter(s). Must have at least one.";

						 SimpleWeb::CaseInsensitiveMultimap headers;
						 headers.emplace("Content-Type", "text/html");
						 SimpleWeb::StatusCode status;
						 if (error.length() != 0)
						 {
							 status = SimpleWeb::StatusCode::client_error_not_found;
							 body = "ERROR - You have reached the SimPort Instance with POST on " + Name + " POST Command Failed - " + error;
						 }
						 else
						 {
							 status = SimpleWeb::StatusCode::success_ok;
						 }
						 Log.Debug("{} Post/Get Command {}, Resp {}", Name, request->path, body);
						 response->write(status, body, headers);
					 };
		HttpServerManager::AddHandler(httpServerToken, "POST /" + Name, posthandler);
		HttpServerManager::AddHandler(httpServerToken, "GET /post/" + Name, posthandler); // Allow the post functionality but using a get - easier for testing!
		HttpServerManager::StartConnection(httpServerToken);
	}
}

/*
  ProcessElements is called from the main thread before any thread is spawned
  therefore, it is already synchronous code.
  No need to worry about protection
*/
void SimPort::ProcessElements(const Json::Value& json_root)
{
	//This function is called multiple times (includes, overrides etc)
	//Store and override the config, so we can pass it to SimPortConf to process it one hit in Build()
	auto MemberNames = json_root.getMemberNames();
	for(auto mn : MemberNames)
		JSONConf[mn] = json_root[mn];
}

void SimPort::AdjustTimeOffsetMilliSeconds(int64_t offset)
{
	Log.Debug("{} : Applying time offset {} ms", Name, offset);
	sys_time_offset = offset;
}

void SimPort::Event(std::shared_ptr<const EventInfo> event, const std::string& SenderName, SharedStatusCallback_t pStatusCallback)
{
	CommandStatus status = CommandStatus::NOT_SUPPORTED;
	std::string message = "Event not supported";
	std::size_t index = 0;

	if (event->GetEventType() == EventType::TimeSync)
	{
		if(event->HasPayload())
		{
			Log.Debug("{} : TimeSync event received. AbsTime {}, SysOffset {}", Name, event->GetPayload<EventType::TimeSync>().first, event->GetPayload<EventType::TimeSync>().second);
			status = odc::CommandStatus::SUCCESS;
			if (pSimConf->ApplyTimeSyncEvents)
			{
				message = "Time sync offset applied";
				AdjustTimeOffsetMilliSeconds(event->GetPayload<EventType::TimeSync>().second);
			}
			else
				message = "Time sync event ignored";
		}
		else
		{
			Log.Warn("{} : TimeSync event received without payload. Ignoring.", Name);
			status = odc::CommandStatus::UNDEFINED;
			message = "Time sync event without payload.";
		}
	}

	if (event->GetEventType() == EventType::ControlRelayOutputBlock)
	{
		index = event->GetIndex();
		if (pSimConf->IsIndex(odc::EventType::ControlRelayOutputBlock, index))
		{
			status = odc::CommandStatus::SUCCESS;
			auto feedbacks = pSimConf->BinaryFeedbacks(index);
			if (!feedbacks.empty())
			{
				auto& command = event->GetPayload<EventType::ControlRelayOutputBlock>();
				status = HandleBinaryFeedback(feedbacks, index, command, message);
			}

			std::shared_ptr<PositionFeedback> bp = pSimConf->GetPositionFeedback(index);
			if (bp)
			{
				status = HandlePositionFeedback(bp, event->GetPayload<EventType::ControlRelayOutputBlock>(), message);
			}

			auto& command = event->GetPayload<EventType::ControlRelayOutputBlock>();
			auto payload = command;
			std::shared_ptr<odc::EventInfo> control_event = std::make_shared<odc::EventInfo>(odc::EventType::ControlRelayOutputBlock, index, event->GetSourcePort(), event->GetQuality());
			control_event->SetPayload<odc::EventType::ControlRelayOutputBlock>(std::move(payload));
			control_event->SetTimestamp(event->GetTimestamp());
			pSimConf->SetLatestControlEvent(control_event, index);
		}
	}
	if (event->GetEventType() >= EventType::AnalogOutputInt16 && event->GetEventType() <= EventType::AnalogOutputDouble64)
	{
		index = event->GetIndex();
		if (const auto control = pSimConf->GetAnalogControl(index))
			status = HandleAnalogControl(*control, *event, message);
	}
	EventResponse(message, index, pStatusCallback, status);
}

CommandStatus SimPort::HandleAnalogControl(const AnalogControlConf& control, const odc::EventInfo& event, std::string& message)
{
	double value = 0;
	switch (event.GetEventType())
	{
		case EventType::AnalogOutputInt16: value = event.GetPayload<EventType::AnalogOutputInt16>().first; break;
		case EventType::AnalogOutputInt32: value = event.GetPayload<EventType::AnalogOutputInt32>().first; break;
		case EventType::AnalogOutputFloat32: value = event.GetPayload<EventType::AnalogOutputFloat32>().first; break;
		default: value = event.GetPayload<EventType::AnalogOutputDouble64>().first;
	}

	for (const auto feedback : control.feedback_analogs)
		if (pSimConf->ForcedState(EventType::Analog, feedback))
		{
			message = "this analog control is blocked because a feedback analog is forced";
			return CommandStatus::BLOCKED;
		}

	for (const auto feedback : control.feedback_analogs)
	{
		pSimConf->Payload(EventType::Analog, feedback, value);
		auto analog = std::make_shared<EventInfo>(*pSimConf->Event(EventType::Analog, feedback));
		analog->SetTimestamp(msSinceEpoch()+sys_time_offset);
		PostPublishEvent(analog);
	}

	if (control.publish_status)
	{
		auto status = std::make_shared<EventInfo>(EventType::AnalogOutputStatus, event.GetIndex(), Name, QualityFlags::ONLINE, msSinceEpoch()+sys_time_offset);
		status->SetPayload<EventType::AnalogOutputStatus>(std::move(value));
		PublishEvent(status);
	}
	message = "analog control event processing is a success";
	return CommandStatus::SUCCESS;
}

std::pair<CommandStatus,std::string>
SimPort::SendOneBinaryFeedback(const std::shared_ptr<BinaryFeedback>& fb, const std::size_t index, const odc::ControlRelayOutputBlock& command)
{
	CommandStatus status = CommandStatus::SUCCESS;
	std::string message = "Binary feedback event processing is a success";
	bool forced = false;
	if(fb->mode == FeedbackMode::PULSE)
	{
		if(Log.ShouldLog(spdlog::level::trace))
			Log.Trace("{}: Control {}: Pulse feedback to Binary {}.", Name, index, fb->on_value->GetIndex());
		switch(command.functionCode)
		{
			case ControlCode::PULSE_ON:
			case ControlCode::LATCH_ON:
			case ControlCode::LATCH_OFF:
			case ControlCode::CLOSE_PULSE_ON:
			case ControlCode::TRIP_PULSE_ON:
			{
				if(!pSimConf->ForcedState(odc::EventType::Binary, fb->on_value->GetIndex()))
				{
					auto event = std::make_shared<odc::EventInfo>(*fb->on_value);
					event->SetTimestamp(msSinceEpoch()+sys_time_offset);
					PostPublishEvent(event);
				}
				else
					forced = true;
				ptimer_t ptimer = pIOS->make_steady_timer();
				ptimer->expires_from_now(std::chrono::milliseconds(command.onTimeMS));
				ptimer->async_wait([ptimer,fb,this](asio::error_code)
					{
						if(!pSimConf->ForcedState(odc::EventType::Binary, fb->off_value->GetIndex()))
						{
							auto event = std::make_shared<odc::EventInfo>(*fb->off_value);
							event->SetTimestamp(msSinceEpoch()+sys_time_offset);
							PostPublishEvent(event);
						}
					});
				//TODO: (maybe) implement multiple pulses - command has count and offTimeMS
				break;
			}
			default:
				message = "Binary feedback is not supported";
				status = CommandStatus::NOT_SUPPORTED;
		}
	}
	else //LATCH
	{
		if (IsOnCommand(command.functionCode))
		{
			if(Log.ShouldLog(spdlog::level::trace))
				Log.Trace("{}: Control {}: Latch on feedback to Binary {}.",
					Name, index,fb->on_value->GetIndex());
			fb->on_value->SetTimestamp(msSinceEpoch()+sys_time_offset);
			if(!pSimConf->ForcedState(odc::EventType::Binary, fb->on_value->GetIndex()))
			{
				auto event = std::make_shared<odc::EventInfo>(*fb->on_value);
				event->SetTimestamp(msSinceEpoch()+sys_time_offset);
				PostPublishEvent(event);
			}
			else
				forced = true;
		}
		else if (IsOffCommand(command.functionCode))
		{
			if(Log.ShouldLog(spdlog::level::trace))
				Log.Trace("{}: Control {}: Latch off feedback to Binary {}.",
					Name, index, fb->off_value->GetIndex());
			fb->off_value->SetTimestamp(msSinceEpoch()+sys_time_offset);
			if(!pSimConf->ForcedState(odc::EventType::Binary, fb->off_value->GetIndex()))
			{
				auto event = std::make_shared<odc::EventInfo>(*fb->off_value);
				event->SetTimestamp(msSinceEpoch()+sys_time_offset);
				PostPublishEvent(event);
			}
			else
				forced = true;
		}
		else
		{
			message = "Binary feedback is not supported";
			status = CommandStatus::NOT_SUPPORTED;
		}
	}
	if (forced)
	{
		message = "This binary control point is blocked because it is forced";
		status = CommandStatus::BLOCKED;
	}
	return {status,message};
}

CommandStatus SimPort::HandleBinaryFeedback(const std::vector<std::shared_ptr<BinaryFeedback>>& feedbacks, std::size_t index, const odc::ControlRelayOutputBlock& command, std::string& message)
{
	CommandStatus status = CommandStatus::SUCCESS;
	message = "Binary feedback event processing is a success";
	for(auto& fb : feedbacks)
	{
		if(fb->delay != 0)
		{
			ptimer_t ptimer = pIOS->make_steady_timer();
			ptimer->expires_from_now(std::chrono::milliseconds(fb->delay));
			ptimer->async_wait([this,fb,index,command,ptimer](asio::error_code)
				{
					SendOneBinaryFeedback(fb,index,command);
				});
		}
		else
		{
			auto stat_msg = SendOneBinaryFeedback(fb,index,command);
			if(stat_msg.first != CommandStatus::SUCCESS)
			{
				status = stat_msg.first;
				message = stat_msg.second;
			}
		}
	}
	return status;
}

CommandStatus SimPort::HandlePositionFeedback(const std::shared_ptr<PositionFeedback>& binary_position, const odc::ControlRelayOutputBlock& command, std::string& message)
{
	CommandStatus status = CommandStatus::NOT_SUPPORTED;
	message = "This binary position point is not supported";
	if (binary_position->type == FeedbackType::ANALOG)
		status = HandlePositionFeedbackForAnalog(binary_position, command, message);
	else if (binary_position->type == FeedbackType::BINARY)
		status = HandlePositionFeedbackForBinary(binary_position, command, message);
	else if (binary_position->type == FeedbackType::BCD)
		status = HandlePositionFeedbackForBCD(binary_position, command, message);
	return status;
}

CommandStatus SimPort::HandlePositionFeedbackForAnalog(const std::shared_ptr<PositionFeedback>& binary_position, const odc::ControlRelayOutputBlock& command, std::string& message)
{
	CommandStatus status = CommandStatus::NOT_SUPPORTED;
	message = "this binary position control is not supported";
	const std::size_t index = binary_position->indexes[0];
	if (pSimConf->IsIndex(odc::EventType::Analog, index))
	{
		if (!pSimConf->ForcedState(odc::EventType::Analog, index))
		{
			PositionAction action = binary_position->action[ON];
			if (IsOffCommand(command.functionCode))
				action = binary_position->action[OFF];
			auto event = pSimConf->Event(odc::EventType::Analog, index);
			double payload = event->GetPayload<odc::EventType::Analog>();
			if (action == PositionAction::RAISE)
			{
				if (payload + binary_position->tap_step <= binary_position->raise_limit)
				{
					payload += binary_position->tap_step;
					event->SetPayload<odc::EventType::Analog>(std::move(payload));
					event->SetTimestamp(msSinceEpoch()+sys_time_offset);
					PostPublishEvent(event);
					message = "binary position event processing a success";
					status = CommandStatus::SUCCESS;
				}
				else
				{
					message = "this binary control is out or range";
					status = CommandStatus::OUT_OF_RANGE;
				}
			}
			else if (action == PositionAction::LOWER)
			{
				if (payload - binary_position->tap_step >= binary_position->lower_limit)
				{
					payload -= binary_position->tap_step;
					event->SetPayload<odc::EventType::Analog>(std::move(payload));
					event->SetTimestamp(msSinceEpoch()+sys_time_offset);
					PostPublishEvent(event);
					message = "binary position event processing a success";
					status = CommandStatus::SUCCESS;
				}
				else
				{
					message = "this binary control is out or range";
					status = CommandStatus::OUT_OF_RANGE;
				}
			}
		}
		else
		{
			message = "this binary control position is blocked due to forced state";
			status = CommandStatus::BLOCKED;
		}
	}
	return status;
}

CommandStatus SimPort::HandlePositionFeedbackForBinary(const std::shared_ptr<PositionFeedback>& binary_position, const odc::ControlRelayOutputBlock& command, std::string& message)
{
	CommandStatus status = CommandStatus::NOT_SUPPORTED;
	message = "this binary control position is not supported";

	// check for all the binary indexes present
	std::string binary;
	for (std::size_t index : binary_position->indexes)
	{
		if (!pSimConf->IsIndex(odc::EventType::Binary, index))
			return status;
		if (pSimConf->ForcedState(odc::EventType::Binary, index))
		{
			message = "this binary control position is blocked due to forced state";
			return CommandStatus::BLOCKED;
		}
		binary += std::to_string(static_cast<bool>(pSimConf->Payload(odc::EventType::Binary, index)));
	}

	std::size_t payload = odc::to_decimal(binary);
	PositionAction action = binary_position->action[ON];
	if (IsOffCommand(command.functionCode))
		action = binary_position->action[OFF];
	if (action == PositionAction::RAISE)
	{
		if (payload + binary_position->tap_step <= binary_position->raise_limit)
		{
			payload += int(binary_position->tap_step);
			binary = odc::to_binary(payload, binary_position->indexes.size());
			PublishBinaryEvents(binary_position->indexes, binary);
			message = "the event processing for this binary control position is a success";
			status = CommandStatus::SUCCESS;
		}
		else
		{
			message = "this binary control is out or range";
			status = CommandStatus::OUT_OF_RANGE;
		}
	}
	else if (action == PositionAction::LOWER)
	{
		if (payload - binary_position->tap_step >= binary_position->lower_limit)
		{
			payload -= int(binary_position->tap_step);
			binary = odc::to_binary(payload, binary_position->indexes.size());
			PublishBinaryEvents(binary_position->indexes, binary);
			message = "the event processing for this binary control position is a success";
			status = CommandStatus::SUCCESS;
		}
		else
		{
			message = "this binary control is out or range";
			status = CommandStatus::OUT_OF_RANGE;
		}
	}
	return status;
}

CommandStatus SimPort::HandlePositionFeedbackForBCD(const std::shared_ptr<PositionFeedback>& binary_position, const odc::ControlRelayOutputBlock& command, std::string& message)
{
	CommandStatus status = CommandStatus::NOT_SUPPORTED;
	message = "this binary control position is not supported for bcd type";
	std::string bcd_binary;
	for (std::size_t index : binary_position->indexes)
	{
		if (!pSimConf->IsIndex(odc::EventType::Binary, index))
			return status;
		if (pSimConf->ForcedState(odc::EventType::Binary, index))
		{
			message = "this binary control position is blocked due to forced state";
			return CommandStatus::BLOCKED;
		}
		bcd_binary += std::to_string(static_cast<bool>(pSimConf->Payload(odc::EventType::Binary, index)));
	}

	std::size_t payload = bcd_encoded_to_decimal(bcd_binary);
	PositionAction action = binary_position->action[ON];
	if (IsOffCommand(command.functionCode))
		action = binary_position->action[OFF];
	if (action == PositionAction::RAISE)
	{
		if (payload + binary_position->tap_step <= binary_position->raise_limit)
		{
			payload += int(binary_position->tap_step);
			bcd_binary = odc::decimal_to_bcd_encoded_string(payload, binary_position->indexes.size());
			PublishBinaryEvents(binary_position->indexes, bcd_binary);
			message = "the event processing for this binary control position is a success";
			status = CommandStatus::SUCCESS;
		}
		else
		{
			message = "this binary control is out or range";
			status = CommandStatus::OUT_OF_RANGE;
		}
	}
	else if (action == PositionAction::LOWER)
	{
		if (payload - binary_position->tap_step >= binary_position->lower_limit)
		{
			payload -= int(binary_position->tap_step);
			bcd_binary = odc::decimal_to_bcd_encoded_string(payload, binary_position->indexes.size());
			PublishBinaryEvents(binary_position->indexes, bcd_binary);
			message = "the event processing for this binary control position is a success";
			status = CommandStatus::SUCCESS;
		}
		else
		{
			message = "this binary control is out or range";
			status = CommandStatus::OUT_OF_RANGE;
		}
	}
	return status;
}

void SimPort::EventResponse(const std::string& message, std::size_t index, SharedStatusCallback_t pStatusCallback, CommandStatus status)
{
	if(Log.ShouldLog(spdlog::level::trace))
		Log.Trace("{} : {} for Index {}", Name, message, index);
	(*pStatusCallback)(status);
}

bool SimPort::IsOffCommand(odc::ControlCode code) const
{
	return code == ControlCode::LATCH_OFF ||
	       code == ControlCode::TRIP_PULSE_ON ||
	       code == ControlCode::PULSE_OFF;
}

bool SimPort::IsOnCommand(odc::ControlCode code) const
{
	return code == ControlCode::LATCH_ON ||
	       code == ControlCode::CLOSE_PULSE_ON ||
	       code == ControlCode::PULSE_ON;
}

