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
 * ConnectorTestHelpers.h
 */

#ifndef CONNECTORTESTHELPERS_H_
#define CONNECTORTESTHELPERS_H_

#include "TestODCHelpers.h"
#include "TestPorts.h"
#include "../../../opendatacon/DataConnector.h"
#include <catch.hpp>
#include <chrono>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>

//DataConcentrator is a friend of DataConnector
class DataConcentrator
{
public:
	static const auto& ConnectorFlows(DataConnector& Con)
	{
		return Con.SenderFlows;
	}
	template<typename Func>
	static void ConnectorForEachFlow(DataConnector& Con, Func&& func)
	{
		Con.ForEachFlow(func);
	}
	static void ConnectorAddTransform(DataConnector& Con, const std::string& Sender, std::shared_ptr<odc::Transform> pTx)
	{
		Con.SenderTransforms[Sender].push_back(pTx);
	}
	static void ConnectorReplaceAddress(DataConnector& Con, const std::string& PortName, odc::IOHandler* Addr)
	{
		Con.ReplaceAddress(PortName, Addr);
	}
};

namespace odc
{

using ConnectionPairs = std::initializer_list<std::pair<std::string,std::string>>;

//Logging and a live io_service for the duration of a test
class TestEnv
{
public:
	TestEnv()
	{
		TestSetup();
		ios = asio_service::Get();
		work = ios->make_work();
	}
	~TestEnv()
	{
		work.reset();
		TestTearDown();
	}
private:
	decltype(asio_service::Get()) ios;
	decltype(ios->make_work()) work;
};

inline Json::Value MakeConnectionConf(ConnectionPairs pairs)
{
	Json::Value conf;
	Json::ArrayIndex n = 0;
	for(const auto& p : pairs)
	{
		conf["Connections"][n]["Name"] = p.first+"to"+p.second;
		conf["Connections"][n]["Port1"] = p.first;
		conf["Connections"][n]["Port2"] = p.second;
		n++;
	}
	return conf;
}

inline Json::Value Strings(std::initializer_list<std::string> values)
{
	Json::Value array(Json::arrayValue);
	for(const auto& v : values)
		array.append(v);
	return array;
}

//hub H connected to each leaf. A null restriction leaves the connection unrestricted
inline Json::Value HubConf(std::initializer_list<std::pair<std::string,Json::Value>> leaves)
{
	Json::Value conf;
	Json::ArrayIndex n = 0;
	for(const auto& leaf : leaves)
	{
		conf["Connections"][n]["Name"] = "Hto"+leaf.first;
		conf["Connections"][n]["Port1"] = "H";
		conf["Connections"][n]["Port2"] = leaf.first;
		if(!leaf.second.isNull())
			conf["Connections"][n]["EventSourceRestriction"] = leaf.second;
		n++;
	}
	return conf;
}

inline Json::Value DeviceConf()
{
	return HubConf({
			{"A",Strings({"deviceA"})},{"B",Strings({"deviceB"})},{"C",Strings({"deviceC"})}
		});
}

inline std::shared_ptr<EventInfo> MakeAnalog(size_t index, const std::string& source, double value = 1.0)
{
	auto event = std::make_shared<EventInfo>(EventType::Analog,index,source);
	event->SetPayload<EventType::Analog>(std::move(value));
	return event;
}

inline std::shared_ptr<EventInfo> MakeConnectState(const std::string& source, ConnectState state)
{
	auto event = std::make_shared<EventInfo>(EventType::ConnectState,0,source);
	event->SetPayload<EventType::ConnectState>(std::move(state));
	return event;
}

//Call action with a status callback, and wait for it
template<typename Action>
CommandStatus WaitForStatus(Action action)
{
	struct Result
	{
		std::atomic_bool done{false};
		CommandStatus status{CommandStatus::UNDEFINED};
		std::atomic_int calls{0};
	};
	auto result = std::make_shared<Result>();
	action(std::make_shared<std::function<void (CommandStatus)>>([result](CommandStatus status)
		{
			result->status = status;
			result->calls++;
			result->done = true;
		}));

	auto ios = odc::asio_service::Get();
	const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(5);
	while(!result->done && std::chrono::steady_clock::now() < deadline)
		ios->run_one_for(std::chrono::milliseconds(10));
	//let any erroneous extra callbacks run
	ios->run_one_for(std::chrono::milliseconds(1));
	REQUIRE(result->done);
	CHECK(result->calls == 1);
	return result->status;
}

//Run an event through a connector
inline CommandStatus SendEvent(DataConnector& Con, const std::shared_ptr<const EventInfo>& event, const std::string& sender)
{
	return WaitForStatus([&](SharedStatusCallback_t callback) { Con.Event(event,sender,callback); });
}

//Publish from a port to its subscribers
inline CommandStatus PublishAndWait(RecordingPort& port, std::shared_ptr<EventInfo> event)
{
	return WaitForStatus([&](SharedStatusCallback_t callback) { port.Publish(event,callback); });
}

inline void Pump(std::chrono::milliseconds duration)
{
	auto ios = odc::asio_service::Get();
	const auto end = std::chrono::steady_clock::now()+duration;
	while(std::chrono::steady_clock::now() < end)
		ios->run_one_for(std::chrono::milliseconds(5));
}

inline bool PortInDemand(IOHandler& port, const std::string& demander)
{
	auto demands = port.GetDemands();
	if(demands.find("") == demands.end() || demands.at("").find(demander) == demands.at("").end())
		return false;
	return demands.at("").at(demander);
}

inline bool Subscribed(IOHandler& port, const std::string& connector)
{
	return port.GetSubscribers().count(connector) > 0;
}

inline void ReplacePort(std::unique_ptr<RecordingPort>& port)
{
	auto name = port->GetName();
	auto subscribers = port->GetSubscribers();
	auto demands = port->GetDemands();

	IOHandler::GetIOHandlers().erase(name);
	port = nullptr;
	port = std::make_unique<RecordingPort>(name);

	for(const auto& sub : subscribers)
		port->Subscribe(sub.second,sub.first);
	for(const auto& demand : demands[""])
		if(demand.second)
			port->Event(ConnectState::CONNECTED,demand.first);
	for(const auto& sub : subscribers)
		if(auto pConn = dynamic_cast<DataConnector*>(sub.second))
			DataConcentrator::ConnectorReplaceAddress(*pConn,name,port.get());
}

inline void RemoveConnector(std::unique_ptr<DataConnector>& conn)
{
	auto name = conn->GetName();
	DataConcentrator::ConnectorForEachFlow(*conn, [&](const auto& flow) { flow.second->UnSubscribe(name); });
	IOHandler::GetIOHandlers().erase(name);
	conn = nullptr;
}

inline void ReplaceConnector(std::unique_ptr<DataConnector>& conn, const Json::Value& conf)
{
	auto name = conn->GetName();
	RemoveConnector(conn);
	conn = std::make_unique<DataConnector>(name,"",conf);
	conn->Build();
	conn->Enable();
}

inline void CheckInvariants(DataConnector& Con)
{
	for(const auto& sender_flows : DataConcentrator::ConnectorFlows(Con))
	{
		REQUIRE(IOHandler::GetIOHandlers().count(sender_flows.first) == 1);
		const auto& subscribers = IOHandler::GetIOHandlers().at(sender_flows.first)->GetSubscribers();
		REQUIRE(subscribers.count(Con.GetName()) == 1);
		CHECK(subscribers.at(Con.GetName()) == &Con);
	}
	DataConcentrator::ConnectorForEachFlow(Con, [&](const auto& flow)
		{
			REQUIRE(IOHandler::GetIOHandlers().count(flow.first) == 1);
			CHECK(flow.second == IOHandler::GetIOHandlers().at(flow.first));
		});
}

//Hub H connected to leaves A, B and C
struct Topology
{
	explicit Topology(const Json::Value& conf = MakeConnectionConf({{"H","A"},{"H","B"},{"H","C"}})):
		Conn(std::make_unique<DataConnector>("Conn","",conf))
	{
		Conn->Build();
		Conn->Enable();
	}

	TestEnv env;
	std::unique_ptr<RecordingPort> H = std::make_unique<RecordingPort>("H");
	std::unique_ptr<RecordingPort> A = std::make_unique<RecordingPort>("A");
	std::unique_ptr<RecordingPort> B = std::make_unique<RecordingPort>("B");
	std::unique_ptr<RecordingPort> C = std::make_unique<RecordingPort>("C");
	std::unique_ptr<DataConnector> Conn;
};

}

#endif /* CONNECTORTESTHELPERS_H_ */
