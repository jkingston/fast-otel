#include "fast_otel/core/tracer.h"

#include <gtest/gtest.h>

namespace fast_otel {
namespace {

inline constexpr TracerConfig kTestConfig{
    .pool_size = 64,
    .ring_buffer_size = 128,
};
static_assert(validate_config(kTestConfig));

TEST(SpanLifecycleTest, CreateAndEnd) {
    Tracer<kTestConfig> tracer;

    {
        auto span = tracer.start_span("test_op");
        EXPECT_TRUE(span.is_recording());

        auto ctx = span.context();
        EXPECT_TRUE(ctx.is_valid());
        EXPECT_TRUE(ctx.is_sampled());
    }
    // Span ended by destructor — should be in ring buffer
    EXPECT_FALSE(tracer.ring_buffer().empty());
}

TEST(SpanLifecycleTest, SetAttributes) {
    Tracer<kTestConfig> tracer;

    auto span = tracer.start_span("order_fill");
    span.set_attribute("symbol", std::string_view("AAPL"));
    span.set_attribute("qty", int64_t{100});
    span.set_attribute("price", 185.50);
    span.set_attribute("is_buy", true);

    // Manually verify via pool
    auto ctx = span.context();
    EXPECT_TRUE(ctx.is_valid());
}

TEST(SpanLifecycleTest, ChildSpan) {
    Tracer<kTestConfig> tracer;

    auto parent = tracer.start_span("parent_op");
    auto parent_ctx = parent.context();

    auto child = tracer.start_span("child_op", parent_ctx);
    auto child_ctx = child.context();

    // Child inherits parent's trace_id
    EXPECT_EQ(parent_ctx.trace_id, child_ctx.trace_id);
    // But has a different span_id
    EXPECT_NE(parent_ctx.span_id, child_ctx.span_id);
}

TEST(SpanLifecycleTest, MoveSemantics) {
    Tracer<kTestConfig> tracer;

    auto span = tracer.start_span("movable");
    EXPECT_TRUE(span.is_recording());

    auto moved = std::move(span);
    EXPECT_FALSE(span.is_recording());
    EXPECT_TRUE(moved.is_recording());
}

TEST(SpanLifecycleTest, PoolExhaustion) {
    Tracer<kTestConfig> tracer;

    std::vector<Span<kTestConfig>> spans;
    spans.reserve(kTestConfig.pool_size);

    for (std::size_t i = 0; i < kTestConfig.pool_size; ++i) {
        spans.push_back(tracer.start_span("span"));
    }

    // Next span should be a no-op
    auto overflow = tracer.start_span("overflow");
    EXPECT_FALSE(overflow.is_recording());
}

TEST(SpanLifecycleTest, RingBufferDrainAndReuse) {
    Tracer<kTestConfig> tracer;

    // Create and end a span
    {
        auto span = tracer.start_span("first");
    }

    // Drain the ring buffer (simulating exporter)
    uint32_t idx;
    auto count = tracer.ring_buffer().drain(std::span<uint32_t>(&idx, 1));
    ASSERT_EQ(count, 1u);

    // Release back to pool
    tracer.pool().release(idx);

    // Should be able to create another span
    auto span = tracer.start_span("second");
    EXPECT_TRUE(span.is_recording());
}

} // namespace
} // namespace fast_otel
