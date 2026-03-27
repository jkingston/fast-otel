#include "fast_otel/export/spsc_ring_buffer.h"

#include <benchmark/benchmark.h>

namespace {

using namespace fast_otel;

void BM_RingBufferPushPop(benchmark::State& state) {
    SpscRingBuffer rb(65536);
    uint32_t val = 0;

    for (auto _ : state) {
        [[maybe_unused]] auto pushed = rb.try_push(val++);
        auto popped = rb.try_pop();
        benchmark::DoNotOptimize(popped);
    }
}
BENCHMARK(BM_RingBufferPushPop);

void BM_RingBufferBatchDrain(benchmark::State& state) {
    SpscRingBuffer rb(65536);
    std::vector<uint32_t> batch(256);

    for (auto _ : state) {
        state.PauseTiming();
        for (uint32_t i = 0; i < 256; ++i) {
            [[maybe_unused]] auto ok = rb.try_push(i);
        }
        state.ResumeTiming();

        auto count = rb.drain(batch);
        benchmark::DoNotOptimize(count);
    }
}
BENCHMARK(BM_RingBufferBatchDrain);

} // namespace
