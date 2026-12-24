#include <gtest/gtest.h>

#include "tb/md/book_check.hpp"
#include "tb/md/depth_sync.hpp"

using namespace tb;
using namespace tb::md;
using R = DepthSync::Result;

namespace {

Level L(std::int64_t px, std::int64_t qty) { return {Price::from_units(px), Qty::from_units(qty)}; }

DepthUpdate upd(SeqNo U, SeqNo u, std::vector<Level> bids = {}, std::vector<Level> asks = {}) {
    DepthUpdate d;
    d.symbol = Symbol("BTCUSDT");
    d.first_id = U;
    d.last_id = u;
    d.bids = std::move(bids);
    d.asks = std::move(asks);
    return d;
}

DepthSnapshot snap(SeqNo id) {
    DepthSnapshot s;
    s.last_update_id = id;
    s.bids = {L(100, 1), L(99, 2)};
    s.asks = {L(101, 3), L(102, 4)};
    return s;
}

struct Fixture : ::testing::Test {
    OrderBook book{Symbol("BTCUSDT"), 64};
    DepthSync sync{book};
};

}  // namespace

TEST_F(Fixture, BuffersUntilSnapshot) {
    EXPECT_FALSE(sync.wants_snapshot());
    EXPECT_EQ(sync.on_update(upd(10, 12)), R::Buffered);
    EXPECT_TRUE(sync.wants_snapshot());
    EXPECT_EQ(sync.buffered(), 1u);
    EXPECT_FALSE(sync.synced());
}

TEST_F(Fixture, SnapshotTooOldKeepsBuffering) {
    (void)sync.on_update(upd(10, 12));
    EXPECT_EQ(sync.on_snapshot(snap(8)), R::SnapshotTooOld);  // id 9 would be missing
    EXPECT_FALSE(sync.synced());
    EXPECT_EQ(sync.buffered(), 1u);
    EXPECT_EQ(sync.stats().snapshots_too_old, 1u);
}

TEST_F(Fixture, DropsCoveredEventsAndAppliesStraddling) {
    (void)sync.on_update(upd(10, 12, {L(100, 7)}));   // fully covered by snapshot 15
    (void)sync.on_update(upd(13, 15, {L(100, 8)}));   // fully covered
    (void)sync.on_update(upd(16, 18, {L(98, 5)}));    // first live: U=16 == 15+1
    (void)sync.on_update(upd(19, 20, {}, {L(101, 0)}));

    EXPECT_EQ(sync.on_snapshot(snap(15)), R::Synced);
    EXPECT_TRUE(sync.synced());
    EXPECT_EQ(book.update_id(), 20u);
    EXPECT_EQ(book.bids().qty_at(Price::from_units(100)), Qty::from_units(1));  // from snapshot, not 7/8
    EXPECT_EQ(book.bids().qty_at(Price::from_units(98)), Qty::from_units(5));
    EXPECT_EQ(book.best_ask()->px, Price::from_units(102));  // 101 removed
    EXPECT_EQ(sync.buffered(), 0u);
}

TEST_F(Fixture, StraddlingEventMayStartBeforeSnapshot) {
    (void)sync.on_update(upd(10, 20, {L(97, 1)}));  // [10,20] contains 15+1
    EXPECT_EQ(sync.on_snapshot(snap(15)), R::Synced);
    EXPECT_EQ(book.update_id(), 20u);
}

TEST_F(Fixture, GapBetweenSnapshotAndFirstEvent) {
    (void)sync.on_update(upd(10, 12));
    (void)sync.on_update(upd(18, 20));  // after snapshot 15, event 16 is missing
    EXPECT_EQ(sync.on_snapshot(snap(15)), R::Gap);
    EXPECT_FALSE(sync.synced());
    EXPECT_TRUE(book.bids().empty());
    EXPECT_EQ(sync.stats().gaps, 1u);
}

TEST_F(Fixture, SnapshotWithEmptyBufferIsAccepted) {
    EXPECT_EQ(sync.on_snapshot(snap(15)), R::Synced);
    // The next live event must still connect, or it is a gap.
    EXPECT_EQ(sync.on_update(upd(14, 15)), R::Stale);
    EXPECT_EQ(sync.on_update(upd(16, 16)), R::Applied);
}

TEST_F(Fixture, LiveUpdateRules) {
    (void)sync.on_update(upd(16, 16));
    ASSERT_EQ(sync.on_snapshot(snap(15)), R::Synced);
    ASSERT_EQ(book.update_id(), 16u);

    EXPECT_EQ(sync.on_update(upd(10, 16)), R::Stale);    // u <= local
    EXPECT_EQ(sync.on_update(upd(17, 19, {L(100, 9)})), R::Applied);
    EXPECT_EQ(book.update_id(), 19u);
    EXPECT_EQ(book.best_bid()->qty, Qty::from_units(9));

    EXPECT_EQ(sync.on_update(upd(21, 22)), R::Gap);      // 20 missing
    EXPECT_FALSE(sync.synced());
    EXPECT_TRUE(book.bids().empty());

    // After a gap we buffer again and can resync.
    EXPECT_EQ(sync.on_update(upd(23, 24)), R::Buffered);
    EXPECT_TRUE(sync.wants_snapshot());
}

TEST_F(Fixture, BufferIsBounded) {
    OrderBook b2(Symbol("X"), 8);
    DepthSync small(b2, 3);
    for (SeqNo i = 1; i <= 4; ++i) (void)small.on_update(upd(i, i));
    EXPECT_EQ(small.buffered(), 1u);
    EXPECT_EQ(small.stats().buffer_overflows, 1u);
}

// ---------------------------------------------------------------- book check

TEST(BookCheck, IdenticalBookPasses) {
    OrderBook b(Symbol("X"), 16);
    const DepthSnapshot s = snap(15);
    b.load(s.bids, s.asks, 15);
    const auto r = compare_with_snapshot(b, s, nullptr, 100);
    EXPECT_TRUE(r.ok());
    EXPECT_EQ(r.compared, 4u);
}

TEST(BookCheck, DifferenceExplainedByStraddlingEvent) {
    OrderBook b(Symbol("X"), 16);
    const DepthSnapshot s = snap(15);
    b.load(s.bids, s.asks, 15);
    const DepthUpdate straddle = upd(14, 17, {L(100, 5), L(98, 1)}, {L(101, 0)});
    for (const auto& l : straddle.bids) b.apply(Side::Buy, l.px, l.qty);
    for (const auto& l : straddle.asks) b.apply(Side::Sell, l.px, l.qty);

    const auto r = compare_with_snapshot(b, s, &straddle, 100);
    EXPECT_TRUE(r.ok()) << r.first_mismatch;
    EXPECT_EQ(r.explained, 2u);  // bid 100 qty changed, ask 101 removed (98 is out of range)
}

TEST(BookCheck, UnexplainedDifferenceFails) {
    OrderBook b(Symbol("X"), 16);
    const DepthSnapshot s = snap(15);
    b.load(s.bids, s.asks, 15);
    b.apply(Side::Sell, Price::from_units(102), Qty::from_units(40));  // corrupted
    b.apply(Side::Buy, Price::from_units(99) + Price::from_raw(1), Qty::from_units(1));  // phantom

    const auto r = compare_with_snapshot(b, s, nullptr, 100);
    EXPECT_FALSE(r.ok());
    EXPECT_EQ(r.mismatches, 2u);
    EXPECT_FALSE(r.first_mismatch.empty());
}

TEST_F(Fixture, ContiguousSnapshotIsNotTooOld) {
    (void)sync.on_update(upd(10, 12));
    EXPECT_EQ(sync.on_snapshot(snap(9)), R::Synced);  // 9 + 1 == U: nothing missing
    EXPECT_EQ(book.update_id(), 12u);
}
