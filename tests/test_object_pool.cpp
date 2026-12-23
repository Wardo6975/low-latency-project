#include <gtest/gtest.h>

#include <set>
#include <vector>

#include "tb/core/object_pool.hpp"

namespace {
struct Order {
    int id;
    double px;
    static inline int live = 0;
    Order(int i, double p) : id(i), px(p) { ++live; }
    ~Order() { --live; }
};
}  // namespace

TEST(ObjectPool, AcquireConstructsAndReleaseDestroys) {
    tb::ObjectPool<Order, 4> pool;
    Order* o = pool.acquire(7, 1.5);
    ASSERT_NE(o, nullptr);
    EXPECT_EQ(o->id, 7);
    EXPECT_EQ(Order::live, 1);
    EXPECT_EQ(pool.in_use(), 1u);
    EXPECT_TRUE(pool.owns(o));
    pool.release(o);
    EXPECT_EQ(Order::live, 0);
    EXPECT_EQ(pool.available(), 4u);
}

TEST(ObjectPool, ExhaustionReturnsNull) {
    tb::ObjectPool<Order, 3> pool;
    std::vector<Order*> held;
    for (int i = 0; i < 3; ++i) held.push_back(pool.acquire(i, 0.0));
    EXPECT_EQ(pool.acquire(99, 0.0), nullptr);
    for (auto* o : held) pool.release(o);
    EXPECT_EQ(Order::live, 0);
}

TEST(ObjectPool, SlotsAreDistinctAndReused) {
    tb::ObjectPool<Order, 8> pool;
    std::set<Order*> seen;
    std::vector<Order*> held;
    for (int i = 0; i < 8; ++i) {
        auto* o = pool.acquire(i, 0.0);
        EXPECT_TRUE(seen.insert(o).second);
        held.push_back(o);
    }
    pool.release(held.back());
    EXPECT_EQ(pool.acquire(42, 0.0), held.back());  // LIFO reuse keeps it cache-hot
    for (std::size_t i = 0; i < held.size(); ++i) pool.release(held[i]);
}

TEST(ObjectPool, OwnsRejectsForeignPointer) {
    tb::ObjectPool<Order, 2> pool;
    Order outside(1, 1.0);
    EXPECT_FALSE(pool.owns(&outside));
}
