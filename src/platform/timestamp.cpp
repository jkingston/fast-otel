#include "fast_otel/platform/timestamp.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <thread>

#if defined(__aarch64__) && defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace fast_otel {

namespace {

[[nodiscard]] uint64_t wall_clock_ns() {
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1'000'000'000ULL +
           static_cast<uint64_t>(ts.tv_nsec);
}

#if defined(__aarch64__)
[[nodiscard]] uint64_t get_timer_frequency() {
#if defined(__APPLE__)
    {
        uint64_t freq = 0;
        size_t size = sizeof(freq);
        if (sysctlbyname("hw.tbfrequency", &freq, &size, nullptr, 0) == 0 && freq > 0) {
            return freq;
        }
    }
#endif
    uint64_t freq = 0;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    return freq;
}
#endif

} // anonymous namespace

TscCalibration calibrate_tsc() {
    TscCalibration cal;

#if defined(__aarch64__)
    cal.tsc_frequency_hz = get_timer_frequency();
    asm volatile("isb" ::: "memory");
    cal.reference_tsc = read_tsc();
    cal.reference_wall_ns = wall_clock_ns();
    cal.ns_per_tick = 1'000'000'000.0 / static_cast<double>(cal.tsc_frequency_hz);
    return cal;
#else
    constexpr int kSamples = 5;
    constexpr auto kInterval = std::chrono::milliseconds(10);

    rdtscp_serialized();
    wall_clock_ns();

    std::array<double, kSamples> frequencies{};
    uint64_t mid_ref_tsc = 0;
    uint64_t mid_ref_wall = 0;

    for (int i = 0; i < kSamples; ++i) {
        auto tsc_start = rdtscp_serialized();
        auto wall_start = wall_clock_ns();

        std::this_thread::sleep_for(kInterval);

        auto tsc_end = rdtscp_serialized();
        auto wall_end = wall_clock_ns();

        auto wall_delta_s =
            static_cast<double>(wall_end - wall_start) / 1'000'000'000.0;
        frequencies[i] =
            static_cast<double>(tsc_end - tsc_start) / wall_delta_s;

        if (i == kSamples / 2) {
            mid_ref_tsc = tsc_start;
            mid_ref_wall = wall_start;
        }
    }

    std::ranges::sort(frequencies);
    auto median_freq = frequencies[kSamples / 2];

    cal.tsc_frequency_hz = static_cast<uint64_t>(median_freq);
    cal.reference_tsc = mid_ref_tsc;
    cal.reference_wall_ns = mid_ref_wall;
    cal.ns_per_tick = 1'000'000'000.0 / median_freq;

    return cal;
#endif
}

} // namespace fast_otel
