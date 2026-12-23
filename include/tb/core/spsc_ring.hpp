#pragma once
// Bounded lock-free single-producer / single-consumer ring buffer.
//
// The only inter-thread channel on the hot path. Design notes:
//  * Capacity is a power of two, so wrap-around is a mask, not a modulo.
//  * Indices increase forever (64-bit — never wrap in practice) and are
//    masked on access, so full vs. empty needs no extra slot or flag.
//  * Producer and consumer indices live on separate cache lines. Each side
//    also keeps a *cached copy* of the other side's index and only re-reads
//    the shared atomic when the cache says the ring looks full/empty. This
//    removes most cross-core cache-line traffic in the steady state.
//  * Elements must be trivially copyable: messages are fixed-size PODs.

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "tb/core/platform.hpp"

namespace tb {

template <typename T, std::size_t Capacity>
class SpscRing {
    static_assert(std::has_single_bit(Capacity), "Capacity must be a power of two");
    static_assert(Capacity >= 2, "Capacity must be at least 2");
    static_assert(std::is_trivially_copyable_v<T>, "Ring elements must be trivially copyable");
    static_assert(std::is_default_constructible_v<T>, "Ring elements must be default constructible");

    static constexpr std::size_t kMask = Capacity - 1;

public:
    using value_type = T;

    SpscRing() = default;
    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return Capacity; }

    // ------------------------------------------------------------ producer

    // Returns false if the ring is full. Never blocks.
    TB_ALWAYS_INLINE bool try_push(const T& value) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (TB_UNLIKELY(tail - head_cache_ == Capacity)) {
            head_cache_ = head_.load(std::memory_order_acquire);
            if (tail - head_cache_ == Capacity) return false;
        }
        buffer_[tail & kMask] = value;
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // ------------------------------------------------------------ consumer

    // Returns false if the ring is empty. Never blocks.
    TB_ALWAYS_INLINE bool try_pop(T& out) noexcept {
        const T* slot = front();
        if (slot == nullptr) return false;
        out = *slot;
        pop();
        return true;
    }

    // Zero-copy peek. Returns nullptr if empty. The pointer is valid until pop().
    TB_ALWAYS_INLINE const T* front() noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        if (TB_UNLIKELY(head == tail_cache_)) {
            tail_cache_ = tail_.load(std::memory_order_acquire);
            if (head == tail_cache_) return nullptr;
        }
        return &buffer_[head & kMask];
    }

    // Releases the slot returned by front(). Must only follow a non-null front().
    TB_ALWAYS_INLINE void pop() noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        head_.store(head + 1, std::memory_order_release);
    }

    // ------------------------------------------------------------ either side

    // Approximate: exact only when called from a quiescent ring.
    [[nodiscard]] std::size_t size_approx() const noexcept {
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        const std::size_t head = head_.load(std::memory_order_acquire);
        return tail - head;
    }
    [[nodiscard]] bool empty_approx() const noexcept { return size_approx() == 0; }

private:
    // Consumer-owned line: read index + consumer's cache of the write index.
    alignas(kCacheLine) std::atomic<std::size_t> head_{0};
    std::size_t tail_cache_{0};

    // Producer-owned line: write index + producer's cache of the read index.
    alignas(kCacheLine) std::atomic<std::size_t> tail_{0};
    std::size_t head_cache_{0};

    alignas(kCacheLine) std::array<T, Capacity> buffer_{};
};

}  // namespace tb
