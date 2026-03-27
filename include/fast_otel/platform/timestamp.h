#pragma once

#include <cstdint>

namespace fast_otel {

/// TSC calibration data — computed once at startup, read on every span.
struct TscCalibration {
    uint64_t tsc_frequency_hz{};
    uint64_t reference_tsc{};
    uint64_t reference_wall_ns{};
    double ns_per_tick{};
};

/// Read the hardware timestamp counter.
[[nodiscard]] inline uint64_t read_tsc() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    uint32_t lo, hi;
    asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32) | lo;
#elif defined(__aarch64__)
    uint64_t val;
    asm volatile("mrs %0, cntvct_el0" : "=r"(val));
    return val;
#else
    #error "Unsupported architecture"
#endif
}

/// Serializing timestamp read — calibration only.
[[nodiscard]] inline uint64_t rdtscp_serialized() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    uint32_t lo, hi, aux;
    asm volatile("rdtscp" : "=a"(lo), "=d"(hi), "=c"(aux));
    asm volatile("lfence" ::: "memory");
    return (static_cast<uint64_t>(hi) << 32) | lo;
#elif defined(__aarch64__)
    asm volatile("isb" ::: "memory");
    uint64_t val;
    asm volatile("mrs %0, cntvct_el0" : "=r"(val));
    asm volatile("isb" ::: "memory");
    return val;
#else
    #error "Unsupported architecture"
#endif
}

/// Convert raw TSC value to UNIX epoch nanoseconds.
/// Safe for TSC values both before and after the calibration reference.
[[nodiscard]] inline uint64_t tsc_to_epoch_ns(
    uint64_t tsc, const TscCalibration& cal) noexcept {
    auto delta_ns = static_cast<double>(
        static_cast<int64_t>(tsc - cal.reference_tsc)) * cal.ns_per_tick;
    if (delta_ns < -static_cast<double>(cal.reference_wall_ns)) {
        return 0; // Clamp to epoch start rather than underflow
    }
    return static_cast<uint64_t>(
        static_cast<double>(cal.reference_wall_ns) + delta_ns);
}

/// Calibrate the TSC. Call once at startup (performs syscalls).
[[nodiscard]] TscCalibration calibrate_tsc();

} // namespace fast_otel
