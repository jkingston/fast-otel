#include "fast_otel/export/otlp_grpc_exporter.h"

#include <grpcpp/grpcpp.h>

#include "opentelemetry/proto/collector/trace/v1/trace_service.grpc.pb.h"
#include "opentelemetry/proto/collector/trace/v1/trace_service.pb.h"
#include "opentelemetry/proto/common/v1/common.pb.h"
#include "opentelemetry/proto/resource/v1/resource.pb.h"
#include "opentelemetry/proto/trace/v1/trace.pb.h"

#include <cstdio>
#include <string>

namespace fast_otel {

namespace proto_trace = opentelemetry::proto::trace::v1;
namespace proto_common = opentelemetry::proto::common::v1;
namespace proto_resource = opentelemetry::proto::resource::v1;
namespace proto_collector = opentelemetry::proto::collector::trace::v1;

// -- Protobuf conversion helpers --

namespace {

void set_bytes(std::string* out, const uint8_t* data, std::size_t len) {
    out->assign(reinterpret_cast<const char*>(data), len);
}

proto_trace::Span_SpanKind to_proto_span_kind(SpanKind kind) {
    switch (kind) {
        case SpanKind::kInternal: return proto_trace::Span::SPAN_KIND_INTERNAL;
        case SpanKind::kServer:   return proto_trace::Span::SPAN_KIND_SERVER;
        case SpanKind::kClient:   return proto_trace::Span::SPAN_KIND_CLIENT;
        case SpanKind::kProducer: return proto_trace::Span::SPAN_KIND_PRODUCER;
        case SpanKind::kConsumer: return proto_trace::Span::SPAN_KIND_CONSUMER;
    }
    return proto_trace::Span::SPAN_KIND_UNSPECIFIED;
}

proto_trace::Status_StatusCode to_proto_status(StatusCode code) {
    switch (code) {
        case StatusCode::kUnset: return proto_trace::Status::STATUS_CODE_UNSET;
        case StatusCode::kOk:    return proto_trace::Status::STATUS_CODE_OK;
        case StatusCode::kError: return proto_trace::Status::STATUS_CODE_ERROR;
    }
    return proto_trace::Status::STATUS_CODE_UNSET;
}

template <std::size_t MaxKeyLen, std::size_t MaxStringValLen>
void to_proto_attribute(
    proto_common::KeyValue* kv,
    const InlineAttribute<MaxKeyLen, MaxStringValLen>& attr) {

    kv->set_key(attr.key, attr.key_len);
    auto* value = kv->mutable_value();

    switch (attr.type) {
        case AttributeType::kInt64:
            value->set_int_value(attr.value.int_val);
            break;
        case AttributeType::kDouble:
            value->set_double_value(attr.value.double_val);
            break;
        case AttributeType::kBool:
            value->set_bool_value(attr.value.bool_val);
            break;
        case AttributeType::kString:
            value->set_string_value(attr.value.string_val, attr.val_len);
            break;
        case AttributeType::kNone:
            break;
    }
}

template <TracerConfig Config>
void to_proto_span(proto_trace::Span* proto_span, const SpanData<Config>& span) {
    set_bytes(proto_span->mutable_trace_id(), span.trace_id, 16);
    set_bytes(proto_span->mutable_span_id(), span.span_id, 8);
    set_bytes(proto_span->mutable_parent_span_id(), span.parent_span_id, 8);

    proto_span->set_name(span.name);
    proto_span->set_kind(to_proto_span_kind(span.span_kind));
    proto_span->set_start_time_unix_nano(span.start_epoch_ns);
    proto_span->set_end_time_unix_nano(span.end_epoch_ns);

    for (uint8_t i = 0; i < span.attribute_count; ++i) {
        to_proto_attribute(proto_span->add_attributes(), span.attributes[i]);
    }

    auto* status = proto_span->mutable_status();
    status->set_code(to_proto_status(span.status_code));

    if (span.dropped_attribute_count > 0) {
        proto_span->set_dropped_attributes_count(span.dropped_attribute_count);
    }
}

template <TracerConfig Config>
proto_collector::ExportTraceServiceRequest build_request(
    std::span<const SpanData<Config>> spans,
    const std::string& service_name) {

    proto_collector::ExportTraceServiceRequest request;
    auto* resource_spans = request.add_resource_spans();

    // Set resource attributes (service.name)
    auto* resource = resource_spans->mutable_resource();
    auto* service_attr = resource->add_attributes();
    service_attr->set_key("service.name");
    service_attr->mutable_value()->set_string_value(service_name);

    // All spans go into a single ScopeSpans (no instrumentation scope metadata)
    auto* scope_spans = resource_spans->add_scope_spans();

    for (const auto& span : spans) {
        to_proto_span<Config>(scope_spans->add_spans(), span);
    }

    return request;
}

} // anonymous namespace

// -- Impl (pimpl to keep gRPC out of the header) --

struct OtlpGrpcExporter::Impl {
    OtlpExporterOptions options;
    std::shared_ptr<grpc::Channel> channel;
    std::unique_ptr<proto_collector::TraceService::Stub> stub;

    explicit Impl(OtlpExporterOptions opts)
        : options(std::move(opts)) {

        grpc::ChannelArguments args;
        auto creds = options.use_tls
            ? grpc::SslCredentials(grpc::SslCredentialsOptions())
            : grpc::InsecureChannelCredentials();

        channel = grpc::CreateCustomChannel(options.endpoint, creds, args);
        stub = proto_collector::TraceService::NewStub(channel);
    }
};

// -- OtlpGrpcExporter --

OtlpGrpcExporter::OtlpGrpcExporter(OtlpExporterOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

OtlpGrpcExporter::~OtlpGrpcExporter() = default;
OtlpGrpcExporter::OtlpGrpcExporter(OtlpGrpcExporter&&) noexcept = default;
OtlpGrpcExporter& OtlpGrpcExporter::operator=(OtlpGrpcExporter&&) noexcept = default;

template <TracerConfig Config>
bool OtlpGrpcExporter::export_spans(std::span<const SpanData<Config>> spans) {
    if (!impl_ || !impl_->stub || spans.empty()) {
        return false;
    }

    auto request = build_request<Config>(spans, impl_->options.service_name);

    grpc::ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + impl_->options.timeout);

    proto_collector::ExportTraceServiceResponse response;
    auto status = impl_->stub->Export(&context, request, &response);

    if (!status.ok()) {
        std::fprintf(stderr, "fast_otel: OTLP export failed: %s (code %d)\n",
                     status.error_message().c_str(),
                     static_cast<int>(status.error_code()));
        return false;
    }

    return true;
}

void OtlpGrpcExporter::shutdown() {
    impl_.reset();
}

// Explicit template instantiation for the default config.
// Users with custom configs will need to add their own instantiation
// or include this file as a header.
template bool OtlpGrpcExporter::export_spans<kDefaultConfig>(
    std::span<const SpanData<kDefaultConfig>>);

} // namespace fast_otel
