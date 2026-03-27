#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/attribute.h"
#include "fast_otel/core/span_context.h"
#include "fast_otel/platform/cache_line.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace fast_otel {

/// Fixed-size span data. No heap allocation, no virtual functions.
///
/// The Config parameter controls sizing (attribute count, name length, etc.)
/// and is validated at compile time via validate_config().
template <TracerConfig Config = kDefaultConfig>
    requires (validate_config(Config))
struct alignas(kCacheLineSize) SpanData {
    using Attribute = InlineAttribute<Config.max_attr_key_len,
                                       Config.max_attr_string_val_len>;

    // IDs + timestamps
    uint8_t trace_id[16]{};
    uint8_t span_id[8]{};
    uint8_t parent_span_id[8]{};
    uint64_t start_tsc{};
    uint64_t end_tsc{};
    uint64_t start_epoch_ns{};
    uint64_t end_epoch_ns{};

    // Name
    char name[Config.max_name_len]{};

    // Metadata
    SpanKind span_kind{};
    StatusCode status_code{};
    uint8_t attribute_count{};
    uint8_t dropped_attribute_count{};
    TraceFlags trace_flags{};
    uint8_t reserved[3]{};
    uint32_t pool_index{};

    uint32_t pad{};

    // Inline attributes
    Attribute attributes[Config.max_attributes]{};

    /// Reset for reuse. memset acts as a prefetch, pulling the entire
    /// span into L1 cache for subsequent writes.
    void reset() noexcept {
        std::memset(this, 0, sizeof(*this));
    }

    void set_name(std::string_view n) noexcept {
        auto len = std::min(n.size(), Config.max_name_len - 1);
        std::memcpy(name, n.data(), len);
        name[len] = '\0';
    }

    template <typename V>
    [[nodiscard]] bool add_attribute(std::string_view key, V value) noexcept {
        if (attribute_count >= Config.max_attributes) {
            ++dropped_attribute_count;
            return false;
        }
        attributes[attribute_count].set(key, value);
        ++attribute_count;
        return true;
    }
};

} // namespace fast_otel
