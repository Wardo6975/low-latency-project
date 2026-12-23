#include "tb/log/log.hpp"

#include <quill/Backend.h>
#include <quill/Frontend.h>
#include <quill/sinks/ConsoleSink.h>

#include <stdexcept>
#include <string>

namespace tb::log {
namespace {
quill::Logger* g_logger = nullptr;

quill::LogLevel parse_level(std::string_view s) {
    if (s == "trace")    return quill::LogLevel::TraceL1;
    if (s == "debug")    return quill::LogLevel::Debug;
    if (s == "info")     return quill::LogLevel::Info;
    if (s == "warning")  return quill::LogLevel::Warning;
    if (s == "error")    return quill::LogLevel::Error;
    if (s == "critical") return quill::LogLevel::Critical;
    throw std::invalid_argument("unknown log level: " + std::string(s));
}
}  // namespace

void init(std::string_view level) {
    const auto lvl = parse_level(level);
    if (g_logger != nullptr) {
        g_logger->set_log_level(lvl);
        return;
    }
    quill::BackendOptions opts;
    opts.thread_name = "tb-log";
    quill::Backend::start(opts);

    auto sink = quill::Frontend::create_or_get_sink<quill::ConsoleSink>("tb-console");
    g_logger = quill::Frontend::create_or_get_logger("tb", std::move(sink));
    g_logger->set_log_level(lvl);
}

void shutdown() {
    if (g_logger != nullptr) g_logger->flush_log();
    quill::Backend::stop();
}

quill::Logger* get() noexcept { return g_logger; }

}  // namespace tb::log
