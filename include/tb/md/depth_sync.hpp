#pragma once
// Keeps a local OrderBook in sync with Binance's diff-depth stream, following
// Binance's documented procedure:
//
//  1. Subscribe to <symbol>@depth and BUFFER events.
//  2. Fetch a REST snapshot. If there is a hole between it and the first
//     buffered event (lastUpdateId + 1 < U), it is too old: fetch again.
//  3. Drop buffered events with u <= lastUpdateId. The first remaining event
//     must straddle the snapshot (U <= lastUpdateId + 1), else we missed data.
//  4. Load the snapshot, then apply the remaining buffered events and every
//     live event after that, using the update rule:
//       u <= local id         → stale, ignore
//       U >  local id + 1     → GAP: drop the book and start over
//       otherwise             → apply levels, local id = u
//
// This class is pure logic (no I/O), so every branch is unit-tested.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "tb/md/messages.hpp"
#include "tb/md/order_book.hpp"

namespace tb::md {

class DepthSync {
public:
    enum class State : std::uint8_t { AwaitingSnapshot, Synced };

    enum class Result : std::uint8_t {
        Buffered,        // stored until a snapshot arrives
        Applied,         // book updated
        Stale,           // already covered by the book; ignored
        Gap,             // missed updates — book dropped, need a new snapshot
        SnapshotTooOld,  // snapshot predates buffered events — fetch again
        Synced,          // snapshot accepted; book is live
    };

    struct Stats {
        std::uint64_t applied{0};
        std::uint64_t stale{0};
        std::uint64_t gaps{0};
        std::uint64_t snapshots_too_old{0};
        std::uint64_t syncs{0};
        std::uint64_t buffer_overflows{0};
    };

    explicit DepthSync(OrderBook& book, std::size_t max_buffered = 50'000);

    Result on_update(const DepthUpdate& u);
    Result on_snapshot(const DepthSnapshot& s);

    // Drops the book and all buffered events; back to AwaitingSnapshot.
    void reset();

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool synced() const noexcept { return state_ == State::Synced; }
    // True when a snapshot should be requested (we have a first U to check against).
    [[nodiscard]] bool wants_snapshot() const noexcept {
        return state_ == State::AwaitingSnapshot && !buffer_.empty();
    }
    [[nodiscard]] std::size_t buffered() const noexcept { return buffer_.size(); }
    [[nodiscard]] const Stats& stats() const noexcept { return stats_; }
    [[nodiscard]] const OrderBook& book() const noexcept { return book_; }

private:
    Result apply_live(const DepthUpdate& u);
    void apply_levels(const DepthUpdate& u);

    OrderBook& book_;
    State state_{State::AwaitingSnapshot};
    std::vector<DepthUpdate> buffer_;
    std::size_t max_buffered_;
    Stats stats_;
};

[[nodiscard]] const char* to_string(DepthSync::Result r) noexcept;

}  // namespace tb::md
