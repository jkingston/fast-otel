#pragma once

#include <cstdint>
#include <cstring>
#include <random>
#include <span>

namespace fast_otel {

/// Fast non-cryptographic ID generator using xorshift128+.
/// NOT thread-safe — each Tracer instance owns its own generator.
class IdGenerator {
public:
    IdGenerator() {
        std::random_device rd;
        state_[0] = (static_cast<uint64_t>(rd()) << 32) | rd();
        state_[1] = (static_cast<uint64_t>(rd()) << 32) | rd();
        if (state_[0] == 0 && state_[1] == 0) {
            state_[0] = 1;
        }
    }

    void generate_trace_id(std::span<uint8_t, 16> out) noexcept {
        auto a = next();
        auto b = next();
        std::memcpy(out.data(), &a, 8);
        std::memcpy(out.data() + 8, &b, 8);
    }

    void generate_span_id(std::span<uint8_t, 8> out) noexcept {
        auto v = next();
        std::memcpy(out.data(), &v, 8);
    }

private:
    [[nodiscard]] uint64_t next() noexcept {
        auto s1 = state_[0];
        auto s0 = state_[1];
        auto result = s0 + s1;
        state_[0] = s0;
        s1 ^= s1 << 23;
        state_[1] = s1 ^ s0 ^ (s1 >> 17) ^ (s0 >> 26);
        return result;
    }

    uint64_t state_[2];
};

} // namespace fast_otel
