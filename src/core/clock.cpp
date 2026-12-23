#include "tb/core/clock.hpp"

#include <atomic>
#include <thread>

namespace tb::clock {
namespace {
std::atomic<double> g_ticks_per_ns{1.0};
std::atomic<bool> g_calibrated{false};
}  // namespace

void calibrate() noexcept {
#if defined(__aarch64__)
    std::uint64_t freq;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    g_ticks_per_ns.store(static_cast<double>(freq) / 1e9, std::memory_order_relaxed);
#elif defined(__x86_64__) || defined(_M_X64)
    const Nanos t0 = mono_ns();
    const std::uint64_t c0 = ticks();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const std::uint64_t c1 = ticks();
    const Nanos t1 = mono_ns();
    g_ticks_per_ns.store(static_cast<double>(c1 - c0) / static_cast<double>(t1 - t0),
                         std::memory_order_relaxed);
#else
    g_ticks_per_ns.store(1.0, std::memory_order_relaxed);  // ticks() is already ns
#endif
    g_calibrated.store(true, std::memory_order_release);
}

double ticks_per_ns() noexcept {
    if (!g_calibrated.load(std::memory_order_acquire)) calibrate();
    return g_ticks_per_ns.load(std::memory_order_relaxed);
}

}  // namespace tb::clock
