#include "tb/md/depth_sync.hpp"

#include <algorithm>

namespace tb::md {

DepthSync::DepthSync(OrderBook& book, std::size_t max_buffered)
    : book_(book), max_buffered_(max_buffered) {}

void DepthSync::reset() {
    book_.clear();
    buffer_.clear();
    state_ = State::AwaitingSnapshot;
}

void DepthSync::apply_levels(const DepthUpdate& u) {
    for (const auto& l : u.bids) book_.apply(Side::Buy, l.px, l.qty);
    for (const auto& l : u.asks) book_.apply(Side::Sell, l.px, l.qty);
    book_.set_update_id(u.last_id);
}

DepthSync::Result DepthSync::apply_live(const DepthUpdate& u) {
    const SeqNo local = book_.update_id();
    if (u.last_id <= local) {
        ++stats_.stale;
        return Result::Stale;
    }
    if (u.first_id > local + 1) {
        ++stats_.gaps;
        reset();
        return Result::Gap;
    }
    apply_levels(u);
    ++stats_.applied;
    return Result::Applied;
}

DepthSync::Result DepthSync::on_update(const DepthUpdate& u) {
    if (state_ == State::Synced) return apply_live(u);

    if (buffer_.size() >= max_buffered_) {
        // Snapshot never came; start buffering afresh so memory stays bounded.
        ++stats_.buffer_overflows;
        buffer_.clear();
    }
    buffer_.push_back(u);  // copy: the parser reuses its vectors
    return Result::Buffered;
}

DepthSync::Result DepthSync::on_snapshot(const DepthSnapshot& s) {
    if (state_ == State::Synced) reset();  // explicit resync request

    // Too old = a hole between the snapshot and our oldest buffered event.
    // (Binance words this as lastUpdateId < U, which also rejects the
    // perfectly contiguous case lastUpdateId + 1 == U; we accept that one.)
    if (!buffer_.empty() && s.last_update_id + 1 < buffer_.front().first_id) {
        ++stats_.snapshots_too_old;
        return Result::SnapshotTooOld;  // keep buffering; caller fetches again
    }

    // Drop events fully covered by the snapshot.
    const auto first_live = std::find_if(buffer_.begin(), buffer_.end(), [&](const DepthUpdate& u) {
        return u.last_id > s.last_update_id;
    });

    // The first event we keep must connect to the snapshot.
    if (first_live != buffer_.end() && first_live->first_id > s.last_update_id + 1) {
        ++stats_.gaps;
        reset();
        return Result::Gap;
    }

    book_.load(s.bids, s.asks, s.last_update_id);
    state_ = State::Synced;
    ++stats_.syncs;

    for (auto it = first_live; it != buffer_.end(); ++it) {
        if (apply_live(*it) == Result::Gap) {
            return Result::Gap;  // apply_live already reset
        }
    }
    buffer_.clear();
    return Result::Synced;
}

const char* to_string(DepthSync::Result r) noexcept {
    switch (r) {
        case DepthSync::Result::Buffered:       return "buffered";
        case DepthSync::Result::Applied:        return "applied";
        case DepthSync::Result::Stale:          return "stale";
        case DepthSync::Result::Gap:            return "gap";
        case DepthSync::Result::SnapshotTooOld: return "snapshot-too-old";
        case DepthSync::Result::Synced:         return "synced";
    }
    return "?";
}

}  // namespace tb::md
