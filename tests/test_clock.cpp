#include <gtest/gtest.h>

#include <thread>

#include "tb/core/clock.hpp"

TEST(Clock, TicksAreMonotonic) {
    std::uint64_t prev = tb::clock::ticks();
    for (int i = 0; i < 100'000; ++i) {
        const std::uint64_t now = tb::clock::ticks();
        ASSERT_GE(now, prev);
        prev = now;
    }
}

TEST(Clock, TickConversionMatchesSteadyClock) {
    tb::clock::calibrate();
    ASSERT_GT(tb::clock::ticks_per_ns(), 0.0);

    const auto t0 = tb::clock::mono_ns();
    const auto c0 = tb::clock::ticks();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto c1 = tb::clock::ticks();
    const auto t1 = tb::clock::mono_ns();

    const double measured = static_cast<double>(tb::clock::ticks_to_ns(c1 - c0));
    const double reference = static_cast<double>(t1 - t0);
    EXPECT_NEAR(measured / reference, 1.0, 0.05);
}

TEST(Clock, WallClockLooksLikeUtcNanos) {
    // After 2020-01-01 and before 2100-01-01.
    const auto ns = tb::clock::wall_ns();
    EXPECT_GT(ns, 1'577'836'800LL * 1'000'000'000LL);
    EXPECT_LT(ns, 4'102'444'800LL * 1'000'000'000LL);
}
