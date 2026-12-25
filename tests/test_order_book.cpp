#include <gtest/gtest.h>

#include <map>
#include <random>

#include "tb/core/decimal.hpp"
#include "tb/md/order_book.hpp"

using namespace tb;
using namespace tb::md;

namespace {
Price P(const char* s) { return *parse_price(s); }
Qty Q(const char* s) { return *parse_qty(s); }
}  // namespace

TEST(OrderBook, BestLevelsAndOrdering) {
    OrderBook b(Symbol("BTCUSDT"), 16);
    b.apply(Side::Buy, P("100"), Q("1"));
    b.apply(Side::Buy, P("101"), Q("2"));
    b.apply(Side::Buy, P("99"), Q("3"));
    b.apply(Side::Sell, P("103"), Q("4"));
    b.apply(Side::Sell, P("102"), Q("5"));

    ASSERT_NE(b.best_bid(), nullptr);
    EXPECT_EQ(b.best_bid()->px, P("101"));
    EXPECT_EQ(b.best_ask()->px, P("102"));
    EXPECT_EQ(b.bids().level(1).px, P("100"));
    EXPECT_EQ(b.bids().level(2).px, P("99"));
    EXPECT_EQ(b.asks().level(1).px, P("103"));
    EXPECT_FALSE(b.crossed());
}

TEST(OrderBook, QuantityIsAbsoluteAndZeroRemoves) {
    OrderBook b(Symbol("X"), 16);
    b.apply(Side::Buy, P("100"), Q("1"));
    b.apply(Side::Buy, P("100"), Q("5"));  // replace, not add
    EXPECT_EQ(b.bids().qty_at(P("100")), Q("5"));
    EXPECT_EQ(b.bids().size(), 1u);

    b.apply(Side::Buy, P("100"), Q("0"));
    EXPECT_TRUE(b.bids().empty());
    EXPECT_EQ(b.best_bid(), nullptr);

    b.apply(Side::Sell, P("200"), Q("0"));  // removing a missing level is a no-op
    EXPECT_TRUE(b.asks().empty());
}

TEST(OrderBook, DetectsCrossedBook) {
    OrderBook b(Symbol("X"), 16);
    b.apply(Side::Buy, P("101"), Q("1"));
    b.apply(Side::Sell, P("101"), Q("1"));
    EXPECT_TRUE(b.crossed());
}

TEST(OrderBook, LoadReplacesEverything) {
    OrderBook b(Symbol("X"), 16);
    b.apply(Side::Buy, P("1"), Q("1"));
    const std::vector<Level> bids{{P("10"), Q("1")}, {P("9"), Q("2")}};
    const std::vector<Level> asks{{P("11"), Q("3")}};
    b.load(bids, asks, 42);
    EXPECT_EQ(b.update_id(), 42u);
    EXPECT_EQ(b.bids().size(), 2u);
    EXPECT_EQ(b.bids().qty_at(P("1")), Qty{});
    EXPECT_EQ(b.best_ask()->qty, Q("3"));
}

// Property test: the flat-vector book must behave exactly like std::map.
TEST(OrderBook, MatchesReferenceModelUnderRandomUpdates) {
    OrderBook b(Symbol("X"), 64);
    std::map<std::int64_t, std::int64_t, std::greater<>> ref_bids;
    std::map<std::int64_t, std::int64_t> ref_asks;
    std::mt19937_64 rng(12345);

    for (int i = 0; i < 200'000; ++i) {
        const Side side = (rng() & 1) ? Side::Buy : Side::Sell;
        const std::int64_t px = side == Side::Buy ? 900 + static_cast<std::int64_t>(rng() % 100)
                                                  : 1000 + static_cast<std::int64_t>(rng() % 100);
        const std::int64_t qty = (rng() % 4 == 0) ? 0 : 1 + static_cast<std::int64_t>(rng() % 1000);
        b.apply(side, Price::from_units(px), Qty::from_raw(qty));
        if (side == Side::Buy) {
            if (qty == 0) ref_bids.erase(px); else ref_bids[px] = qty;
        } else {
            if (qty == 0) ref_asks.erase(px); else ref_asks[px] = qty;
        }
    }

    ASSERT_EQ(b.bids().size(), ref_bids.size());
    ASSERT_EQ(b.asks().size(), ref_asks.size());
    std::size_t i = 0;
    for (const auto& [px, qty] : ref_bids) {
        EXPECT_EQ(b.bids().level(i).px, Price::from_units(px));
        EXPECT_EQ(b.bids().level(i).qty.raw, qty);
        ++i;
    }
    i = 0;
    for (const auto& [px, qty] : ref_asks) {
        EXPECT_EQ(b.asks().level(i).px, Price::from_units(px));
        EXPECT_EQ(b.asks().level(i).qty.raw, qty);
        ++i;
    }
}
