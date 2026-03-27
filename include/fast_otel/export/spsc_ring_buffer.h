#pragma once

#include "fast_otel/platform/cache_line.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fast_otel {

/// Single-producer, single-consumer lock-free ring buffer.
/// Stores uint32_t span pool indices. Power-of-2 capacity.
/// write_pos_ and read_pos_ are on separate cache lines to avoid false sharing.
class SpscRingBuffer {
public:
    explicit SpscRingBuffer(std::size_t capacity)
        : mask_(capacity - 1)
        , buffer_(capacity) {}

    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

    /// Push a span index. Returns false if full. Producer thread only.
    [[nodiscard]] bool try_push(uint32_t value) noexcept {
        auto write = write_pos_.load(std::memory_order_relaxed);
        auto read = read_pos_.load(std::memory_order_acquire);

        if (write - read >= mask_ + 1) {
            return false;
        }

        buffer_[write & mask_] = value;
        write_pos_.store(write + 1, std::memory_order_release);
        return true;
    }

    /// Pop a span index. Returns nullopt if empty. Consumer thread only.
    [[nodiscard]] std::optional<uint32_t> try_pop() noexcept {
        auto read = read_pos_.load(std::memory_order_relaxed);
        auto write = write_pos_.load(std::memory_order_acquire);

        if (read == write) {
            return std::nullopt;
        }

        auto value = buffer_[read & mask_];
        read_pos_.store(read + 1, std::memory_order_release);
        return value;
    }

    /// Drain up to output.size() items. Consumer thread only.
    std::size_t drain(std::span<uint32_t> output) noexcept {
        auto read = read_pos_.load(std::memory_order_relaxed);
        auto write = write_pos_.load(std::memory_order_acquire);

        auto available = static_cast<std::size_t>(write - read);
        auto count = std::min(available, output.size());

        for (std::size_t i = 0; i < count; ++i) {
            output[i] = buffer_[(read + i) & mask_];
        }

        read_pos_.store(read + count, std::memory_order_release);
        return count;
    }

    [[nodiscard]] std::size_t size_approx() const noexcept {
        auto write = write_pos_.load(std::memory_order_relaxed);
        auto read = read_pos_.load(std::memory_order_relaxed);
        return static_cast<std::size_t>(write - read);
    }

    [[nodiscard]] bool empty() const noexcept {
        return size_approx() == 0;
    }

private:
    std::size_t mask_;
    std::vector<uint32_t> buffer_;
    alignas(kCacheLineSize) std::atomic<uint64_t> write_pos_{0};
    alignas(kCacheLineSize) std::atomic<uint64_t> read_pos_{0};
};

} // namespace fast_otel
