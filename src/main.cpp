// trading_bot entry point.
//
// M2: starts the Binance market-data thread and consumes its events on the
// main thread (stand-in for the strategy thread, which arrives in M4):
// prints top of book once a second, and latency statistics at shutdown.
// No orders are sent in any mode yet — the order gateway is M5.

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "tb/config/config.hpp"
#include "tb/core/clock.hpp"
#include "tb/core/decimal.hpp"
#include "tb/log/log.hpp"
#include "tb/md/binance_feed.hpp"
#include "tb/metrics/histogram.hpp"

namespace {

std::atomic<bool> g_stop{false};

extern "C" void on_signal(int) { g_stop.store(true); }

void usage(const char* argv0) {
    std::fprintf(stderr,
                 "usage: %s [--config <path>] [--duration <seconds>] [--verify-every <seconds>]\n"
                 "  --duration      stop after N seconds (default: run until Ctrl-C)\n"
                 "  --verify-every  check the local book against a REST snapshot every N s\n",
                 argv0);
}

bool parse_uint(std::string_view s, unsigned& out) {
    if (s.empty() || s.size() > 9) return false;
    unsigned v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<unsigned>(c - '0');
    }
    out = v;
    return true;
}

struct SymbolView {
    tb::Symbol symbol;
    bool valid{false};
    tb::md::BookTop top{};
    std::uint64_t updates{0};
    std::uint64_t trades{0};
};

SymbolView& view_for(std::vector<SymbolView>& views, const tb::Symbol& s) {
    for (auto& v : views) {
        if (v.symbol == s) return v;
    }
    views.push_back(SymbolView{s});
    return views.back();
}

void print_status(std::vector<SymbolView>& views, double secs) {
    for (auto& v : views) {
        if (!v.valid || v.top.n_bids == 0 || v.top.n_asks == 0) {
            TB_LOG_INFO("{:<10} (book not ready)", v.symbol.view());
            continue;
        }
        const auto& b = v.top.bids[0];
        const auto& a = v.top.asks[0];
        const double mid = (b.px.to_double() + a.px.to_double()) / 2.0;
        const double spread_bps = (a.px.to_double() - b.px.to_double()) / mid * 1e4;
        TB_LOG_INFO("{:<10} bid {} x {} | ask {} x {} | spread {:.2f} bps | {:.0f} upd/s {:.0f} trd/s",
                    v.symbol.view(), tb::format_decimal(b.px.raw), tb::format_decimal(b.qty.raw),
                    tb::format_decimal(a.px.raw), tb::format_decimal(a.qty.raw), spread_bps,
                    static_cast<double>(v.updates) / secs, static_cast<double>(v.trades) / secs);
        v.updates = 0;
        v.trades = 0;
    }
}

void log_hist(std::string_view name, const tb::metrics::Histogram& h, std::string_view unit) {
    if (h.count() == 0) {
        TB_LOG_INFO("{:<26} (no samples)", name);
        return;
    }
    TB_LOG_INFO("{:<26} n={} p50={}{} p99={}{} p99.9={}{} max={}{}", name, h.count(),
                h.percentile(50), unit, h.percentile(99), unit, h.percentile(99.9), unit, h.max(),
                unit);
}

}  // namespace

int main(int argc, char** argv) {
    std::string config_path = "config/example.toml";
    unsigned duration_s = 0;
    std::optional<unsigned> verify_override;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        unsigned n = 0;
        if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "--duration" && i + 1 < argc && parse_uint(argv[i + 1], n)) {
            duration_s = n;
            ++i;
        } else if (arg == "--verify-every" && i + 1 < argc && parse_uint(argv[i + 1], n)) {
            verify_override = n;
            ++i;
        } else if (arg == "-h" || arg == "--help") {
            usage(argv[0]);
            return 0;
        } else {
            usage(argv[0]);
            return 64;
        }
    }

    tb::Config cfg;
    try {
        cfg = tb::load_config(config_path);
        tb::enforce_safety(cfg, std::getenv(tb::kEnableLiveEnv));
    } catch (const tb::SafetyError& e) {
        std::fprintf(stderr, "SAFETY: %s\n", e.what());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "config error: %s\n", e.what());
        return 1;
    }
    if (verify_override) cfg.market_data.verify_every_s = *verify_override;

    tb::log::init(cfg.log_level);
    tb::clock::calibrate();

    if (cfg.mode == tb::Mode::Replay) {
        TB_LOG_ERROR("replay mode arrives in M3");
        tb::log::shutdown();
        return 1;
    }

    const auto md_ep = cfg.market_data_endpoints();
    TB_LOG_INFO("trading_bot starting: mode={} order-env={} market-data-env={} symbols={}",
                tb::to_string(cfg.mode), tb::to_string(cfg.environment),
                tb::to_string(cfg.market_data.environment), cfg.symbols.size());
    TB_LOG_INFO("market data: {} / {}", md_ep.market_ws, md_ep.rest);
    TB_LOG_INFO("no order gateway yet (M5): this build never sends orders");

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    static tb::md::MdRing ring;  // static: ~1 MiB, keep it off the stack
    tb::md::BinanceFeed feed(tb::md::FeedConfig::from(cfg), ring);
    feed.start();

    // ---- consumer loop (busy-polls, as the strategy thread will)
    std::vector<SymbolView> views;
    for (const auto& s : cfg.symbols) views.push_back(SymbolView{tb::Symbol(s)});
    tb::metrics::Histogram hop_ns;  // md thread publish → consumer pop

    const tb::Nanos start = tb::clock::mono_ns();
    tb::Nanos next_print = start + 1'000'000'000;
    tb::Nanos last_print = start;

    while (!g_stop.load(std::memory_order_relaxed)) {
        if (const tb::md::MdEvent* ev = ring.front()) {
            const std::uint64_t now = tb::clock::ticks();
            if (const auto* top = std::get_if<tb::md::BookTop>(ev)) {
                hop_ns.record(static_cast<std::uint64_t>(tb::clock::ticks_to_ns(now - top->pub_ticks)));
                auto& v = view_for(views, top->symbol);
                v.top = *top;
                v.valid = true;
                ++v.updates;
            } else if (const auto* tr = std::get_if<tb::md::TradeTick>(ev)) {
                ++view_for(views, tr->trade.symbol).trades;
            } else if (const auto* inv = std::get_if<tb::md::BookInvalid>(ev)) {
                view_for(views, inv->symbol).valid = false;
            }
            ring.pop();
            continue;
        }

        const tb::Nanos t = tb::clock::mono_ns();
        if (t >= next_print) {
            print_status(views, static_cast<double>(t - last_print) / 1e9);
            last_print = t;
            next_print = t + 1'000'000'000;
            if (duration_s > 0 && t - start >= static_cast<tb::Nanos>(duration_s) * 1'000'000'000) break;
        }
        tb::cpu_relax();
    }

    TB_LOG_INFO("stopping...");
    feed.stop();

    const auto& st = feed.stats();
    TB_LOG_INFO("feed: frames={} depth={} trades={} parse_errors={} ring_drops={}", st.frames,
                st.depth_updates, st.trades, st.parse_errors, st.ring_full_drops);
    TB_LOG_INFO("sync: connects={} disconnects={} snapshots={} gaps={}", st.connects,
                st.disconnects, st.snapshots, st.gaps);
    TB_LOG_INFO("book checks vs REST: ok={} failed={} skipped={}", st.checks_ok, st.checks_failed,
                st.checks_skipped);
    log_hist("recv->book+publish", st.process_ns, "ns");
    log_hist("md->consumer hop", hop_ns, "ns");
    log_hist("exchange->recv (clock-skewed)", st.exch_to_recv_ms, "ms");

    tb::log::shutdown();
    return st.checks_failed == 0 ? 0 : 3;
}
