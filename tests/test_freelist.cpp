#include "fast_otel/memory/lock_free_freelist.h"

#include <gtest/gtest.h>

#include <set>
#include <thread>
#include <vector>

namespace fast_otel {
namespace {

TEST(LockFreeFreelistTest, PopAllThenEmpty) {
    constexpr uint32_t kCapacity = 64;
    LockFreeFreelist freelist(kCapacity);

    std::set<uint32_t> seen;
    for (uint32_t i = 0; i < kCapacity; ++i) {
        auto idx = freelist.pop();
        ASSERT_TRUE(idx.has_value()) << "Pop failed at i=" << i;
        EXPECT_TRUE(seen.insert(*idx).second) << "Duplicate index: " << *idx;
        EXPECT_LT(*idx, kCapacity);
    }

    EXPECT_TRUE(freelist.empty());
    EXPECT_FALSE(freelist.pop().has_value());
}

TEST(LockFreeFreelistTest, PushThenPop) {
    LockFreeFreelist freelist(4);

    auto a = freelist.pop();
    auto b = freelist.pop();
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());

    freelist.push(*a);
    freelist.push(*b);

    auto c = freelist.pop();
    auto d = freelist.pop();
    ASSERT_TRUE(c.has_value());
    ASSERT_TRUE(d.has_value());

    // Should get back the same indices (in some order)
    std::set<uint32_t> original{*a, *b};
    std::set<uint32_t> recovered{*c, *d};
    EXPECT_EQ(original, recovered);
}

TEST(LockFreeFreelistTest, ConcurrentPushPop) {
    constexpr uint32_t kCapacity = 1024;
    constexpr int kThreads = 4;
    constexpr int kOpsPerThread = 10000;

    LockFreeFreelist freelist(kCapacity);

    // Drain all indices first
    std::vector<uint32_t> initial_indices;
    while (auto idx = freelist.pop()) {
        initial_indices.push_back(*idx);
    }
    ASSERT_EQ(initial_indices.size(), kCapacity);

    // Push them all back
    for (auto idx : initial_indices) {
        freelist.push(idx);
    }

    // Concurrent pop/push cycles
    std::atomic<int> total_pops{0};

    auto worker = [&]() {
        int local_pops = 0;
        for (int i = 0; i < kOpsPerThread; ++i) {
            if (auto idx = freelist.pop()) {
                ++local_pops;
                freelist.push(*idx);
            }
        }
        total_pops.fetch_add(local_pops, std::memory_order_relaxed);
    };

    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back(worker);
    }
    for (auto& t : threads) {
        t.join();
    }

    // All indices should be recoverable
    std::set<uint32_t> final_indices;
    while (auto idx = freelist.pop()) {
        EXPECT_TRUE(final_indices.insert(*idx).second);
    }
    EXPECT_EQ(final_indices.size(), kCapacity);
}

} // namespace
} // namespace fast_otel
