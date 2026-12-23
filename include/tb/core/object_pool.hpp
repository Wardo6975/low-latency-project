#pragma once
// Fixed-capacity object pool with an intrusive free list.
// Single-threaded by design: each hot thread owns its own pools.
// acquire()/release() are O(1) and never touch the system allocator.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace tb {

template <typename T, std::size_t Capacity>
class ObjectPool {
    static_assert(Capacity > 0);

    union Slot {
        Slot* next;                          // when free
        alignas(T) unsigned char storage[sizeof(T)];  // when in use
    };

public:
    ObjectPool() noexcept {
        for (std::size_t i = 0; i + 1 < Capacity; ++i) slots_[i].next = &slots_[i + 1];
        slots_[Capacity - 1].next = nullptr;
        free_ = &slots_[0];
    }
    ObjectPool(const ObjectPool&) = delete;
    ObjectPool& operator=(const ObjectPool&) = delete;

    // Returns nullptr when exhausted — callers must handle it (e.g. reject the order).
    template <typename... Args>
    [[nodiscard]] T* acquire(Args&&... args) noexcept(std::is_nothrow_constructible_v<T, Args...>) {
        Slot* s = free_;
        if (s == nullptr) return nullptr;
        free_ = s->next;
        ++in_use_;
        return ::new (static_cast<void*>(s->storage)) T(std::forward<Args>(args)...);
    }

    void release(T* obj) noexcept {
        if (obj == nullptr) return;
        std::destroy_at(obj);
        Slot* s = reinterpret_cast<Slot*>(obj);
        s->next = free_;
        free_ = s;
        --in_use_;
    }

    [[nodiscard]] bool owns(const T* obj) const noexcept {
        const auto* p = reinterpret_cast<const unsigned char*>(obj);
        const auto* begin = reinterpret_cast<const unsigned char*>(&slots_[0]);
        const auto* end = reinterpret_cast<const unsigned char*>(&slots_[Capacity]);
        return p >= begin && p < end;
    }

    [[nodiscard]] std::size_t in_use() const noexcept { return in_use_; }
    [[nodiscard]] std::size_t available() const noexcept { return Capacity - in_use_; }
    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    Slot slots_[Capacity];
    Slot* free_{nullptr};
    std::size_t in_use_{0};
};

}  // namespace tb
