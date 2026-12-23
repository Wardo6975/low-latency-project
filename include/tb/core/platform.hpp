#pragma once
// Platform constants and tiny intrinsics used on the hot path.

#include <cstddef>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace tb {

// Destructive-interference size. Apple Silicon uses 128-byte cache lines;
// most x86 and other ARM parts use 64. Padding to the wrong size silently
// reintroduces false sharing, so we pick it explicitly.
#if defined(__APPLE__) && defined(__aarch64__)
inline constexpr std::size_t kCacheLine = 128;
#else
inline constexpr std::size_t kCacheLine = 64;
#endif

// Spin-wait hint: lowers power and frees pipeline resources for the
// sibling hyper-thread while busy-polling.
inline void cpu_relax() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#endif
}

#define TB_LIKELY(x)   __builtin_expect(!!(x), 1)
#define TB_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define TB_ALWAYS_INLINE inline __attribute__((always_inline))
#define TB_NOINLINE __attribute__((noinline))

}  // namespace tb
