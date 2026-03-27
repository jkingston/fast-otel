#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/span_data.h"
#include "fast_otel/memory/lock_free_freelist.h"

#include <memory>
#include <new>

namespace fast_otel {

/// Pre-allocated pool of SpanData objects.
/// Allocates all memory upfront. Hot-path acquire/release is
/// lock-free and zero-allocation.
template <TracerConfig Config = kDefaultConfig>
    requires (validate_config(Config))
class SpanPool {
public:
    using Span = SpanData<Config>;

    SpanPool()
        : freelist_(static_cast<uint32_t>(Config.pool_size))
        , storage_(allocate(), Deleter{}) {
        for (uint32_t i = 0; i < Config.pool_size; ++i) {
            storage_[i].pool_index = i;
        }
    }

    SpanPool(const SpanPool&) = delete;
    SpanPool& operator=(const SpanPool&) = delete;

    [[nodiscard]] Span* acquire() noexcept {
        auto idx = freelist_.pop();
        if (!idx) {
            return nullptr;
        }
        auto* span = &storage_[*idx];
        span->reset();
        span->pool_index = *idx;
        return span;
    }

    void release(Span* span) noexcept {
        freelist_.push(span->pool_index);
    }

    void release(uint32_t index) noexcept {
        freelist_.push(index);
    }

    [[nodiscard]] Span* get(uint32_t index) noexcept {
        return &storage_[index];
    }

    [[nodiscard]] const Span* get(uint32_t index) const noexcept {
        return &storage_[index];
    }

private:
    static Span* allocate() {
        return static_cast<Span*>(
            ::operator new(sizeof(Span) * Config.pool_size,
                           std::align_val_t{alignof(Span)}));
    }

    struct Deleter {
        void operator()(Span* ptr) const noexcept {
            ::operator delete(ptr, std::align_val_t{alignof(Span)});
        }
    };

    LockFreeFreelist freelist_;
    std::unique_ptr<Span[], Deleter> storage_;
};

} // namespace fast_otel
