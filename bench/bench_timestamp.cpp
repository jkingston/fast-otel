#include "fast_otel/platform/timestamp.h"

#include <benchmark/benchmark.h>

#include <chrono>
#include <ctime>

namespace {

using namespace fast_otel;

void BM_ReadTsc(benchmark::State& state) {
    for (auto _ : state) {
        auto tsc = read_tsc();
        benchmark::DoNotOptimize(tsc);
    }
}
BENCHMARK(BM_ReadTsc);

void BM_ClockGettime(benchmark::State& state) {
    for (auto _ : state) {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        benchmark::DoNotOptimize(ts);
    }
}
BENCHMARK(BM_ClockGettime);

void BM_ChronoClock(benchmark::State& state) {
    for (auto _ : state) {
        auto now = std::chrono::steady_clock::now();
        benchmark::DoNotOptimize(now);
    }
}
BENCHMARK(BM_ChronoClock);

void BM_TscToEpochNs(benchmark::State& state) {
    auto cal = calibrate_tsc();
    for (auto _ : state) {
        auto tsc = read_tsc();
        auto ns = tsc_to_epoch_ns(tsc, cal);
        benchmark::DoNotOptimize(ns);
    }
}
BENCHMARK(BM_TscToEpochNs);

} // namespace
