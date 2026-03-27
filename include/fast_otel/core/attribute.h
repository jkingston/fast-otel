#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace fast_otel {

enum class AttributeType : uint8_t {
    kNone = 0,
    kInt64,
    kDouble,
    kBool,
    kString,
};

/// Concept for types that can be stored as attribute values.
template <typename T>
concept AttributeValue =
    std::same_as<T, int64_t> || std::same_as<T, double> ||
    std::same_as<T, bool> || std::same_as<T, std::string_view>;

/// Fixed-size inline attribute — no heap allocation.
template <std::size_t MaxKeyLen = 32, std::size_t MaxStringValLen = 64>
struct InlineAttribute {
    char key[MaxKeyLen]{};
    AttributeType type = AttributeType::kNone;
    uint8_t key_len = 0;
    uint8_t val_len = 0;
    uint8_t pad = 0;

    union ValueUnion {
        int64_t int_val;
        double double_val;
        bool bool_val;
        char string_val[MaxStringValLen];

        constexpr ValueUnion() : int_val(0) {}
    } value;

    void set(std::string_view k, int64_t v) noexcept {
        set_key(k);
        type = AttributeType::kInt64;
        value.int_val = v;
    }

    void set(std::string_view k, double v) noexcept {
        set_key(k);
        type = AttributeType::kDouble;
        value.double_val = v;
    }

    void set(std::string_view k, bool v) noexcept {
        set_key(k);
        type = AttributeType::kBool;
        value.bool_val = v;
    }

    void set(std::string_view k, std::string_view v) noexcept {
        set_key(k);
        type = AttributeType::kString;
        auto len = std::min(v.size(), MaxStringValLen - 1);
        std::memcpy(value.string_val, v.data(), len);
        value.string_val[len] = '\0';
        val_len = static_cast<uint8_t>(len);
    }

    void clear() noexcept {
        type = AttributeType::kNone;
        key_len = 0;
        val_len = 0;
    }

private:
    void set_key(std::string_view k) noexcept {
        auto len = std::min(k.size(), MaxKeyLen - 1);
        std::memcpy(key, k.data(), len);
        key[len] = '\0';
        key_len = static_cast<uint8_t>(len);
    }
};

} // namespace fast_otel
