#pragma once
// Asynchronous logging via Quill. Hot threads only enqueue a compact record
// into a per-thread lock-free queue; a separate backend thread formats and
// writes it. Use the TB_LOG_* macros so arguments are only evaluated when
// the level is enabled.

#include <string_view>

#include <quill/LogMacros.h>
#include <quill/Logger.h>

namespace tb::log {

// Starts the backend thread and creates the root console logger.
// level: trace | debug | info | warning | error | critical
void init(std::string_view level);

// Flushes and stops the backend (call once at shutdown).
void shutdown();

[[nodiscard]] quill::Logger* get() noexcept;

}  // namespace tb::log

#define TB_LOG_DEBUG(fmt, ...)    LOG_DEBUG(::tb::log::get(), fmt, ##__VA_ARGS__)
#define TB_LOG_INFO(fmt, ...)     LOG_INFO(::tb::log::get(), fmt, ##__VA_ARGS__)
#define TB_LOG_WARNING(fmt, ...)  LOG_WARNING(::tb::log::get(), fmt, ##__VA_ARGS__)
#define TB_LOG_ERROR(fmt, ...)    LOG_ERROR(::tb::log::get(), fmt, ##__VA_ARGS__)
#define TB_LOG_CRITICAL(fmt, ...) LOG_CRITICAL(::tb::log::get(), fmt, ##__VA_ARGS__)
