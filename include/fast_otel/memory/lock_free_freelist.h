#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace fast_otel {

/// ABA-safe lock-free freelist using tagged indices.
///
/// Uses a packed 64-bit head (index:32 | generation:32) for CAS,
/// avoiding the need for 128-bit double-width CAS.
class LockFreeFreelist {
public:
    static constexpr uint32_t kNull = UINT32_MAX;

    explicit LockFreeFreelist(uint32_t capacity)
        : next_(capacity) {
        for (uint32_t i = 0; i + 1 < capacity; ++i) {
            next_[i].store(i + 1, std::memory_order_relaxed);
        }
        next_[capacity - 1].store(kNull, std::memory_order_relaxed);
        head_.store(pack(0, 0), std::memory_order_release);
    }

    LockFreeFreelist(const LockFreeFreelist&) = delete;
    LockFreeFreelist& operator=(const LockFreeFreelist&) = delete;

    [[nodiscard]] std::optional<uint32_t> pop() noexcept {
        auto old_head = head_.load(std::memory_order_acquire);

        while (true) {
            auto idx = index_of(old_head);
            if (idx == kNull) {
                return std::nullopt;
            }

            auto next = next_[idx].load(std::memory_order_relaxed);
            auto new_head = pack(next, generation_of(old_head) + 1);

            if (head_.compare_exchange_weak(
                    old_head, new_head,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                return idx;
            }
        }
    }

    void push(uint32_t idx) noexcept {
        auto old_head = head_.load(std::memory_order_acquire);

        while (true) {
            next_[idx].store(index_of(old_head), std::memory_order_relaxed);
            auto new_head = pack(idx, generation_of(old_head) + 1);

            if (head_.compare_exchange_weak(
                    old_head, new_head,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                return;
            }
        }
    }

    [[nodiscard]] bool empty() const noexcept {
        return index_of(head_.load(std::memory_order_relaxed)) == kNull;
    }

private:
    [[nodiscard]] static constexpr uint64_t pack(
        uint32_t index, uint32_t gen) noexcept {
        return (static_cast<uint64_t>(gen) << 32) | index;
    }

    [[nodiscard]] static constexpr uint32_t index_of(uint64_t packed) noexcept {
        return static_cast<uint32_t>(packed & 0xFFFF'FFFF);
    }

    [[nodiscard]] static constexpr uint32_t generation_of(uint64_t packed) noexcept {
        return static_cast<uint32_t>(packed >> 32);
    }

    std::atomic<uint64_t> head_;
    std::vector<std::atomic<uint32_t>> next_;
};

} // namespace fast_otel
