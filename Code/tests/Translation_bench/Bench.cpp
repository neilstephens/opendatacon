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
 * Bench.cpp
 *
 *  Author: Neil Stephens
 */

/*
 * Translation hot path benchmark. Counts allocations by replacing operator new. Not a test: run it by hand (it's built with TRANSLATION_BENCH, Release).
 *   Translation_bench ["<part of a scenario name>"]   runs all the scenarios, or some. BENCH_N and BENCH_PORTS scale it.
 */
#include <opendatacon/TranslationEngine.h>
#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <malloc.h>
#include <new>
#include <sstream>

static std::atomic<size_t> g_allocs {0};
static std::atomic<long> g_live {0}; //bytes allocated and not freed
void* operator new(size_t n)
{
	++g_allocs;
	if(auto p = std::malloc(n ? n : 1))
	{
		g_live += malloc_usable_size(p);
		return p;
	}
	throw std::bad_alloc();
}
static void Free(void* p) { if(p) g_live -= malloc_usable_size(p);std::free(p); }
void operator delete(void* p) noexcept { Free(p); }
void operator delete(void* p, size_t) noexcept { Free(p); }

using namespace odc;

static size_t RssKB()
{
	std::ifstream f("/proc/self/statm");
	size_t size, resident;
	f >> size >> resident;
	return resident * 4;
}

static std::shared_ptr<EventInfo> MakeAnalog(size_t index, double v)
{
	auto e = std::make_shared<EventInfo>(EventType::Analog, index, "SrcPort", QualityFlags::ONLINE, 1700000000123ULL);
	e->SetPayload<EventType::Analog>(std::move(v));
	return e;
}

struct Result { double ns_per_op; double allocs_per_op; };

template <typename F, typename Finish = void (*)()>
static Result Measure(F&& f, size_t n, Finish finish = []{})
{
	for(size_t i = 0; i < n/10; ++i)
		f(i);
	finish();
	auto a0 = g_allocs.load();
	auto t0 = std::chrono::steady_clock::now();
	for(size_t i = 0; i < n; ++i)
		f(i);
	finish();
	auto t1 = std::chrono::steady_clock::now();
	return {std::chrono::duration<double,std::nano>(t1-t0).count()/n, double(g_allocs.load()-a0)/n};
}

static Json::Value Parse(const std::string& json)
{
	Json::Value root; Json::CharReaderBuilder b; std::string errs; std::istringstream ss(json);
	Json::parseFromStream(b, ss, &root, &errs);
	return root;
}

//Collects what comes out, so that it isn't optimised away
struct Sinks
{
	std::mutex Mutex;
	std::vector<TranslationEngine::Message> Messages;
	std::atomic<size_t> EventCount {0};
};

//the translators post their work to the io pool (BENCH_THREADS threads, default 4)
struct IoThreads
{
	std::shared_ptr<odc::asio_service> ios = odc::asio_service::Get();
	decltype(ios->make_work()) work = ios->make_work();
	std::vector<std::thread> pool;
	IoThreads()
	{
		const int n = getenv("BENCH_THREADS") ? std::atoi(getenv("BENCH_THREADS")) : 4;
		for(int i = 0; i < n; ++i)
			pool.emplace_back([this]{ ios->run(); });
	}
	~IoThreads()
	{
		work.reset();
		for(auto& t : pool)
			t.join();
	}
};

//waits until everything that's been fed is finished
static void WaitFor(TranslationEngine& engine)
{
	std::promise<void> p;
	engine.Drain([&p](bool){ p.set_value(); });
	p.get_future().wait();
}

static std::unique_ptr<TranslationEngine> Make(const std::string& settings_json, const std::string& ptm_json, TranslationEngine::Direction d, Sinks& sinks)
{
	TranslationSettings s;
	ParseTranslationSettings(Parse(settings_json), s);
	PointTranslationMap ptm;
	if(!ptm_json.empty())
		ParsePointTranslationMap(Parse(ptm_json), ptm, false, false, "bench");
	auto engine = TranslationEngine::Create(s, ptm, d);
	engine->SetOutputs([&sinks](TranslationEngine::Message&& m){ std::scoped_lock lck(sinks.Mutex); sinks.Messages.push_back(std::move(m)); },
		[&sinks](EventsOut&& e){ sinks.EventCount += e.Items.size(); },
		[](const std::string& e){ std::fprintf(stderr, "error: %s\n", e.c_str()); });
	return engine;
}

static std::string PTM(size_t n)
{
	std::string s = R"({"Analog":[)";
	for(size_t i = 0; i < n; ++i)
		s += std::string(i ? "," : "") + R"({"Index":)" + std::to_string(i) + R"(,"Site":"S1","Device":"RTU)" + std::to_string(i/10) + R"(","Name":"Pt)" + std::to_string(i) + R"("})";
	return s + "]}";
}

static void Row(const char* name, const Result& ser, const Result& des)
{
	std::printf("%-34s | ser %8.0f ns %6.1f allocs %9.0f ev/s | des %8.0f ns %6.1f allocs %9.0f ev/s\n", name,
		ser.ns_per_op, ser.allocs_per_op, 1e9/ser.ns_per_op, des.ns_per_op, des.allocs_per_op, 1e9/des.ns_per_op);
}

static const char* g_filter = "";
static bool Want(const char* name) { return std::strstr(name, g_filter) != nullptr; }

static void Scenario(const char* name, const std::string& settings, const std::string& ptm_json, size_t points)
{
	if(!Want(name)) return;
	Sinks sinks;
	auto engine = Make(settings, ptm_json, TranslationEngine::Direction::Both, sinks);
	std::vector<std::shared_ptr<EventInfo>> events;
	for(size_t i = 0; i < points; ++i)
		events.push_back(MakeAnalog(i, 230.5 + i));
	const size_t N = getenv("BENCH_N") ? std::atoi(getenv("BENCH_N")) : 100000;
	auto clear = [&]{ std::scoped_lock lck(sinks.Mutex); sinks.Messages.clear(); };
	auto wait = [&]{ WaitFor(*engine); clear(); };
	//the whole of the work is timed, from feeding it to the last output, so this is throughput on the pool
	auto ser = Measure([&](size_t i){ engine->Feed(events[i % points], "Sender"); }, N, wait);
	for(size_t i = 0; i < points; ++i)
		engine->Feed(events[i], "Sender");
	WaitFor(*engine);
	std::vector<TranslationEngine::Message> msgs;
	{
		std::scoped_lock lck(sinks.Mutex);
		msgs = sinks.Messages;
	}
	auto des = Measure([&](size_t i){ const auto& m = msgs[i % points]; engine->FeedPayload(m.Channel, m.Key.data(), m.Key.size(), m.Value.data(), m.Value.size()); }, N, wait);
	if(sinks.EventCount == 0) std::fprintf(stderr, "no events came out of %s\n", name);
	Row(name, ser, des);
}

//Sparkplug B points, all of one device
static std::string SPB_PTM(size_t n)
{
	std::string s = R"({"Analog":[)";
	for(size_t i = 0; i < n; ++i)
		s += std::string(i ? "," : "") + R"({"Index":)" + std::to_string(i) + R"(,"Device":"RTU7","Name":"Pt)" + std::to_string(i) + R"(","Alias":")" + std::to_string(i + 10) + R"(","DataType":"Double","DataTypeId":"10"})";
	return s + "]}";
}
const char* SPB_SETTINGS = R"({"KeyClashDetection": "DYNAMIC", "DefaultPayloadCodec": "builtin:sparkplug_b",
	"DefaultKeyCodec": {"Codec": "builtin:sparkplug_b-topic", "Params": {"Group": "Plant1", "Node": "odc-01"}}})";

//A birth message: all the points in one message, written and then read (the cost is per message)
static void BatchScenario(const char* name, size_t points)
{
	if(!Want(name)) return;
	Sinks sinks;
	auto engine = Make(SPB_SETTINGS, SPB_PTM(points), TranslationEngine::Direction::Both, sinks);
	std::vector<std::shared_ptr<const EventInfo>> events;
	for(size_t i = 0; i < points; ++i)
		events.push_back(MakeAnalog(i, 230.5 + i));
	const size_t N = getenv("BENCH_N") ? std::atoi(getenv("BENCH_N")) / 100 : 1000;
	auto clear = [&]{ std::scoped_lock lck(sinks.Mutex); sinks.Messages.clear(); };
	auto wait = [&]{ WaitFor(*engine); clear(); };
	auto ser = Measure([&](size_t)
		{
			engine->FeedBatch(events, "Sender", {
			{"seq", Value(int64_t(1))}
		}, "birth");
		}, N, wait);
	engine->FeedBatch(events, "Sender", {
		{"seq", Value(int64_t(1))}
	}, "birth");
	WaitFor(*engine);
	TranslationEngine::Message msg;
	{
		std::scoped_lock lck(sinks.Mutex);
		msg = sinks.Messages.at(0);
	}
	auto des = Measure([&](size_t){ engine->FeedPayload(msg.Channel, msg.Key.data(), msg.Key.size(), msg.Value.data(), msg.Value.size(), "birth"); }, N, wait);
	if(sinks.EventCount == 0) std::fprintf(stderr, "no events came out of %s\n", name);
	std::printf("(%zu byte message) ", msg.Value.size());
	Row(name, ser, des);
}

const char* TEMPLATE_POINTS = R"("Codecs": {"t": {"Type": "Template",
	"Template": "{\"Id\":\"<POINT:Site>.<POINT:Device>.<POINT:Name>\",\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"Quality\":<QUALITY_NUMBER>,\"Time\":\"<TIME_TEXT>\"}",
	"Fields": [{"$Alias": "QUALITY_NUMBER", "$Field": "<QUALITY>", "$As": "Integer"}, {"$Alias": "TIME_TEXT", "$Field": "<TIMESTAMP>", "$As": "DateTime"}]},
	"k": {"Type": "Template", "Template": "<POINT:Site>/<POINT:Device>/<POINT:Name>"}},
	"DefaultPayloadCodec": "t", "DefaultKeyCodec": "k")";

int main(int argc, char** argv)
{
	IoThreads io;
	if(argc > 1) g_filter = argv[1]; //only the scenarios with this in their name
	std::printf("scenario                           | serialise (per event)                      | deserialise (per message)\n");
	Scenario("default template, no point map", R"({"KeyClashDetection": "DYNAMIC"})", "", 1);
	Scenario("template + point fields, 300 points", std::string("{") + TEMPLATE_POINTS + "}", PTM(300), 300);
	Scenario("default CBOR, no point map", R"({"KeyClashDetection": "DYNAMIC", "DefaultPayloadCodec": "builtin:default-cbor"})", "", 1);
	Scenario("default JSON, no point map", R"({"KeyClashDetection": "DYNAMIC", "DefaultPayloadCodec": "builtin:default-json"})", "", 1);
	Scenario("CBOR + point fields, 300 points", R"({"Codecs": {"c": {"Type": "CBOR", "Item": ["<TIMESTAMP>", "<EVENTTYPE>", "<SOURCEPORT>", "<INDEX>", "<QUALITY>", "<PAYLOAD>", "<POINT:Site>", "<POINT:Name>"]},
		"k": {"Type": "Template", "Template": "<POINT:Site>/<POINT:Device>/<POINT:Name>"}}, "DefaultPayloadCodec": "c", "DefaultKeyCodec": "k"})", PTM(300), 300);
	Scenario("Sparkplug B data, 1 point", SPB_SETTINGS, SPB_PTM(1), 1);
	Scenario("Sparkplug B data, 300 points", SPB_SETTINGS, SPB_PTM(300), 300);
	BatchScenario("Sparkplug B birth, 10 points", 10);
	BatchScenario("Sparkplug B birth, 300 points", 300);
	if(Want("dynamic key"))
	{
		Sinks sinks;
		auto engine = Make(R"({"Codecs": {"t": {"Type": "Template", "Template": "{\"Index\":<INDEX>,\"Value\":<PAYLOAD>,\"T\":<TIMESTAMP>}"},
			"k": {"Type": "Template", "Template": "<INDEX>-<TIMESTAMP>"}}, "DefaultPayloadCodec": "t", "DefaultKeyCodec": "k", "KeyClashDetection": "DYNAMIC"})", "", TranslationEngine::Direction::Forward, sinks);
		auto ev = MakeAnalog(1, 1.5);
		auto ser = Measure([&](size_t){ engine->Feed(ev, "Sender"); }, 100000, [&]{ WaitFor(*engine); std::scoped_lock lck(sinks.Mutex); sinks.Messages.clear(); });
		Row("dynamic key (per event)", ser, Result{0,0});
	}

	//a deployment-sized config: many ports, each with a few hundred PTM entries (memory and start-up)
	if(!*g_filter || std::strncmp(g_filter, "ports", 5) == 0)
	{
		const size_t ports = getenv("BENCH_PORTS") ? std::atoi(getenv("BENCH_PORTS")) : 200, entries = 300;
		const auto ptm_json = PTM(entries);
		using D = TranslationEngine::Direction;
		for(auto [name, direction] : {std::pair<const char*,D>{"forward", D::Forward}, {"reverse", D::Reverse}, {"both", D::Both}
		    })
		{
			//(memory is only meaningful for the first one run in a process: freed memory is reused)
			if(!Want((std::string("ports ") + name).c_str()))
				continue;
			auto rss0 = RssKB();
			const auto allocs0 = g_allocs.load();
			const auto live0 = g_live.load();
			auto t0 = std::chrono::steady_clock::now();
			std::vector<Sinks> sinks(ports);
			std::vector<std::unique_ptr<TranslationEngine>> engines;
			for(size_t p = 0; p < ports; ++p)
				engines.push_back(Make(std::string("{") + TEMPLATE_POINTS + "}", ptm_json, direction, sinks[p]));
			auto ms = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
			std::printf("%zu ports x %zu point map entries, %-7s: %6.0f ms to build (%.1f ms per port), %.1f kB RSS per port, %.0f allocations per point, %.0f bytes live per point\n",
				ports, entries, name, ms, ms/ports, double(RssKB()-rss0)/ports, double(g_allocs.load()-allocs0)/ports/entries, double(g_live.load()-live0)/ports/entries);
		}
	}
	return 0;
}
