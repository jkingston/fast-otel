#pragma once

#include "fast_otel/config.h"
#include "fast_otel/core/span_data.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fast_otel {

/// Converts SpanData to OTLP-shaped JSON. Useful for debugging and logging.
/// For production export, use OtlpGrpcExporter which sends proper protobuf
/// over gRPC to an OTLP collector.
///
/// This serializer runs on the exporter thread (off hot path) and can
/// freely allocate.
template <TracerConfig Config = kDefaultConfig>
class OtlpSerializer {
public:
    /// Serialize a batch of spans to OTLP JSON.
    [[nodiscard]] std::string serialize(
        std::span<const SpanData<Config>> spans) const {
        std::string json = R"({"resourceSpans":[{"scopeSpans":[{"spans":[)";

        for (std::size_t i = 0; i < spans.size(); ++i) {
            if (i > 0) json += ',';
            serialize_span(spans[i], json);
        }

        json += "]}]}]}";
        return json;
    }

private:
    void serialize_span(const SpanData<Config>& span, std::string& out) const {
        out += R"({"traceId":")";
        append_hex(out, span.trace_id, 16);
        out += R"(","spanId":")";
        append_hex(out, span.span_id, 8);
        out += R"(","parentSpanId":")";
        append_hex(out, span.parent_span_id, 8);
        out += R"(","name":")";
        out += span.name;
        out += R"(","kind":)";
        out += std::to_string(static_cast<int>(span.span_kind) + 1);
        out += R"(,"startTimeUnixNano":")";
        out += std::to_string(span.start_epoch_ns);
        out += R"(","endTimeUnixNano":")";
        out += std::to_string(span.end_epoch_ns);
        out += '"';

        if (span.attribute_count > 0) {
            out += R"(,"attributes":[)";
            for (uint8_t j = 0; j < span.attribute_count; ++j) {
                if (j > 0) out += ',';
                serialize_attribute(span.attributes[j], out);
            }
            out += ']';
        }

        out += R"(,"status":{"code":)";
        out += std::to_string(static_cast<int>(span.status_code));
        out += "}}";
    }

    void serialize_attribute(
        const InlineAttribute<Config.max_attr_key_len,
                              Config.max_attr_string_val_len>& attr,
        std::string& out) const {
        out += R"({"key":")";
        out.append(attr.key, attr.key_len);
        out += R"(","value":{)";

        switch (attr.type) {
            case AttributeType::kInt64:
                out += R"("intValue":")";
                out += std::to_string(attr.value.int_val);
                out += '"';
                break;
            case AttributeType::kDouble:
                out += R"("doubleValue":)";
                out += std::to_string(attr.value.double_val);
                break;
            case AttributeType::kBool:
                out += R"("boolValue":)";
                out += attr.value.bool_val ? "true" : "false";
                break;
            case AttributeType::kString:
                out += R"("stringValue":")";
                out.append(attr.value.string_val, attr.val_len);
                out += '"';
                break;
            case AttributeType::kNone:
                break;
        }

        out += "}}";
    }

    static void append_hex(std::string& out, const uint8_t* data, std::size_t len) {
        static constexpr char kHex[] = "0123456789abcdef";
        for (std::size_t i = 0; i < len; ++i) {
            out += kHex[data[i] >> 4];
            out += kHex[data[i] & 0x0F];
        }
    }
};

} // namespace fast_otel
