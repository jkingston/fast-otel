#pragma once

#include <array>
#include <cstdint>
#include <cstring>

namespace fast_otel {

enum class TraceFlags : uint8_t {
    kNone = 0x00,
    kSampled = 0x01,
};

struct SpanContext {
    std::array<uint8_t, 16> trace_id{};
    std::array<uint8_t, 8> span_id{};
    TraceFlags trace_flags = TraceFlags::kSampled;

    [[nodiscard]] bool is_valid() const noexcept {
        uint64_t lo{}, hi{}, sid{};
        std::memcpy(&lo, trace_id.data(), 8);
        std::memcpy(&hi, trace_id.data() + 8, 8);
        std::memcpy(&sid, span_id.data(), 8);
        return (lo | hi) != 0 && sid != 0;
    }

    [[nodiscard]] bool is_sampled() const noexcept {
        return (static_cast<uint8_t>(trace_flags) &
                static_cast<uint8_t>(TraceFlags::kSampled)) != 0;
    }

    auto operator<=>(const SpanContext&) const = default;
};

enum class SpanKind : uint8_t {
    kInternal = 0,
    kServer = 1,
    kClient = 2,
    kProducer = 3,
    kConsumer = 4,
};

enum class StatusCode : uint8_t {
    kUnset = 0,
    kOk = 1,
    kError = 2,
};

} // namespace fast_otel
