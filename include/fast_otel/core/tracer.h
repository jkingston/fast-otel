#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/id_generator.h"
#include "fast_otel/core/span.h"
#include "fast_otel/core/span_data.h"
#include "fast_otel/export/spsc_ring_buffer.h"
#include "fast_otel/memory/span_pool.h"
#include "fast_otel/platform/timestamp.h"

#include <string_view>

namespace fast_otel {

/// Span factory. Owns the span pool, ring buffer, and TSC calibration.
/// One Tracer per thread (not thread-safe — avoids all synchronization
/// on the span creation path).
template <TracerConfig Config = kDefaultConfig>
    requires (validate_config(Config))
class Tracer {
public:
    Tracer()
        : pool_()
        , ring_(Config.ring_buffer_size)
        , tsc_cal_(calibrate_tsc()) {}

    /// Create a new root span.
    [[nodiscard]] Span<Config> start_span(std::string_view name) noexcept {
        auto* data = pool_.acquire();
        if (!data) {
            return {}; // Pool exhausted — return no-op span
        }

        id_gen_.generate_trace_id(std::span<uint8_t, 16>(data->trace_id));
        id_gen_.generate_span_id(std::span<uint8_t, 8>(data->span_id));
        data->set_name(name);
        data->start_tsc = read_tsc();
        data->trace_flags = TraceFlags::kSampled;

        return Span<Config>(data, this);
    }

    /// Create a child span with a parent context.
    [[nodiscard]] Span<Config> start_span(
        std::string_view name, const SpanContext& parent) noexcept {
        auto* data = pool_.acquire();
        if (!data) {
            return {};
        }

        std::copy(parent.trace_id.begin(), parent.trace_id.end(), data->trace_id);
        std::copy(parent.span_id.begin(), parent.span_id.end(),
                  data->parent_span_id);
        id_gen_.generate_span_id(std::span<uint8_t, 8>(data->span_id));
        data->set_name(name);
        data->start_tsc = read_tsc();
        data->trace_flags = parent.trace_flags;

        return Span<Config>(data, this);
    }

    /// Access the ring buffer (for the exporter thread to drain).
    [[nodiscard]] SpscRingBuffer& ring_buffer() noexcept { return ring_; }
    [[nodiscard]] const SpscRingBuffer& ring_buffer() const noexcept { return ring_; }

    /// Access the pool (for the exporter to read span data by index).
    [[nodiscard]] SpanPool<Config>& pool() noexcept { return pool_; }

    /// Access TSC calibration (for the exporter to convert timestamps).
    [[nodiscard]] const TscCalibration& tsc_calibration() const noexcept {
        return tsc_cal_;
    }

private:
    friend class Span<Config>;

    /// Called by Span::end() — stamps end TSC, enqueues for export.
    /// If the ring buffer is full, the span is dropped (DropNewest policy).
    /// We never pop from the ring buffer here — that would violate the
    /// SPSC contract (only the consumer thread may pop).
    void finish_span(SpanData<Config>* data) noexcept {
        data->end_tsc = read_tsc();

        if (!ring_.try_push(data->pool_index)) {
            pool_.release(data); // Ring full — drop this span
        }
    }

    SpanPool<Config> pool_;
    SpscRingBuffer ring_;
    TscCalibration tsc_cal_;
    IdGenerator id_gen_;
};

// Span::end() implementation — needs full Tracer definition.
template <TracerConfig Config>
    requires (validate_config(Config))
void Span<Config>::end() noexcept {
    if (data_) {
        tracer_->finish_span(data_);
        data_ = nullptr;
    }
}

} // namespace fast_otel
