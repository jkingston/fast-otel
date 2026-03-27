#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/span_context.h"
#include "fast_otel/core/span_data.h"

#include <string_view>
#include <utility>

namespace fast_otel {

// Forward declaration — Tracer is the factory that creates spans.
template <TracerConfig Config>
    requires (validate_config(Config))
class Tracer;

/// Lightweight, move-only span handle.
/// Does NOT own the span data — the pool owns it.
/// Calls end() automatically on destruction if not already ended.
template <TracerConfig Config = kDefaultConfig>
    requires (validate_config(Config))
class Span {
public:
    Span() = default;

    ~Span() {
        if (data_) {
            end();
        }
    }

    // Move-only
    Span(Span&& other) noexcept
        : data_(std::exchange(other.data_, nullptr))
        , tracer_(std::exchange(other.tracer_, nullptr)) {}

    Span& operator=(Span&& other) noexcept {
        if (this != &other) {
            if (data_) {
                end();
            }
            data_ = std::exchange(other.data_, nullptr);
            tracer_ = std::exchange(other.tracer_, nullptr);
        }
        return *this;
    }

    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;

    /// Set an attribute on this span.
    template <typename V>
    void set_attribute(std::string_view key, V value) noexcept {
        if (data_) {
            data_->add_attribute(key, value);
        }
    }

    void set_status(StatusCode code) noexcept {
        if (data_) {
            data_->status_code = code;
        }
    }

    /// End the span (stamp end TSC, enqueue for export).
    void end() noexcept;

    [[nodiscard]] bool is_recording() const noexcept {
        return data_ != nullptr;
    }

    [[nodiscard]] SpanContext context() const noexcept {
        if (!data_) {
            return {};
        }
        SpanContext ctx;
        std::copy_n(data_->trace_id, 16, ctx.trace_id.begin());
        std::copy_n(data_->span_id, 8, ctx.span_id.begin());
        ctx.trace_flags = data_->trace_flags;
        return ctx;
    }

private:
    friend class Tracer<Config>;

    Span(SpanData<Config>* data, Tracer<Config>* tracer) noexcept
        : data_(data), tracer_(tracer) {}

    SpanData<Config>* data_ = nullptr;
    Tracer<Config>* tracer_ = nullptr;
};

} // namespace fast_otel
