#include "fast_otel/core/tracer.h"
#include "fast_otel/export/exporter_thread.h"

#include <atomic>
#include <chrono>
#include <cstdio>

int main() {
    using namespace fast_otel;

    // Smaller config for the demo
    constexpr TracerConfig config{
        .pool_size = 8192,
        .ring_buffer_size = 16384,
        .max_attributes = 8,
    };
    static_assert(validate_config(config));

    Tracer<config> tracer;
    std::atomic<uint64_t> exported{0};

    ExporterThread exporter(
        tracer,
        [&](std::span<const SpanData<config>> spans) {
            exported.fetch_add(spans.size(), std::memory_order_relaxed);
        },
        std::chrono::milliseconds(5));

    exporter.start();

    // Simulate a hot loop
    constexpr int kIterations = 1'000'000;
    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < kIterations; ++i) {
        auto span = tracer.start_span("tick");
        span.set_attribute("seq", int64_t{i});
        span.set_attribute("symbol", std::string_view("ES"));
        span.set_attribute("bid", 5432.75 + (i % 100) * 0.25);
    }

    auto elapsed = std::chrono::steady_clock::now() - start;
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    exporter.stop();

    auto total_exported = exported.load(std::memory_order_relaxed);
    auto ns_per_span = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()
                       / kIterations;

    std::printf("Created %d spans in %lld ms\n", kIterations, elapsed_ms.count());
    std::printf("Average: %lld ns/span\n", ns_per_span);
    std::printf("Throughput: %.1f M spans/sec\n",
                kIterations / (elapsed_ms.count() / 1000.0) / 1e6);
    std::printf("Exported: %llu spans\n",
                static_cast<unsigned long long>(total_exported));

    return 0;
}
