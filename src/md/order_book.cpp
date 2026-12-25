#include "tb/md/order_book.hpp"

#include <algorithm>

namespace tb::md {

BookSide::BookSide(Side side, std::size_t reserve) : side_(side) { levels_.reserve(reserve); }

std::vector<Level>::const_iterator BookSide::find_pos(Price px) const noexcept {
    // First level that is not worse than px (i.e. equal to or better).
    return std::lower_bound(levels_.begin(), levels_.end(), px,
                            [this](const Level& l, Price p) { return worse(l.px, p); });
}

void BookSide::set(Price px, Qty qty) {
    const auto cit = find_pos(px);
    const auto it = levels_.begin() + (cit - levels_.cbegin());
    const bool exists = it != levels_.end() && it->px == px;

    if (qty.is_zero()) {
        if (exists) levels_.erase(it);
        return;
    }
    if (exists) {
        it->qty = qty;
    } else {
        levels_.insert(it, Level{px, qty});
    }
}

Qty BookSide::qty_at(Price px) const noexcept {
    const auto it = find_pos(px);
    return (it != levels_.end() && it->px == px) ? it->qty : Qty{};
}

OrderBook::OrderBook(Symbol symbol, std::size_t reserve_per_side)
    : symbol_(symbol), bids_(Side::Buy, reserve_per_side), asks_(Side::Sell, reserve_per_side) {}

void OrderBook::load(std::span<const Level> bids, std::span<const Level> asks, SeqNo update_id) {
    clear();
    for (const auto& l : bids) bids_.set(l.px, l.qty);
    for (const auto& l : asks) asks_.set(l.px, l.qty);
    update_id_ = update_id;
}

void OrderBook::clear() noexcept {
    bids_.clear();
    asks_.clear();
    update_id_ = 0;
}

bool OrderBook::crossed() const noexcept {
    const Level* b = bids_.best();
    const Level* a = asks_.best();
    return b != nullptr && a != nullptr && b->px >= a->px;
}

}  // namespace tb::md
