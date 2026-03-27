#include "fast_otel/memory/span_pool.h"

#include <gtest/gtest.h>

#include <set>

namespace fast_otel {
namespace {

// Small pool config for testing
inline constexpr TracerConfig kTestConfig{
    .pool_size = 64,
    .ring_buffer_size = 128,
};
static_assert(validate_config(kTestConfig));

TEST(SpanPoolTest, AcquireReturnsUniqueSpans) {
    SpanPool<kTestConfig> pool;

    std::set<void*> ptrs;
    for (std::size_t i = 0; i < kTestConfig.pool_size; ++i) {
        auto* span = pool.acquire();
        ASSERT_NE(span, nullptr) << "Acquire failed at i=" << i;
        EXPECT_TRUE(ptrs.insert(span).second) << "Duplicate pointer";
    }

    // Pool should be exhausted
    EXPECT_EQ(pool.acquire(), nullptr);
}

TEST(SpanPoolTest, ReleaseAllowsReacquire) {
    SpanPool<kTestConfig> pool;

    auto* span = pool.acquire();
    ASSERT_NE(span, nullptr);

    auto idx = span->pool_index;
    pool.release(span);

    auto* reacquired = pool.acquire();
    ASSERT_NE(reacquired, nullptr);
    EXPECT_EQ(reacquired->pool_index, idx);
}

TEST(SpanPoolTest, AcquiredSpanIsReset) {
    SpanPool<kTestConfig> pool;

    auto* span = pool.acquire();
    ASSERT_NE(span, nullptr);

    span->set_name("test_span");
    EXPECT_TRUE(span->add_attribute("key", int64_t{42}));
    span->start_tsc = 12345;

    auto idx = span->pool_index;
    pool.release(span);

    auto* reacquired = pool.acquire();
    ASSERT_NE(reacquired, nullptr);
    EXPECT_EQ(reacquired->pool_index, idx);
    EXPECT_EQ(reacquired->start_tsc, 0u);
    EXPECT_EQ(reacquired->attribute_count, 0u);
    EXPECT_EQ(std::string_view(reacquired->name), "");
}

TEST(SpanPoolTest, GetByIndex) {
    SpanPool<kTestConfig> pool;

    auto* span = pool.acquire();
    ASSERT_NE(span, nullptr);

    auto* by_index = pool.get(span->pool_index);
    EXPECT_EQ(span, by_index);
}

} // namespace
} // namespace fast_otel
