// Serivexa v0.2.0 성능 벤치마크 하네스 (외부 벤치마크 프레임워크 의존 없음).
// 측정 항목:
//   - JSON 파싱/직렬화 처리량 (Serivexa vs nlohmann/json 3.12.0)
//   - Binary (SVXB) 디코딩/인코딩 처리량
//   - 규모별 (1 KB, 10 KB, 100 KB, 1 MB, 10 MB) 및 데이터 유형별 (숫자 배열, 문자열 배열, 중첩 객체, 바이너리)
//   - 평균 · P95 · P99 지연 시간, 출력 크기, 동적 할당 횟수 · 할당 바이트 (전역 operator new 계측)
//   - JSON Lines 스트리밍 메모리 및 처리량
//   - Axiontela JobSystem 기반 대규모 독립 객체 병렬 직렬화 확장성

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <numeric>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <serivexa/archive/HashSink.hpp>
#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/BinaryStream.hpp>
#include <serivexa/json/Json.hpp>
#include <serivexa/json/JsonStream.hpp>

#if defined(SERIVEXA_BENCH_HAS_TASK)
#include <axiontela/task/JobSystem.hpp>
#endif

// --- 전역 할당 계측 (단일 스레드 벤치마크 구간에서 정확 측정) ---------------------
namespace {

std::atomic<bool> g_trackAlloc{false};
std::atomic<std::uint64_t> g_allocCount{0};
std::atomic<std::uint64_t> g_allocBytes{0};

} // namespace

void* operator new(std::size_t size) {
    if (g_trackAlloc.load(std::memory_order_relaxed)) {
        g_allocCount.fetch_add(1, std::memory_order_relaxed);
        g_allocBytes.fetch_add(size, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace serivexa;
using Clock = std::chrono::steady_clock;

namespace {

struct BenchStats {
    double avgMs = 0.0;
    double p95Ms = 0.0;
    double p99Ms = 0.0;
    double mbPerSec = 0.0;
    std::uint64_t allocs = 0;
    std::uint64_t allocBytes = 0;
};

template <class Fn>
BenchStats runBench(usize iterations, usize payloadBytes, Fn&& fn) {
    // 워밍업 1회
    fn();

    std::vector<double> times;
    times.reserve(iterations);

    // 1회 할당 계측
    g_allocCount.store(0, std::memory_order_relaxed);
    g_allocBytes.store(0, std::memory_order_relaxed);
    g_trackAlloc.store(true, std::memory_order_relaxed);
    fn();
    g_trackAlloc.store(false, std::memory_order_relaxed);
    const std::uint64_t allocs = g_allocCount.load(std::memory_order_relaxed);
    const std::uint64_t allocBytes = g_allocBytes.load(std::memory_order_relaxed);

    for (usize i = 0; i < iterations; ++i) {
        const auto t0 = Clock::now();
        fn();
        const auto t1 = Clock::now();
        times.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    std::sort(times.begin(), times.end());
    const double sum = std::accumulate(times.begin(), times.end(), 0.0);
    const double avg = sum / static_cast<double>(times.size());
    const usize idx95 = std::min(times.size() - 1, (times.size() * 95) / 100);
    const usize idx99 = std::min(times.size() - 1, (times.size() * 99) / 100);
    const double mb = static_cast<double>(payloadBytes) / (1024.0 * 1024.0);
    const double mbps = avg > 0.0 ? (mb / (avg / 1000.0)) : 0.0;
    return BenchStats{avg, times[idx95], times[idx99], mbps, allocs, allocBytes};
}

// 지정된 목표 바이트 크기에 가까운 구조화 JSON 문서 생성
Value makeDocument(usize targetBytes) {
    Value root = Value::object();
    Array items;
    usize approx = 0;
    u64 id = 1;
    while (approx < targetBytes) {
        Object rec;
        rec.set("id", id);
        rec.set("name", "entity_" + std::to_string(id));
        rec.set("active", (id % 2) == 0);
        rec.set("score", static_cast<f64>(id) * 1.25);
        rec.set("pos", Array{static_cast<f64>(id) * 0.5, static_cast<f64>(id) * -0.25, 10.0});
        rec.set("tags", Array{"alpha", "beta", "gamma"});
        items.push_back(Value(std::move(rec)));
        approx += 135;
        ++id;
    }
    root.ensureObject().set("version", u64{2});
    root.ensureObject().set("items", Value(std::move(items)));
    return root;
}

void printRow(const char* name, usize bytes, const BenchStats& st) {
    std::printf("%-34s | %8.1f KB | %7.3f ms | %7.3f ms | %7.3f ms | %8.1f MB/s | %7llu | %8.1f KB\n", name,
                static_cast<double>(bytes) / 1024.0, st.avgMs, st.p95Ms, st.p99Ms, st.mbPerSec,
                static_cast<unsigned long long>(st.allocs), static_cast<double>(st.allocBytes) / 1024.0);
}

} // namespace

int main() {
    std::printf("=== Serivexa %s Benchmark (Axiontela %s) ===\n", kSdkVersionString, kAxiontelaVersionString);
    std::printf("%-34s | %11s | %10s | %10s | %10s | %13s | %7s | %11s\n", "Benchmark", "Data Size", "Avg", "P95",
                "P99", "Throughput", "Allocs", "AllocBytes");
    std::printf("-----------------------------------------------------------------------------------------------------------------------\n");

    const std::vector<std::pair<const char*, usize>> sizes{
        {"1KB", 1024},
        {"10KB", 10 * 1024},
        {"100KB", 100 * 1024},
        {"1MB", 1024 * 1024},
        {"10MB", 10 * 1024 * 1024},
    };

    for (const auto& [label, target] : sizes) {
        const Value doc = makeDocument(target);
        const std::string jsonText = *json::write(doc);
        const std::vector<u8> svxbBytes = *binary::encode(doc);
        const nlohmann::json nloDoc = nlohmann::json::parse(jsonText);

        const usize iters = target >= (1024 * 1024) ? 5 : (target >= 100 * 1024 ? 15 : 50);

        // 1) Serivexa JSON Parse
        {
            std::string name = std::string("Serivexa JSON Parse ") + label;
            auto st = runBench(iters, jsonText.size(), [&] {
                auto r = json::parse(jsonText);
                if (!r) std::abort();
            });
            printRow(name.c_str(), jsonText.size(), st);
        }
        // 2) nlohmann JSON Parse
        {
            std::string name = std::string("nlohmann JSON Parse ") + label;
            auto st = runBench(iters, jsonText.size(), [&] {
                auto r = nlohmann::json::parse(jsonText);
                (void)r.size();
            });
            printRow(name.c_str(), jsonText.size(), st);
        }
        // 3) Serivexa JSON Write
        {
            std::string name = std::string("Serivexa JSON Write ") + label;
            auto st = runBench(iters, jsonText.size(), [&] {
                auto r = json::write(doc);
                if (!r) std::abort();
            });
            printRow(name.c_str(), jsonText.size(), st);
        }
        // 4) nlohmann JSON Write
        {
            std::string name = std::string("nlohmann JSON Write ") + label;
            auto st = runBench(iters, jsonText.size(), [&] {
                auto r = nloDoc.dump();
                (void)r.size();
            });
            printRow(name.c_str(), jsonText.size(), st);
        }
        // 5) Serivexa SVXB Decode
        {
            std::string name = std::string("Serivexa SVXB Decode ") + label;
            auto st = runBench(iters, svxbBytes.size(), [&] {
                auto r = binary::decode(svxbBytes);
                if (!r) std::abort();
            });
            printRow(name.c_str(), svxbBytes.size(), st);
        }
        // 6) Serivexa SVXB Encode
        {
            std::string name = std::string("Serivexa SVXB Encode ") + label;
            auto st = runBench(iters, svxbBytes.size(), [&] {
                auto r = binary::encode(doc);
                if (!r) std::abort();
            });
            printRow(name.c_str(), svxbBytes.size(), st);
        }
        std::printf("  [Size ratio %s] JSON=%zu B, SVXB=%zu B (%.1f%% of JSON)\n", label, jsonText.size(),
                    svxbBytes.size(), 100.0 * static_cast<double>(svxbBytes.size()) / static_cast<double>(jsonText.size()));
    }

    // 7) JSON Lines 스트리밍 (10,000 레코드)
    {
        std::string ndjson;
        {
            StringOutputStream out(ndjson);
            json::JsonLinesWriter w(out);
            for (u64 i = 0; i < 10000; ++i) {
                Value rec = Object{{"id", i}, {"msg", "log_line_payload"}, {"lvl", i % 4}};
                (void)w.writeRecord(rec);
            }
            (void)w.flush();
        }
        auto st = runBench(5, ndjson.size(), [&] {
            MemoryInputStream in(ndjson);
            json::JsonLinesReader r(in);
            usize count = 0;
            while (true) {
                auto item = r.nextValue();
                if (!item || !item->has_value()) break;
                ++count;
            }
            if (count != 10000) std::abort();
        });
        printRow("Serivexa JSONL Stream 10k", ndjson.size(), st);
    }

#if defined(SERIVEXA_BENCH_HAS_TASK)
    // 8) 대규모 독립 객체 병렬 직렬화 (Axiontela JobSystem vs 순차)
    {
        constexpr usize kDocs = 2000;
        std::vector<Value> docs;
        docs.reserve(kDocs);
        usize totalBytes = 0;
        for (usize i = 0; i < kDocs; ++i) {
            docs.push_back(makeDocument(1024));
        }
        std::vector<std::vector<u8>> outputs(kDocs);

        auto seqStats = runBench(5, kDocs * 1024, [&] {
            for (usize i = 0; i < kDocs; ++i) {
                outputs[i] = *binary::encode(docs[i]);
            }
        });
        for (const auto& b : outputs) totalBytes += b.size();
        printRow("Batch SVXB Sequential (2000x1KB)", totalBytes, seqStats);

        axiontela::JobSystem jobs(4);
        auto parStats = runBench(5, totalBytes, [&] {
            axiontela::parallelFor(&jobs, kDocs, 64, [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i) {
                    outputs[i] = *binary::encode(docs[i]);
                }
            });
        });
        printRow("Batch SVXB Parallel 4T (2000x1KB)", totalBytes, parStats);
    }
#endif

    return 0;
}
