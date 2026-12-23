#pragma once
// Low-overhead timestamps.
//
//  * ticks()      – raw hardware counter, cheapest possible read. Use for
//                   measuring intervals on the hot path (convert later).
//                     x86-64 : RDTSC (invariant TSC, ~sub-ns resolution)
//                     arm64  : CNTVCT_EL0 (on Apple Silicon 24 MHz → ~42 ns
//                              resolution; Linux ARM servers vary)
//  * wall_ns()    – UTC nanoseconds since epoch, for comparing with
//                   exchange timestamps. Slower (a vDSO/syscall).
//  * mono_ns()    – steady_clock nanoseconds.

#include <chrono>
#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
#include <x86intrin.h>
#endif

#include "tb/core/types.hpp"

namespace tb::clock {

[[nodiscard]] inline std::uint64_t ticks() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    return __rdtsc();
#elif defined(__aarch64__)
    std::uint64_t v;
    asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(v)::"memory");
    return v;
#else
    return static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
#endif
}

[[nodiscard]] inline Nanos mono_ns() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

[[nodiscard]] inline Nanos wall_ns() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Measures the tick rate once (call at startup, off the hot path).
// On arm64 the frequency is read from CNTFRQ_EL0; on x86 it is calibrated
// against steady_clock over ~20 ms.
void calibrate() noexcept;

// Ticks per nanosecond, valid after calibrate().
[[nodiscard]] double ticks_per_ns() noexcept;

[[nodiscard]] inline Nanos ticks_to_ns(std::uint64_t dticks) noexcept {
    return static_cast<Nanos>(static_cast<double>(dticks) / ticks_per_ns());
}

}  // namespace tb::clock
