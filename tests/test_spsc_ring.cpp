#include <gtest/gtest.h>

#include <cstdint>
#include <thread>

#include "tb/core/platform.hpp"
#include "tb/core/spsc_ring.hpp"

using tb::SpscRing;

TEST(SpscRing, StartsEmpty) {
    SpscRing<int, 8> r;
    int out = 0;
    EXPECT_TRUE(r.empty_approx());
    EXPECT_EQ(r.front(), nullptr);
    EXPECT_FALSE(r.try_pop(out));
    EXPECT_EQ(r.capacity(), 8u);
}

TEST(SpscRing, FifoOrder) {
    SpscRing<int, 8> r;
    for (int i = 0; i < 5; ++i) ASSERT_TRUE(r.try_push(i));
    EXPECT_EQ(r.size_approx(), 5u);
    for (int i = 0; i < 5; ++i) {
        int out = -1;
        ASSERT_TRUE(r.try_pop(out));
        EXPECT_EQ(out, i);
    }
    EXPECT_TRUE(r.empty_approx());
}

TEST(SpscRing, FullAfterCapacityPushes) {
    SpscRing<int, 4> r;
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(r.try_push(i));
    EXPECT_FALSE(r.try_push(99));
    int out = 0;
    ASSERT_TRUE(r.try_pop(out));
    EXPECT_EQ(out, 0);
    EXPECT_TRUE(r.try_push(4));  // freed slot is reusable
    EXPECT_FALSE(r.try_push(5));
}

TEST(SpscRing, WrapsAroundManyTimes) {
    SpscRing<std::uint64_t, 4> r;
    std::uint64_t next_in = 0, next_out = 0;
    for (int round = 0; round < 1000; ++round) {
        while (r.try_push(next_in)) ++next_in;
        std::uint64_t v;
        while (r.try_pop(v)) EXPECT_EQ(v, next_out++);
    }
    EXPECT_EQ(next_in, next_out);
    EXPECT_EQ(next_in, 4000u);
}

TEST(SpscRing, FrontThenPopIsZeroCopy) {
    SpscRing<int, 4> r;
    ASSERT_TRUE(r.try_push(42));
    const int* p = r.front();
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(*p, 42);
    EXPECT_EQ(r.front(), p);  // peeking twice doesn't consume
    r.pop();
    EXPECT_EQ(r.front(), nullptr);
}

TEST(SpscRing, IndicesAreOnSeparateCacheLines) {
    // Layout guard: false sharing between head and tail would silently
    // destroy cross-core throughput.
    EXPECT_GE(sizeof(SpscRing<char, 2>), 3 * tb::kCacheLine);
    EXPECT_EQ(alignof(SpscRing<char, 2>), tb::kCacheLine);
}

// Two real threads; the consumer checks every value arrives exactly once, in order.
TEST(SpscRing, ConcurrentProducerConsumerPreservesOrder) {
    struct Msg {
        std::uint64_t seq;
        std::uint64_t check;  // detects torn reads
    };
    constexpr std::uint64_t kCount = 2'000'000;
    static SpscRing<Msg, 1024> r;  // static: keep the big buffer off the stack

    std::thread producer([] {
        for (std::uint64_t i = 0; i < kCount; ++i) {
            const Msg m{i, ~i};
            while (!r.try_push(m)) tb::cpu_relax();
        }
    });

    std::uint64_t expected = 0;
    std::uint64_t errors = 0;
    while (expected < kCount) {
        Msg m{};
        if (r.try_pop(m)) {
            if (m.seq != expected || m.check != ~expected) ++errors;
            ++expected;
        } else {
            tb::cpu_relax();
        }
    }
    producer.join();

    EXPECT_EQ(errors, 0u);
    EXPECT_TRUE(r.empty_approx());
}
