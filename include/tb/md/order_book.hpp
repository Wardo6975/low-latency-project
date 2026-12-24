#pragma once
// L2 (price-level) order book.
//
// Each side is a flat, contiguous vector sorted from WORST to BEST price,
// so the best level is at the back. Almost all market activity happens near
// the top of the book, and inserting/erasing near the end of a vector only
// shifts the few elements after it — far cheaper than a std::map's node
// allocation and pointer chasing. Lookups are a binary search over
// contiguous memory, which is cache friendly.
//
// Capacity is reserved up front, so steady-state updates do not allocate.

#include <cstddef>
#include <span>
#include <vector>

#include "tb/core/types.hpp"

namespace tb::md {

struct Level {
    Price px;
    Qty qty;
    friend bool operator==(const Level&, const Level&) = default;
};

class BookSide {
public:
    BookSide(Side side, std::size_t reserve);

    // Sets the absolute quantity at a price. qty == 0 removes the level
    // (removing a level that does not exist is a no-op, per Binance rules).
    void set(Price px, Qty qty);

    void clear() noexcept { levels_.clear(); }

    [[nodiscard]] std::size_t size() const noexcept { return levels_.size(); }
    [[nodiscard]] bool empty() const noexcept { return levels_.empty(); }

    // i = 0 is the best level. Precondition: i < size().
    [[nodiscard]] const Level& level(std::size_t i) const noexcept {
        return levels_[levels_.size() - 1 - i];
    }
    [[nodiscard]] const Level* best() const noexcept {
        return levels_.empty() ? nullptr : &levels_.back();
    }

    // Quantity at an exact price, zero if absent.
    [[nodiscard]] Qty qty_at(Price px) const noexcept;

    [[nodiscard]] Side side() const noexcept { return side_; }

private:
    // "a is worse than b" for this side: lower for bids, higher for asks.
    [[nodiscard]] bool worse(Price a, Price b) const noexcept {
        return side_ == Side::Buy ? a < b : a > b;
    }
    [[nodiscard]] std::vector<Level>::const_iterator find_pos(Price px) const noexcept;

    Side side_;
    std::vector<Level> levels_;  // sorted worst → best
};

class OrderBook {
public:
    explicit OrderBook(Symbol symbol, std::size_t reserve_per_side = 8192);

    void apply(Side side, Price px, Qty qty) { side_of(side).set(px, qty); }

    // Replaces the whole book. Levels may be in any order.
    void load(std::span<const Level> bids, std::span<const Level> asks, SeqNo update_id);
    void clear() noexcept;

    [[nodiscard]] const BookSide& bids() const noexcept { return bids_; }
    [[nodiscard]] const BookSide& asks() const noexcept { return asks_; }
    [[nodiscard]] const BookSide& side(Side s) const noexcept { return s == Side::Buy ? bids_ : asks_; }

    [[nodiscard]] const Level* best_bid() const noexcept { return bids_.best(); }
    [[nodiscard]] const Level* best_ask() const noexcept { return asks_.best(); }

    // True if best bid >= best ask — an invalid state for a synced book.
    [[nodiscard]] bool crossed() const noexcept;

    [[nodiscard]] SeqNo update_id() const noexcept { return update_id_; }
    void set_update_id(SeqNo id) noexcept { update_id_ = id; }

    [[nodiscard]] const Symbol& symbol() const noexcept { return symbol_; }

private:
    BookSide& side_of(Side s) noexcept { return s == Side::Buy ? bids_ : asks_; }

    Symbol symbol_;
    BookSide bids_;
    BookSide asks_;
    SeqNo update_id_{0};
};

}  // namespace tb::md
