#include "fast_otel/core/tracer.h"
#include "fast_otel/export/exporter_thread.h"

#include <benchmark/benchmark.h>

#include <atomic>

namespace {

using namespace fast_otel;

inline constexpr TracerConfig kBenchConfig{
    .pool_size = 65536,
    .ring_buffer_size = 131072,
};
static_assert(validate_config(kBenchConfig));

// Sustained throughput with exporter thread running
void BM_SustainedThroughput(benchmark::State& state) {
    Tracer<kBenchConfig> tracer;

    std::atomic<uint64_t> exported_count{0};

    ExporterThread exporter(
        tracer,
        [&](std::span<const SpanData<kBenchConfig>> spans) {
            exported_count.fetch_add(spans.size(), std::memory_order_relaxed);
        },
        std::chrono::milliseconds(1));

    exporter.start();

    for (auto _ : state) {
        auto span = tracer.start_span("throughput_test");
        span.set_attribute("i", int64_t{42});
        span.end();
    }

    exporter.stop();

    state.counters["exported"] = static_cast<double>(
        exported_count.load(std::memory_order_relaxed));
    state.counters["spans/sec"] = benchmark::Counter(
        static_cast<double>(state.iterations()),
        benchmark::Counter::kIsRate);
}
BENCHMARK(BM_SustainedThroughput)->MinTime(2.0);

} // namespace
