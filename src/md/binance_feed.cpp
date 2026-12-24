#include "tb/md/binance_feed.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <optional>

#include "tb/core/clock.hpp"
#include "tb/core/thread_utils.hpp"
#include "tb/log/log.hpp"
#include "tb/md/binance_parser.hpp"
#include "tb/md/book_check.hpp"
#include "tb/md/depth_sync.hpp"
#include "tb/net/tls_clients.hpp"

namespace tb::md {

namespace {
using namespace std::chrono_literals;

constexpr auto kSnapshotTimeout = 5s;
constexpr auto kIdleTimeout = 10s;
constexpr int kMaxSnapshotAttempts = 5;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
}  // namespace

FeedConfig FeedConfig::from(const Config& cfg) {
    FeedConfig f;
    f.symbols = cfg.symbols;
    f.endpoints = cfg.market_data_endpoints();
    f.depth_100ms = cfg.market_data.depth_100ms;
    f.snapshot_limit = cfg.market_data.snapshot_limit;
    f.verify_every_s = cfg.market_data.verify_every_s;
    f.verify_depth = std::min<std::uint32_t>(100, cfg.market_data.snapshot_limit);
    f.cpu = cfg.cpus.market_data;
    return f;
}

// Per-symbol state, owned by the market-data thread.
struct SymbolState {
    Symbol symbol;
    std::string name;  // "BTCUSDT"
    OrderBook book;
    DepthSync sync;
    std::optional<DepthSnapshot> pending_check;  // snapshot awaiting its straddling event

    explicit SymbolState(const std::string& n)
        : symbol(n), name(n), book(symbol), sync(book) {}
};

struct BinanceFeed::Impl {
    FeedConfig cfg;
    MdRing& out;
    FeedStats stats;

    std::vector<std::unique_ptr<SymbolState>> symbols;
    BinanceParser parser;
    net::WsClient ws;
    DepthSnapshot scratch_snapshot;

    std::atomic<bool> stop{false};
    std::atomic<Nanos> last_msg_ns{0};
    std::atomic<bool> connected{false};
    std::thread md_thread;
    std::thread watchdog_thread;

    Nanos next_verify_ns{0};

    Impl(FeedConfig c, MdRing& o) : cfg(std::move(c)), out(o) {
        for (const auto& s : cfg.symbols) symbols.push_back(std::make_unique<SymbolState>(s));
    }

    // ------------------------------------------------------------ publish

    void publish(const MdEvent& ev) {
        if (!out.try_push(ev)) ++stats.ring_full_drops;  // consumer too slow: drop, never block
    }

    void publish_top(const SymbolState& s, std::int64_t exch_ms, std::uint64_t recv_ticks) {
        BookTop t;
        t.symbol = s.symbol;
        t.update_id = s.book.update_id();
        t.exch_time_ms = exch_ms;
        t.recv_ticks = recv_ticks;
        const auto nb = std::min(BookTop::kLevels, s.book.bids().size());
        const auto na = std::min(BookTop::kLevels, s.book.asks().size());
        for (std::size_t i = 0; i < nb; ++i) t.bids[i] = s.book.bids().level(i);
        for (std::size_t i = 0; i < na; ++i) t.asks[i] = s.book.asks().level(i);
        t.n_bids = static_cast<std::uint8_t>(nb);
        t.n_asks = static_cast<std::uint8_t>(na);
        t.pub_ticks = clock::ticks();
        publish(MdEvent{t});
    }

    void invalidate_all() {
        for (auto& s : symbols) {
            s->sync.reset();
            s->pending_check.reset();
            publish(MdEvent{BookInvalid{s->symbol}});
        }
    }

    SymbolState* find(const Symbol& sym) {
        for (auto& s : symbols) {
            if (s->symbol == sym) return s.get();
        }
        return nullptr;
    }

    // ------------------------------------------------------------ REST

    bool fetch_snapshot(const std::string& name, DepthSnapshot& snap) {
        const std::string url_s = cfg.endpoints.rest + "/api/v3/depth?symbol=" + name +
                                  "&limit=" + std::to_string(cfg.snapshot_limit);
        const auto url = net::parse_url(url_s);
        if (!url) throw net::NetError("bad REST url: " + url_s);

        const auto resp = net::https_get(*url, kSnapshotTimeout);
        if (resp.status == 429 || resp.status == 418) {
            throw net::NetError("REST rate-limited (HTTP " + std::to_string(resp.status) +
                                "); backing off");
        }
        if (resp.status != 200) {
            TB_LOG_WARNING("snapshot {} HTTP {}: {}", name, resp.status, resp.body.substr(0, 200));
            return false;
        }
        if (!parser.parse_snapshot(resp.body, snap)) {
            TB_LOG_WARNING("snapshot {} parse error: {}", name, parser.error());
            return false;
        }
        ++stats.snapshots;
        return true;
    }

    // Initial sync / resync for one symbol (blocking; WS frames queue up in
    // the socket meanwhile and are processed right after).
    void sync_symbol(SymbolState& s) {
        for (int attempt = 1; attempt <= kMaxSnapshotAttempts && !stop; ++attempt) {
            if (!fetch_snapshot(s.name, scratch_snapshot)) continue;
            const auto r = s.sync.on_snapshot(scratch_snapshot);
            if (r == DepthSync::Result::Synced) {
                TB_LOG_INFO("{} synced: snapshot id={} levels={}/{} (attempt {})", s.name,
                            scratch_snapshot.last_update_id, s.book.bids().size(),
                            s.book.asks().size(), attempt);
                return;
            }
            TB_LOG_INFO("{} snapshot attempt {}: {}", s.name, attempt, to_string(r));
            if (r == DepthSync::Result::Gap) return;  // re-buffer; we'll be called again
        }
    }

    // ------------------------------------------------------------ verification

    void schedule_checks() {
        const Nanos now = clock::mono_ns();
        if (cfg.verify_every_s == 0 || now < next_verify_ns) return;
        next_verify_ns = now + static_cast<Nanos>(cfg.verify_every_s) * 1'000'000'000;

        for (auto& s : symbols) {
            if (!s->sync.synced() || s->pending_check) continue;
            DepthSnapshot snap;
            if (!fetch_snapshot(s->name, snap)) continue;
            const SeqNo local = s->book.update_id();
            if (local > snap.last_update_id) {
                ++stats.checks_skipped;  // REST served a snapshot older than our book
                TB_LOG_DEBUG("{} check skipped: book id {} ahead of snapshot {}", s->name, local,
                             snap.last_update_id);
            } else if (local == snap.last_update_id) {
                report_check(*s, snap, nullptr);
            } else {
                s->pending_check = std::move(snap);
            }
        }
    }

    void report_check(SymbolState& s, const DepthSnapshot& snap, const DepthUpdate* straddle) {
        const auto r = compare_with_snapshot(s.book, snap, straddle, cfg.verify_depth);
        if (r.ok()) {
            ++stats.checks_ok;
            TB_LOG_INFO("{} book check OK: snapshot id={} book id={} compared={} explained={}",
                        s.name, snap.last_update_id, s.book.update_id(), r.compared, r.explained);
        } else {
            ++stats.checks_failed;
            TB_LOG_ERROR("{} book check FAILED: {} mismatches of {} (first: {}); resyncing",
                         s.name, r.mismatches, r.compared, r.first_mismatch);
            s.sync.reset();
            publish(MdEvent{BookInvalid{s.symbol}});
        }
    }

    // ------------------------------------------------------------ session

    std::string stream_url() const {
        std::string url = cfg.endpoints.market_ws + "/stream?streams=";
        bool first = true;
        for (const auto& s : cfg.symbols) {
            const std::string l = lower(s);
            if (!first) url += '/';
            first = false;
            url += l + (cfg.depth_100ms ? "@depth@100ms" : "@depth");
            url += '/' + l + "@trade";
        }
        return url;
    }

    void session() {
        const std::string url_s = stream_url();
        const auto url = net::parse_url(url_s);
        if (!url) throw net::NetError("bad stream url: " + url_s);

        TB_LOG_INFO("connecting {}", url_s);
        ws.connect(*url);
        ++stats.connects;
        last_msg_ns.store(clock::mono_ns(), std::memory_order_relaxed);
        connected.store(true, std::memory_order_release);
        TB_LOG_INFO("connected; waiting for first depth event per symbol");

        while (!stop.load(std::memory_order_relaxed)) {
            const std::string_view frame = ws.read();
            const std::uint64_t recv_ticks = clock::ticks();
            last_msg_ns.store(clock::mono_ns(), std::memory_order_relaxed);
            ++stats.frames;

            switch (parser.parse(frame)) {
                case MsgType::Depth: on_depth(recv_ticks); break;
                case MsgType::Trade: on_trade(recv_ticks); break;
                case MsgType::Control:
                case MsgType::Unknown: break;
                case MsgType::Error:
                    ++stats.parse_errors;
                    TB_LOG_WARNING("parse error: {} (frame: {})", parser.error(),
                                   frame.substr(0, 200));
                    break;
            }
            schedule_checks();
        }
    }

    void on_depth(std::uint64_t recv_ticks) {
        const DepthUpdate& d = parser.depth();
        ++stats.depth_updates;
        stats.exch_to_recv_ms.record(static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, clock::wall_ns() / 1'000'000 - d.event_time_ms)));

        SymbolState* s = find(d.symbol);
        if (s == nullptr) return;

        const auto r = s->sync.on_update(d);
        switch (r) {
            case DepthSync::Result::Applied:
                if (s->pending_check && d.last_id >= s->pending_check->last_update_id) {
                    report_check(*s, *s->pending_check, &d);
                    s->pending_check.reset();
                    if (!s->sync.synced()) return;
                }
                publish_top(*s, d.event_time_ms, recv_ticks);
                stats.process_ns.record(
                    static_cast<std::uint64_t>(clock::ticks_to_ns(clock::ticks() - recv_ticks)));
                return;
            case DepthSync::Result::Gap:
                ++stats.gaps;
                s->pending_check.reset();
                TB_LOG_WARNING("{} sequence gap (event U={} u={}); resyncing", s->name, d.first_id,
                               d.last_id);
                publish(MdEvent{BookInvalid{s->symbol}});
                return;
            case DepthSync::Result::Buffered:
                if (s->sync.wants_snapshot()) {
                    sync_symbol(*s);
                    if (s->sync.synced()) publish_top(*s, d.event_time_ms, recv_ticks);
                }
                return;
            default:
                return;
        }
    }

    void on_trade(std::uint64_t recv_ticks) {
        ++stats.trades;
        publish(MdEvent{TradeTick{parser.trade(), recv_ticks}});
    }

    // ------------------------------------------------------------ threads

    void run() {
        set_current_thread_name("tb-md");
        if (cfg.cpu >= 0 && !pin_current_thread(cfg.cpu)) {
            TB_LOG_WARNING("could not pin market-data thread to CPU {}", cfg.cpu);
        }
        auto backoff = 1s;
        while (!stop.load()) {
            const Nanos started = clock::mono_ns();
            try {
                session();
            } catch (const std::exception& e) {
                if (!stop.load()) TB_LOG_WARNING("market data session ended: {}", e.what());
            }
            connected.store(false, std::memory_order_release);
            ws.close();
            invalidate_all();
            if (stop.load()) break;

            ++stats.disconnects;
            // A session that ran for a while was healthy: start backoff over.
            if (clock::mono_ns() - started > 60'000'000'000LL) backoff = 1s;
            TB_LOG_INFO("reconnecting in {}s", backoff.count());
            for (auto waited = 0ms; waited < backoff && !stop.load(); waited += 100ms) {
                std::this_thread::sleep_for(100ms);
            }
            backoff = std::min(backoff * 2, std::chrono::seconds(30));
        }
    }

    void watchdog() {
        set_current_thread_name("tb-md-watchdog");
        while (!stop.load()) {
            std::this_thread::sleep_for(200ms);
            if (connected.load(std::memory_order_acquire)) {
                const Nanos idle = clock::mono_ns() - last_msg_ns.load(std::memory_order_relaxed);
                if (idle > std::chrono::duration_cast<std::chrono::nanoseconds>(kIdleTimeout).count()) {
                    TB_LOG_WARNING("no market data for {}s; forcing reconnect",
                                   std::chrono::duration_cast<std::chrono::seconds>(kIdleTimeout).count());
                    connected.store(false);
                    ws.interrupt();
                }
            }
        }
    }
};

BinanceFeed::BinanceFeed(FeedConfig cfg, MdRing& out)
    : impl_(std::make_unique<Impl>(std::move(cfg), out)) {}

BinanceFeed::~BinanceFeed() { stop(); }

void BinanceFeed::start() {
    if (impl_->md_thread.joinable()) return;
    impl_->stop = false;
    impl_->md_thread = std::thread([this] { impl_->run(); });
    impl_->watchdog_thread = std::thread([this] { impl_->watchdog(); });
}

void BinanceFeed::stop() {
    impl_->stop = true;
    impl_->ws.interrupt();
    if (impl_->md_thread.joinable()) impl_->md_thread.join();
    if (impl_->watchdog_thread.joinable()) impl_->watchdog_thread.join();
}

const FeedStats& BinanceFeed::stats() const noexcept { return impl_->stats; }

}  // namespace tb::md
