/// Component-level breakdown: isolate where time is spent in span lifecycle.
/// This tells us which components to optimize and which are already fast enough.

#include "fast_otel/core/id_generator.h"
#include "fast_otel/core/span_data.h"
#include "fast_otel/core/tracer.h"
#include "fast_otel/export/spsc_ring_buffer.h"
#include "fast_otel/memory/span_pool.h"
#include "fast_otel/platform/timestamp.h"

#include <benchmark/benchmark.h>

#include <cstring>

namespace {

using namespace fast_otel;

inline constexpr TracerConfig kCfg{
    .pool_size = 65536,
    .ring_buffer_size = 131072,
    .max_attributes = 8,
};

// 1. TSC read alone
void BM_ReadTsc(benchmark::State& state) {
    for (auto _ : state) {
        benchmark::DoNotOptimize(read_tsc());
    }
}
BENCHMARK(BM_ReadTsc);

// 2. ID generation (trace_id = 16 bytes)
void BM_GenerateTraceId(benchmark::State& state) {
    IdGenerator gen;
    uint8_t buf[16];
    for (auto _ : state) {
        gen.generate_trace_id(std::span<uint8_t, 16>(buf));
        benchmark::DoNotOptimize(buf);
    }
}
BENCHMARK(BM_GenerateTraceId);

// 3. ID generation (span_id = 8 bytes)
void BM_GenerateSpanId(benchmark::State& state) {
    IdGenerator gen;
    uint8_t buf[8];
    for (auto _ : state) {
        gen.generate_span_id(std::span<uint8_t, 8>(buf));
        benchmark::DoNotOptimize(buf);
    }
}
BENCHMARK(BM_GenerateSpanId);

// 4. Pool acquire alone
void BM_PoolAcquire(benchmark::State& state) {
    SpanPool<kCfg> pool;
    std::vector<SpanData<kCfg>*> held;
    held.reserve(1024);

    for (auto _ : state) {
        auto* span = pool.acquire();
        benchmark::DoNotOptimize(span);
        held.push_back(span);

        if (held.size() >= 1024) {
            for (auto* s : held) pool.release(s);
            held.clear();
        }
    }
    for (auto* s : held) pool.release(s);
}
BENCHMARK(BM_PoolAcquire);

// 5. Pool acquire + release (round trip)
void BM_PoolAcquireRelease(benchmark::State& state) {
    SpanPool<kCfg> pool;
    for (auto _ : state) {
        auto* span = pool.acquire();
        benchmark::DoNotOptimize(span);
        pool.release(span);
    }
}
BENCHMARK(BM_PoolAcquireRelease);

// 6. SpanData::reset (memset)
void BM_SpanReset(benchmark::State& state) {
    SpanData<kCfg> span{};
    for (auto _ : state) {
        span.reset();
        benchmark::DoNotOptimize(span);
    }
}
BENCHMARK(BM_SpanReset);

// 7. set_name
void BM_SetName(benchmark::State& state) {
    SpanData<kCfg> span{};
    for (auto _ : state) {
        span.set_name("process_order");
        benchmark::DoNotOptimize(span);
    }
}
BENCHMARK(BM_SetName);

// 8. Ring buffer push
void BM_RingPush(benchmark::State& state) {
    SpscRingBuffer ring(131072);
    uint32_t val = 0;
    for (auto _ : state) {
        [[maybe_unused]] auto ok = ring.try_push(val++);
        // Pop to prevent filling
        if ((val & 0xFF) == 0) {
            for (int i = 0; i < 256; ++i) {
                [[maybe_unused]] auto v = ring.try_pop();
            }
        }
    }
}
BENCHMARK(BM_RingPush);

// 9. Set 4 attributes
void BM_SetFourAttributes(benchmark::State& state) {
    SpanData<kCfg> span{};
    for (auto _ : state) {
        span.attribute_count = 0;
        [[maybe_unused]] auto a = span.add_attribute("symbol", std::string_view("AAPL"));
        [[maybe_unused]] auto b = span.add_attribute("qty", int64_t{100});
        [[maybe_unused]] auto c = span.add_attribute("price", 185.50);
        [[maybe_unused]] auto d = span.add_attribute("is_buy", true);
        benchmark::DoNotOptimize(span);
    }
}
BENCHMARK(BM_SetFourAttributes);

// 10. Full span lifecycle (for comparison against sum of parts)
void BM_FullSpanLifecycle(benchmark::State& state) {
    Tracer<kCfg> tracer;
    std::vector<uint32_t> drain(256);

    for (auto _ : state) {
        auto span = tracer.start_span("process_order");
        span.set_attribute("symbol", std::string_view("AAPL"));
        span.set_attribute("qty", int64_t{100});
        span.set_attribute("price", 185.50);
        span.set_attribute("is_buy", true);
        span.end();

        if (tracer.ring_buffer().size_approx() > 60000) {
            auto n = tracer.ring_buffer().drain(drain);
            for (std::size_t i = 0; i < n; ++i) tracer.pool().release(drain[i]);
        }
    }
}
BENCHMARK(BM_FullSpanLifecycle);

} // namespace
