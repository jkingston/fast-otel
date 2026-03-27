#include "fast_otel/core/tracer.h"
#include "fast_otel/export/exporter_thread.h"
#include "fast_otel/export/otlp_serializer.h"

#include <cstdio>

int main() {
    using namespace fast_otel;

    Tracer tracer;
    OtlpSerializer serializer;

    ExporterThread exporter(
        tracer,
        [&](std::span<const SpanData<>> spans) {
            auto json = serializer.serialize(spans);
            std::printf("Exported %zu spans:\n%s\n\n",
                        spans.size(), json.c_str());
        });

    exporter.start();

    // Create a root span
    {
        auto span = tracer.start_span("process_order");
        span.set_attribute("symbol", std::string_view("AAPL"));
        span.set_attribute("qty", int64_t{500});
        span.set_attribute("price", 187.32);
        span.set_status(StatusCode::kOk);
        // span.end() called automatically by destructor
    }

    // Create a parent + child span
    {
        auto parent = tracer.start_span("handle_request");

        auto child = tracer.start_span("validate_order", parent.context());
        child.set_attribute("valid", true);
        child.end();

        parent.set_status(StatusCode::kOk);
    }

    // Give exporter thread time to drain
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    exporter.stop();

    return 0;
}
