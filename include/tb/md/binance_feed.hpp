#pragma once
// Binance market-data feed handler: owns the market-data thread.
//
//   WebSocket (combined stream: depth + trade per symbol)
//     → BinanceParser → DepthSync/OrderBook per symbol → MdRing (BookTop/Trade)
//
// Responsibilities:
//  * initial sync and automatic resync on gaps (REST snapshot via HTTPS);
//  * reconnect with exponential backoff (also covers Binance's 24h limit);
//  * dead-connection watchdog (no message for 10s → reconnect);
//  * optional periodic verification of the book against a fresh REST snapshot;
//  * latency stats: parse+apply time and exchange→local arrival.

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "tb/config/config.hpp"
#include "tb/md/md_event.hpp"
#include "tb/metrics/histogram.hpp"

namespace tb::md {

struct FeedConfig {
    std::vector<std::string> symbols;  // upper-case, e.g. "BTCUSDT"
    Endpoints endpoints;
    bool depth_100ms{true};
    std::uint32_t snapshot_limit{1000};
    std::uint32_t verify_every_s{0};
    std::uint32_t verify_depth{100};   // levels per side compared
    int cpu{-1};

    static FeedConfig from(const Config& cfg);
};

struct FeedStats {
    std::uint64_t frames{0};
    std::uint64_t depth_updates{0};
    std::uint64_t trades{0};
    std::uint64_t parse_errors{0};
    std::uint64_t ring_full_drops{0};
    std::uint64_t connects{0};
    std::uint64_t disconnects{0};
    std::uint64_t gaps{0};
    std::uint64_t snapshots{0};
    std::uint64_t checks_ok{0};
    std::uint64_t checks_failed{0};
    std::uint64_t checks_skipped{0};
    metrics::Histogram process_ns;      // frame received → book updated + published
    metrics::Histogram exch_to_recv_ms; // exchange event time → local receive (includes clock offset)
};

class BinanceFeed {
public:
    BinanceFeed(FeedConfig cfg, MdRing& out);
    ~BinanceFeed();
    BinanceFeed(const BinanceFeed&) = delete;
    BinanceFeed& operator=(const BinanceFeed&) = delete;

    void start();
    void stop();  // idempotent; joins the threads

    // Safe to read after stop().
    [[nodiscard]] const FeedStats& stats() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace tb::md
