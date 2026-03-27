#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/span_data.h"

#include <chrono>
#include <memory>
#include <span>
#include <string>

namespace fast_otel {

/// Configuration for the OTLP/gRPC exporter.
struct OtlpExporterOptions {
    std::string endpoint = "localhost:4317";
    std::string service_name = "unknown_service";
    bool use_tls = false;
    std::chrono::seconds timeout{10};
};

/// OTLP/gRPC span exporter.
///
/// Converts SpanData batches to protobuf ExportTraceServiceRequest messages
/// and sends them to an OTLP collector via gRPC. Runs on the exporter thread
/// (off hot path) — freely allocates and performs I/O.
///
/// Usage with ExporterThread:
///   OtlpGrpcExporter exporter({.endpoint = "localhost:4317"});
///   ExporterThread export_thread(tracer, exporter.as_callback());
class OtlpGrpcExporter {
public:
    explicit OtlpGrpcExporter(OtlpExporterOptions options = {});
    ~OtlpGrpcExporter();

    OtlpGrpcExporter(const OtlpGrpcExporter&) = delete;
    OtlpGrpcExporter& operator=(const OtlpGrpcExporter&) = delete;
    OtlpGrpcExporter(OtlpGrpcExporter&&) noexcept;
    OtlpGrpcExporter& operator=(OtlpGrpcExporter&&) noexcept;

    /// Export a batch of spans. Returns true on success.
    template <TracerConfig Config = kDefaultConfig>
    bool export_spans(std::span<const SpanData<Config>> spans);

    /// Returns a callback suitable for use with ExporterThread.
    template <TracerConfig Config = kDefaultConfig>
    auto as_callback() {
        return [this](std::span<const SpanData<Config>> spans) {
            export_spans(spans);
        };
    }

    /// Shut down the gRPC channel gracefully.
    void shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fast_otel
