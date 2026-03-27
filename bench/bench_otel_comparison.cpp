/// Comparison benchmark: fast_otel vs official opentelemetry-cpp SDK.
///
/// Methodology (inspired by Aeron/Gil Tene):
///   - Constant-rate injection (open-loop) to avoid coordinated omission
///   - HdrHistogram for latency recording with corrected values
///   - Separate warmup and measurement phases
///   - Reports full percentile distribution (p50, p90, p99, p99.9, p99.99, max)
///   - Tests at multiple target rates

#include "fast_otel/core/tracer.h"
#include "fast_otel/platform/timestamp.h"

#include <opentelemetry/exporters/memory/in_memory_span_exporter.h>
#include <opentelemetry/sdk/trace/simple_processor.h>
#include <opentelemetry/sdk/trace/tracer_provider.h>
#include <opentelemetry/trace/provider.h>

#include "src/hdr_histogram.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace otel_sdk = opentelemetry::sdk::trace;
namespace otel_mem = opentelemetry::exporter::memory;

using namespace fast_otel;
using Clock = std::chrono::steady_clock;
using NanoTime = std::chrono::nanoseconds;

// ---------------------------------------------------------------------------
// Histogram wrapper
// ---------------------------------------------------------------------------

struct Histogram {
    hdr_histogram* h = nullptr;

    Histogram() {
        // Track latencies from 1ns to 100ms with 3 significant digits
        hdr_init(1, 100'000'000, 3, &h);
    }
    ~Histogram() { if (h) hdr_close(h); }

    Histogram(const Histogram&) = delete;
    Histogram& operator=(const Histogram&) = delete;

    void record(int64_t value_ns) {
        hdr_record_value(h, value_ns);
    }

    /// Record with coordinated omission correction.
    /// expected_interval_ns is the intended gap between operations.
    void record_corrected(int64_t value_ns, int64_t expected_interval_ns) {
        hdr_record_corrected_value(h, value_ns, expected_interval_ns);
    }

    void reset() { hdr_reset(h); }

    [[nodiscard]] int64_t percentile(double p) const {
        return hdr_value_at_percentile(h, p);
    }

    [[nodiscard]] int64_t max_value() const { return hdr_max(h); }
    [[nodiscard]] int64_t min_value() const { return hdr_min(h); }
    [[nodiscard]] double mean() const { return hdr_mean(h); }
    [[nodiscard]] int64_t total_count() const { return h->total_count; }

    void print(const char* label) const {
        std::printf("  %-40s %8lld %8lld %8lld %8lld %8lld %8lld %10lld  (%lld samples)\n",
                    label,
                    static_cast<long long>(percentile(50.0)),
                    static_cast<long long>(percentile(90.0)),
                    static_cast<long long>(percentile(99.0)),
                    static_cast<long long>(percentile(99.9)),
                    static_cast<long long>(percentile(99.99)),
                    static_cast<long long>(percentile(99.999)),
                    static_cast<long long>(max_value()),
                    static_cast<long long>(total_count()));
    }
};

// ---------------------------------------------------------------------------
// Benchmark runner
// ---------------------------------------------------------------------------

/// Runs a benchmark at a constant target rate with coordinated omission correction.
///
/// The callback receives the intended start time and returns after the operation.
/// Latency = actual_completion_time - intended_start_time (captures queuing delay).
void run_constant_rate_bench(
    const char* label,
    int64_t target_rate,  // operations per second
    int warmup_ops,
    int measurement_ops,
    std::function<void()> setup,
    std::function<void()> operation)
{
    setup();

    auto interval_ns = static_cast<int64_t>(1'000'000'000.0 / target_rate);
    Histogram warmup_hist;
    Histogram hist;

    // --- Warmup ---
    auto next_intended = Clock::now();
    for (int i = 0; i < warmup_ops; ++i) {
        auto intended = next_intended;
        operation();
        auto end = Clock::now();
        auto latency = std::chrono::duration_cast<NanoTime>(end - intended).count();
        warmup_hist.record(latency);
        next_intended = intended + NanoTime(interval_ns);

        // If we've fallen behind, catch up (but still record the backlog)
        if (Clock::now() > next_intended) {
            next_intended = Clock::now();
        }
    }

    // --- Measurement ---
    // Brief pause to let the system settle
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    next_intended = Clock::now();
    for (int i = 0; i < measurement_ops; ++i) {
        auto intended = next_intended;
        operation();
        auto end = Clock::now();
        auto latency_ns = std::chrono::duration_cast<NanoTime>(end - intended).count();

        // Record with coordinated omission correction
        hist.record_corrected(latency_ns, interval_ns);

        next_intended = intended + NanoTime(interval_ns);

        // If behind schedule, don't sleep — just record the drift
        auto now = Clock::now();
        if (next_intended > now) {
            // Busy-wait to avoid sleep jitter
            while (Clock::now() < next_intended) {}
        } else {
            // We're behind — catch up marker
            next_intended = now;
        }
    }

    // --- Report ---
    char full_label[256];
    std::snprintf(full_label, sizeof(full_label), "%s @ %lldK/s",
                  label, static_cast<long long>(target_rate / 1000));
    hist.print(full_label);
}

// ---------------------------------------------------------------------------
// fast_otel workloads
// ---------------------------------------------------------------------------

inline constexpr TracerConfig kBenchConfig{
    .pool_size = 65536,
    .ring_buffer_size = 131072,
    .max_attributes = 8,
};
static_assert(validate_config(kBenchConfig));

// Global tracer to avoid construction in the hot loop
static Tracer<kBenchConfig>* g_fast_tracer = nullptr;
static std::vector<uint32_t> g_drain_buf(256);

void fast_drain_if_needed() {
    if (g_fast_tracer->ring_buffer().size_approx() > 60000) {
        auto count = g_fast_tracer->ring_buffer().drain(g_drain_buf);
        for (std::size_t i = 0; i < count; ++i) {
            g_fast_tracer->pool().release(g_drain_buf[i]);
        }
    }
}

void fast_span_create_end() {
    auto span = g_fast_tracer->start_span("bench_op");
    span.end();
    fast_drain_if_needed();
}

void fast_span_with_attrs() {
    auto span = g_fast_tracer->start_span("order_fill");
    span.set_attribute("symbol", std::string_view("AAPL"));
    span.set_attribute("qty", int64_t{100});
    span.set_attribute("price", 185.50);
    span.set_attribute("is_buy", true);
    span.end();
    fast_drain_if_needed();
}

// ---------------------------------------------------------------------------
// Official otel-cpp workloads
// ---------------------------------------------------------------------------

static std::shared_ptr<otel_sdk::TracerProvider> g_otel_provider;
static opentelemetry::nostd::shared_ptr<opentelemetry::trace::Tracer> g_otel_tracer;

void setup_otel() {
    auto exporter = std::make_unique<otel_mem::InMemorySpanExporter>();
    auto processor = std::make_unique<otel_sdk::SimpleSpanProcessor>(
        std::move(exporter));
    g_otel_provider = std::make_shared<otel_sdk::TracerProvider>(
        std::move(processor));
    g_otel_tracer = g_otel_provider->GetTracer("bench");
}

void otel_span_create_end() {
    auto span = g_otel_tracer->StartSpan("bench_op");
    span->End();
}

void otel_span_with_attrs() {
    auto span = g_otel_tracer->StartSpan("order_fill");
    span->SetAttribute("symbol", "AAPL");
    span->SetAttribute("qty", int64_t{100});
    span->SetAttribute("price", 185.50);
    span->SetAttribute("is_buy", true);
    span->End();
}

} // namespace

// ---------------------------------------------------------------------------
// Main — run all benchmarks
// ---------------------------------------------------------------------------

int main() {
    // Target rates to test at (spans/sec)
    constexpr int64_t rates[] = {100'000, 500'000, 1'000'000, 5'000'000};
    constexpr int kWarmupOps = 50'000;
    constexpr int kMeasurementOps = 500'000;

    std::printf("\nLatency Distribution Benchmark — fast_otel vs opentelemetry-cpp\n");
    std::printf("Methodology: constant-rate injection, HdrHistogram with CO correction\n");
    std::printf("Warmup: %d ops, Measurement: %d ops\n\n", kWarmupOps, kMeasurementOps);

    std::printf("  %-40s %8s %8s %8s %8s %8s %8s %10s\n",
                "Benchmark", "p50", "p90", "p99", "p99.9", "p99.99", "p99.999", "max");
    std::printf("  %-40s %8s %8s %8s %8s %8s %8s %10s\n",
                std::string(40, '-').c_str(), "--------", "--------", "--------",
                "--------", "--------", "--------", "----------");

    // -- fast_otel: span create+end --
    for (auto rate : rates) {
        // Skip rates that exceed what the SDK can sustain without falling behind badly
        if (rate > 10'000'000) continue;

        auto fast_tracer = std::make_unique<Tracer<kBenchConfig>>();
        g_fast_tracer = fast_tracer.get();

        run_constant_rate_bench(
            "fast_otel span create+end", rate,
            kWarmupOps, kMeasurementOps,
            [] {},
            fast_span_create_end);
    }

    std::printf("\n");

    // -- Official otel-cpp: span create+end --
    for (auto rate : rates) {
        // Official SDK is much slower; skip unrealistic rates
        if (rate > 2'000'000) continue;

        run_constant_rate_bench(
            "otel-cpp span create+end", rate,
            kWarmupOps, kMeasurementOps,
            setup_otel,
            otel_span_create_end);
    }

    std::printf("\n");

    // -- fast_otel: span with 4 attributes --
    for (auto rate : rates) {
        if (rate > 10'000'000) continue;

        auto fast_tracer = std::make_unique<Tracer<kBenchConfig>>();
        g_fast_tracer = fast_tracer.get();

        run_constant_rate_bench(
            "fast_otel span+4attrs", rate,
            kWarmupOps, kMeasurementOps,
            [] {},
            fast_span_with_attrs);
    }

    std::printf("\n");

    // -- Official otel-cpp: span with 4 attributes --
    for (auto rate : rates) {
        if (rate > 2'000'000) continue;

        run_constant_rate_bench(
            "otel-cpp span+4attrs", rate,
            kWarmupOps, kMeasurementOps,
            setup_otel,
            otel_span_with_attrs);
    }

    std::printf("\n(All latencies in nanoseconds)\n");

    return 0;
}
