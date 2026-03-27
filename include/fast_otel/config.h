#pragma once

#include <cstddef>
#include <cstdint>

namespace fast_otel {

/// Compile-time configuration for the tracer.
struct TracerConfig {
    std::size_t pool_size = 65536;
    std::size_t ring_buffer_size = 131072;
    std::size_t max_attributes = 16;
    std::size_t max_name_len = 64;
    std::size_t max_attr_key_len = 32;
    std::size_t max_attr_string_val_len = 64;
};

/// Validate a TracerConfig at compile time.
consteval bool validate_config(TracerConfig cfg) {
    auto is_power_of_2 = [](std::size_t n) { return n > 0 && (n & (n - 1)) == 0; };

    if (!is_power_of_2(cfg.pool_size)) return false;
    if (!is_power_of_2(cfg.ring_buffer_size)) return false;
    if (cfg.pool_size > UINT32_MAX) return false;
    if (cfg.max_attributes == 0 || cfg.max_attributes > 256) return false;
    if (cfg.max_name_len == 0) return false;
    if (cfg.max_attr_key_len == 0) return false;
    if (cfg.max_attr_string_val_len == 0) return false;
    return true;
}

inline constexpr TracerConfig kDefaultConfig{};
static_assert(validate_config(kDefaultConfig));

} // namespace fast_otel
