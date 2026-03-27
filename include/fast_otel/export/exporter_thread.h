#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/span_data.h"
#include "fast_otel/core/tracer.h"
#include "fast_otel/platform/timestamp.h"

#include <chrono>
#include <concepts>
#include <span>
#include <stop_token>
#include <thread>
#include <vector>

namespace fast_otel {

/// Concept for a callable that accepts a batch of spans.
template <typename F, TracerConfig Config>
concept SpanExportCallback =
    std::invocable<F, std::span<const SpanData<Config>>>;

/// Background thread that drains the SPSC ring buffer, converts TSC
/// timestamps to wall-clock, and invokes the export callback.
template <TracerConfig Config, SpanExportCallback<Config> Callback>
    requires (validate_config(Config))
class ExporterThread {
public:
    static constexpr std::size_t kBatchSize = 256;

    explicit ExporterThread(
        Tracer<Config>& tracer,
        Callback callback,
        std::chrono::milliseconds poll_interval = std::chrono::milliseconds(10))
        : tracer_(tracer)
        , callback_(std::move(callback))
        , poll_interval_(poll_interval) {}

    ~ExporterThread() { stop(); }

    ExporterThread(const ExporterThread&) = delete;
    ExporterThread& operator=(const ExporterThread&) = delete;

    void start() {
        thread_ = std::jthread([this](std::stop_token stoken) {
            run(stoken);
        });
    }

    void stop() {
        thread_.request_stop();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

private:
    void drain_and_export(std::vector<uint32_t>& index_batch,
                          std::vector<SpanData<Config>>& span_batch) {
        auto count = tracer_.ring_buffer().drain(
            std::span<uint32_t>(index_batch.data(), kBatchSize));

        if (count == 0) return;

        span_batch.clear();
        const auto& cal = tracer_.tsc_calibration();

        for (std::size_t i = 0; i < count; ++i) {
            auto* data = tracer_.pool().get(index_batch[i]);
            data->start_epoch_ns = tsc_to_epoch_ns(data->start_tsc, cal);
            data->end_epoch_ns = tsc_to_epoch_ns(data->end_tsc, cal);
            span_batch.push_back(*data);
            tracer_.pool().release(index_batch[i]);
        }

        callback_(span_batch);
    }

    void run(std::stop_token stoken) {
        std::vector<uint32_t> index_batch(kBatchSize);
        std::vector<SpanData<Config>> span_batch;
        span_batch.reserve(kBatchSize);

        while (!stoken.stop_requested()) {
            drain_and_export(index_batch, span_batch);
            if (span_batch.empty()) {
                std::this_thread::sleep_for(poll_interval_);
            }
        }

        // Final drain on shutdown
        drain_and_export(index_batch, span_batch);
    }

    Tracer<Config>& tracer_;
    Callback callback_;
    std::chrono::milliseconds poll_interval_;
    std::jthread thread_;
};

// Deduction guides
template <TracerConfig Config, typename Callback>
ExporterThread(Tracer<Config>&, Callback, std::chrono::milliseconds)
    -> ExporterThread<Config, Callback>;

template <TracerConfig Config, typename Callback>
ExporterThread(Tracer<Config>&, Callback)
    -> ExporterThread<Config, Callback>;

} // namespace fast_otel
