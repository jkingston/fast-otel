#include "fast_otel/core/tracer.h"

#include <benchmark/benchmark.h>

namespace {

using namespace fast_otel;

inline constexpr TracerConfig kBenchConfig{
    .pool_size = 65536,
    .ring_buffer_size = 131072,
    .max_attributes = 8,
};
static_assert(validate_config(kBenchConfig));

// Measure span create + end (no attributes)
void BM_SpanCreateEnd(benchmark::State& state) {
    Tracer<kBenchConfig> tracer;

    // Pre-drain ring buffer to avoid filling up
    std::vector<uint32_t> drain_buf(256);

    for (auto _ : state) {
        auto span = tracer.start_span("bench_op");
        span.end();
        benchmark::DoNotOptimize(span);

        // Drain periodically to recycle pool slots
        if (tracer.ring_buffer().size_approx() > 60000) {
            auto count = tracer.ring_buffer().drain(drain_buf);
            for (std::size_t i = 0; i < count; ++i) {
                tracer.pool().release(drain_buf[i]);
            }
        }
    }
}
BENCHMARK(BM_SpanCreateEnd);

// Measure span create + set 4 attributes + end
void BM_SpanWithAttributes(benchmark::State& state) {
    Tracer<kBenchConfig> tracer;
    std::vector<uint32_t> drain_buf(256);

    for (auto _ : state) {
        auto span = tracer.start_span("order_fill");
        span.set_attribute("symbol", std::string_view("AAPL"));
        span.set_attribute("qty", int64_t{100});
        span.set_attribute("price", 185.50);
        span.set_attribute("is_buy", true);
        span.end();
        benchmark::DoNotOptimize(span);

        if (tracer.ring_buffer().size_approx() > 60000) {
            auto count = tracer.ring_buffer().drain(drain_buf);
            for (std::size_t i = 0; i < count; ++i) {
                tracer.pool().release(drain_buf[i]);
            }
        }
    }
}
BENCHMARK(BM_SpanWithAttributes);

// Measure child span creation
void BM_ChildSpan(benchmark::State& state) {
    Tracer<kBenchConfig> tracer;
    std::vector<uint32_t> drain_buf(256);

    auto parent = tracer.start_span("parent");
    auto parent_ctx = parent.context();

    for (auto _ : state) {
        auto child = tracer.start_span("child", parent_ctx);
        child.end();
        benchmark::DoNotOptimize(child);

        if (tracer.ring_buffer().size_approx() > 60000) {
            auto count = tracer.ring_buffer().drain(drain_buf);
            for (std::size_t i = 0; i < count; ++i) {
                tracer.pool().release(drain_buf[i]);
            }
        }
    }
}
BENCHMARK(BM_ChildSpan);

} // namespace
