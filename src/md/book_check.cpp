#include "tb/md/book_check.hpp"

#include <algorithm>
#include <vector>

#include "tb/core/decimal.hpp"

namespace tb::md {
namespace {

bool in_levels(const std::vector<Level>& levels, Price px) {
    return std::any_of(levels.begin(), levels.end(), [px](const Level& l) { return l.px == px; });
}

// "a is at least as good as b" on this side.
bool at_least_as_good(Side s, Price a, Price b) { return s == Side::Buy ? a >= b : a <= b; }

void check_side(Side side, const BookSide& local, const std::vector<Level>& snap_side,
                const std::vector<Level>* straddle_side, std::size_t depth, BookCheckResult& r) {
    const std::size_t n = std::min(depth, snap_side.size());
    if (n == 0) return;

    auto note = [&](Price px, Qty want, Qty got) {
        if (straddle_side != nullptr && in_levels(*straddle_side, px)) {
            ++r.explained;
            return;
        }
        if (r.mismatches++ == 0) {
            r.first_mismatch = std::string(to_string(side)) + " " + format_decimal(px.raw) +
                               ": snapshot=" + format_decimal(want.raw) +
                               " local=" + format_decimal(got.raw);
        }
    };

    // 1) Every snapshot level in range must exist locally with the same qty.
    for (std::size_t i = 0; i < n; ++i) {
        const Level& s = snap_side[i];
        ++r.compared;
        const Qty got = local.qty_at(s.px);
        if (got != s.qty) note(s.px, s.qty, got);
    }

    // 2) Every local level within the compared price range must be in the snapshot.
    const Price worst = snap_side[n - 1].px;
    std::vector<Price> snap_prices;
    snap_prices.reserve(n);
    for (std::size_t i = 0; i < n; ++i) snap_prices.push_back(snap_side[i].px);
    std::sort(snap_prices.begin(), snap_prices.end());

    for (std::size_t i = 0; i < local.size(); ++i) {
        const Level& l = local.level(i);
        if (!at_least_as_good(side, l.px, worst)) break;  // left the compared range
        if (!std::binary_search(snap_prices.begin(), snap_prices.end(), l.px)) {
            ++r.compared;
            note(l.px, Qty{}, l.qty);
        }
    }
}

}  // namespace

BookCheckResult compare_with_snapshot(const OrderBook& book, const DepthSnapshot& snap,
                                      const DepthUpdate* straddle, std::size_t depth) {
    BookCheckResult r;
    check_side(Side::Buy, book.bids(), snap.bids, straddle ? &straddle->bids : nullptr, depth, r);
    check_side(Side::Sell, book.asks(), snap.asks, straddle ? &straddle->asks : nullptr, depth, r);
    return r;
}

}  // namespace tb::md
