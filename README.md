# fast_otel — OpenTelemetry SDK for C++

A performance-optimized, OTel-compatible C++20 tracing SDK designed for latency-sensitive workloads. Zero heap allocations on the hot path.

## Architecture

- **Pre-allocated span pool** with lock-free freelist (no malloc on hot path)
- **SPSC ring buffer** between hot-path thread and exporter thread
- **Hardware timestamp counter** (RDTSC on x86, CNTVCT_EL0 on ARM) instead of syscalls
- **Fixed-size inline attributes** (no std::string, no std::map)
- **Compile-time configuration** via C++20 NTTP (non-type template parameters)
- **OTLP/gRPC export** via protobuf serialization to any OpenTelemetry collector

## Benchmark Results

Measured on Apple M3 Max, Bazel `--config=opt` (`-O3 -march=native -flto`).

### Latency Distribution: fast_otel vs opentelemetry-cpp

Methodology: constant-rate injection (open-loop), [HdrHistogram](https://github.com/HdrHistogram/HdrHistogram_c) with coordinated omission correction, separate warmup phase. Inspired by [Aeron's benchmark methodology](https://github.com/real-logic/benchmarks) and [Gil Tene's "How NOT to Measure Latency"](https://www.infoq.com/presentations/latency-response-time/).

#### Span Create + End (all latencies in nanoseconds)

| Benchmark | Rate | p50 | p90 | p99 | p99.9 | p99.99 | max |
|---|---|---|---|---|---|---|---|
| **fast_otel** | 100K/s | 83 | 84 | 1,916 | 14,799 | 342,527 | 693,247 |
| **fast_otel** | 500K/s | 83 | 84 | 3,125 | 15,007 | 278,271 | 378,111 |
| **fast_otel** | 1M/s | 83 | 84 | 1,333 | 13,583 | 32,223 | 45,727 |
| **fast_otel** | 5M/s | 58 | 75 | 2,235 | 12,463 | 32,255 | 38,943 |
| otel-cpp | 100K/s | 250 | 334 | 1,167 | 18,719 | 320,255 | 550,399 |
| otel-cpp | 500K/s | 250 | 333 | 2,251 | 18,095 | 138,239 | 216,191 |
| otel-cpp | 1M/s | 250 | 333 | 750 | 15,583 | 50,239 | 71,231 |

#### Span + 4 Attributes + End (all latencies in nanoseconds)

| Benchmark | Rate | p50 | p90 | p99 | p99.9 | p99.99 | max |
|---|---|---|---|---|---|---|---|
| **fast_otel** | 100K/s | 83 | 84 | 1,416 | 10,215 | 28,335 | 92,799 |
| **fast_otel** | 500K/s | 83 | 84 | 1,541 | 10,671 | 18,847 | 30,799 |
| **fast_otel** | 1M/s | 83 | 84 | 1,625 | 11,335 | 25,263 | 46,655 |
| **fast_otel** | 5M/s | 59 | 75 | 2,383 | 11,823 | 20,831 | 26,639 |
| otel-cpp | 100K/s | 459 | 584 | 1,833 | 31,471 | 461,823 | 692,223 |
| otel-cpp | 500K/s | 459 | 584 | 3,209 | 19,007 | 422,655 | 522,751 |
| otel-cpp | 1M/s | 458 | 583 | 2,000 | 14,671 | 177,791 | 228,735 |

**Key observations:**
- fast_otel p50 is **3x faster** for basic spans, **5.5x faster** with attributes
- fast_otel sustains **5M spans/sec** where otel-cpp cannot keep up beyond ~1M/s
- Tail latency (p99.99+) is better for fast_otel under load due to zero allocations

### Microbenchmarks (Google Benchmark, closed-loop)

| Benchmark | fast_otel | otel-cpp | Speedup |
|---|---|---|---|
| Span create + end | **30.5 ns** | 234 ns | **7.7x** |
| Span + 4 attrs + end | **33.7 ns** | 482 ns | **14.3x** |

### Timestamp

| Method | Latency |
|---|---|
| CNTVCT_EL0 (ARM TSC) | **0.27 ns** |
| TSC + convert to epoch ns | **0.31 ns** |
| clock_gettime(MONOTONIC) | **15.9 ns** |
| std::chrono::steady_clock | **14.5 ns** |

### No Premature Optimization

These numbers are achieved with **clean, readable C++20 code** — no `force_inline`, no `[[likely]]`/`[[unlikely]]`, no manual cache-line padding. Performance comes from the architecture: pre-allocated pool, lock-free data structures, hardware timestamps.

## Build

Requires [Bazelisk](https://github.com/bazelbuild/bazelisk) (or Bazel 8.4.2+) and a C++20 compiler.

```bash
# Build everything
bazelisk build //...

# Run tests
bazelisk test //tests/...

# Run benchmarks (optimized)
bazelisk run --config=opt //bench:bench_span_lifecycle
bazelisk run --config=opt //bench:bench_timestamp
bazelisk run --config=opt //bench:bench_throughput
bazelisk run --config=opt //bench:bench_ring_buffer

# Run head-to-head comparison (HdrHistogram, CO-corrected)
bazelisk run --config=opt //bench:bench_otel_comparison

# Run examples
bazelisk run //examples:basic_usage
bazelisk run //examples:simulated_hot_loop
```

## Quick Start

```cpp
#include "fast_otel/core/tracer.h"
#include "fast_otel/export/exporter_thread.h"
#include "fast_otel/export/otlp_grpc_exporter.h"

using namespace fast_otel;

int main() {
    Tracer tracer;

    // Export to an OTLP collector via gRPC
    OtlpGrpcExporter otlp({.endpoint = "localhost:4317"});
    ExporterThread exporter(tracer, otlp.as_callback());
    exporter.start();

    // Hot path — ~30ns per span, zero allocations
    {
        auto span = tracer.start_span("process_order");
        span.set_attribute("symbol", std::string_view("AAPL"));
        span.set_attribute("qty", int64_t{500});
        span.set_attribute("price", 187.32);
        // span ends automatically via RAII
    }

    exporter.stop();
}
```

## Custom Configuration

```cpp
constexpr TracerConfig config{
    .pool_size = 8192,           // max concurrent spans
    .ring_buffer_size = 16384,   // export queue capacity
    .max_attributes = 8,         // attributes per span
    .max_name_len = 32,          // span name length
};
static_assert(validate_config(config));

Tracer<config> tracer;
```

## Project Structure

```
include/fast_otel/
  config.h              Compile-time configuration (concepts, consteval validation)
  fast_otel.h            Umbrella header
  platform/
    cache_line.h        Cache-line size constant
    timestamp.h         RDTSC/CNTVCT_EL0 + calibration
  memory/
    lock_free_freelist.h  ABA-safe lock-free freelist
    span_pool.h           Pre-allocated span object pool
  core/
    attribute.h         Fixed-size inline attributes
    span_data.h         Cache-aligned span struct
    span_context.h      Trace/span ID, flags, enums
    span.h              Move-only span handle (RAII)
    tracer.h            Span factory
    id_generator.h      xorshift128+ PRNG
  export/
    spsc_ring_buffer.h      Lock-free SPSC queue
    exporter_thread.h       Background export thread
    otlp_grpc_exporter.h    OTLP/gRPC protobuf exporter
    otlp_serializer.h       OTLP JSON (debugging/logging)
bench/
  bench_otel_comparison.cpp   Head-to-head vs official SDK (HdrHistogram, CO-corrected)
  bench_span_lifecycle.cpp    Google Benchmark microbenchmarks
  bench_throughput.cpp        Sustained throughput with exporter
  bench_timestamp.cpp         TSC vs clock_gettime
  bench_ring_buffer.cpp       SPSC ring buffer throughput
```
