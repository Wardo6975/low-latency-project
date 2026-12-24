#pragma once
// TLS clients for exchange connectivity (Boost.Beast + OpenSSL, hidden behind
// a pimpl so Boost headers don't leak into the rest of the code base).
//
// WsClient  — blocking WebSocket client for the market-data thread. Blocking
//             reads on a dedicated thread have the lowest wake-up latency;
//             Beast answers the server's pings with pongs inside read().
//             interrupt() may be called from ANY thread to unblock read()
//             (used for shutdown and for the dead-connection watchdog).
// https_get — one-shot HTTPS GET with a hard timeout, for REST snapshots.
//
// Certificates are always verified (peer + hostname).

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "tb/net/url.hpp"

namespace tb::net {

class NetError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class WsClient {
public:
    WsClient();
    ~WsClient();
    WsClient(const WsClient&) = delete;
    WsClient& operator=(const WsClient&) = delete;

    // Resolves, connects (TCP_NODELAY), does the TLS and WebSocket handshakes.
    void connect(const Url& url);

    // Blocks until the next complete message. The view is valid until the
    // next read()/connect()/close(). Throws NetError on close, error or interrupt.
    std::string_view read();

    void close() noexcept;

    // Thread-safe: makes a blocked read() (or a hanging handshake) fail promptly.
    void interrupt() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct HttpResponse {
    int status{0};
    std::string body;
};

// Throws NetError on network/TLS failure or timeout. Non-2xx statuses are
// returned, not thrown, so the caller can handle rate limits (429/418).
[[nodiscard]] HttpResponse https_get(const Url& url, std::chrono::milliseconds timeout);

}  // namespace tb::net
