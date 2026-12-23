#include "tb/core/thread_utils.hpp"

#include <pthread.h>

#include <algorithm>
#include <cstring>

#if defined(__linux__)
#include <sched.h>
#endif

namespace tb {

bool pin_current_thread(int cpu) noexcept {
    if (cpu < 0) return true;
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(static_cast<std::size_t>(cpu), &set);
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#else
    return false;
#endif
}

void set_current_thread_name(std::string_view name) noexcept {
    char buf[16]{};
    const auto n = std::min(name.size(), sizeof(buf) - 1);
    std::memcpy(buf, name.data(), n);
#if defined(__APPLE__)
    pthread_setname_np(buf);
#elif defined(__linux__)
    pthread_setname_np(pthread_self(), buf);
#endif
}

}  // namespace tb
