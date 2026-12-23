#pragma once
// Thread placement helpers for the hot threads.

#include <string_view>

namespace tb {

// Pins the calling thread to one CPU core.
// Linux: hard affinity via pthread_setaffinity_np.
// macOS: no hard affinity exists; returns false (the OS schedules freely).
// cpu < 0 means "don't pin" and returns true.
bool pin_current_thread(int cpu) noexcept;

// Names the calling thread for debuggers / top / perf (max 15 chars on Linux).
void set_current_thread_name(std::string_view name) noexcept;

}  // namespace tb
