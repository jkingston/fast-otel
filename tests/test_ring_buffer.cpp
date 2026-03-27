#include "fast_otel/export/spsc_ring_buffer.h"

#include <gtest/gtest.h>

#include <array>
#include <numeric>
#include <thread>

namespace fast_otel {
namespace {

TEST(SpscRingBufferTest, PushPopBasic) {
    SpscRingBuffer rb(16);

    EXPECT_TRUE(rb.try_push(42));
    EXPECT_TRUE(rb.try_push(43));

    auto a = rb.try_pop();
    auto b = rb.try_pop();
    auto c = rb.try_pop();

    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_FALSE(c.has_value());

    EXPECT_EQ(*a, 42u);
    EXPECT_EQ(*b, 43u);
}

TEST(SpscRingBufferTest, FullBuffer) {
    SpscRingBuffer rb(4);

    EXPECT_TRUE(rb.try_push(0));
    EXPECT_TRUE(rb.try_push(1));
    EXPECT_TRUE(rb.try_push(2));
    EXPECT_TRUE(rb.try_push(3));
    EXPECT_FALSE(rb.try_push(4)); // Full

    // Pop one, then push should succeed
    EXPECT_EQ(*rb.try_pop(), 0u);
    EXPECT_TRUE(rb.try_push(4));
}

TEST(SpscRingBufferTest, Drain) {
    SpscRingBuffer rb(16);

    for (uint32_t i = 0; i < 5; ++i) {
        EXPECT_TRUE(rb.try_push(i * 10));
    }

    std::array<uint32_t, 8> output{};
    auto count = rb.drain(output);
    EXPECT_EQ(count, 5u);
    EXPECT_EQ(output[0], 0u);
    EXPECT_EQ(output[1], 10u);
    EXPECT_EQ(output[4], 40u);
    EXPECT_TRUE(rb.empty());
}

TEST(SpscRingBufferTest, WrapAround) {
    SpscRingBuffer rb(4);

    // Fill and drain twice to test wrap-around
    for (int round = 0; round < 3; ++round) {
        for (uint32_t i = 0; i < 4; ++i) {
            EXPECT_TRUE(rb.try_push(round * 100 + i));
        }
        for (uint32_t i = 0; i < 4; ++i) {
            auto val = rb.try_pop();
            ASSERT_TRUE(val.has_value());
            EXPECT_EQ(*val, static_cast<uint32_t>(round * 100 + i));
        }
        EXPECT_TRUE(rb.empty());
    }
}

TEST(SpscRingBufferTest, ConcurrentProducerConsumer) {
    constexpr std::size_t kCount = 100'000;
    SpscRingBuffer rb(1024);

    std::thread producer([&] {
        for (uint32_t i = 0; i < kCount; ++i) {
            while (!rb.try_push(i)) {
                // Spin until space available
            }
        }
    });

    std::vector<uint32_t> received;
    received.reserve(kCount);

    std::thread consumer([&] {
        while (received.size() < kCount) {
            if (auto val = rb.try_pop()) {
                received.push_back(*val);
            }
        }
    });

    producer.join();
    consumer.join();

    // All values received in order
    ASSERT_EQ(received.size(), kCount);
    for (uint32_t i = 0; i < kCount; ++i) {
        EXPECT_EQ(received[i], i) << "Mismatch at index " << i;
    }
}

} // namespace
} // namespace fast_otel
