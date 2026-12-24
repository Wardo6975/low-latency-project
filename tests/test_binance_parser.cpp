#include <gtest/gtest.h>

#include "tb/core/decimal.hpp"
#include "tb/md/binance_parser.hpp"

using namespace tb;
using namespace tb::md;

namespace {

// Shapes taken from Binance's documented payloads.
constexpr std::string_view kDepth =
    R"({"stream":"btcusdt@depth@100ms","data":{"e":"depthUpdate","E":1766000000123,)"
    R"("s":"BTCUSDT","U":157,"u":160,"b":[["47211.38000000","6.28776000"],["47211.00000000","0.00000000"]],)"
    R"("a":[["47211.39000000","0.50859000"]]}})";

constexpr std::string_view kTrade =
    R"({"stream":"btcusdt@trade","data":{"e":"trade","E":1766000000456,"s":"BTCUSDT","t":12345,)"
    R"("p":"47211.39000000","q":"0.01000000","T":1766000000455,"m":true,"M":true}})";

}  // namespace

TEST(BinanceParser, DecodesDepthUpdate) {
    BinanceParser p;
    ASSERT_EQ(p.parse(kDepth), MsgType::Depth) << p.error();
    const auto& d = p.depth();
    EXPECT_EQ(d.symbol.view(), "BTCUSDT");
    EXPECT_EQ(d.event_time_ms, 1766000000123);
    EXPECT_EQ(d.first_id, 157u);
    EXPECT_EQ(d.last_id, 160u);
    ASSERT_EQ(d.bids.size(), 2u);
    EXPECT_EQ(d.bids[0].px, *parse_price("47211.38"));
    EXPECT_EQ(d.bids[0].qty, *parse_qty("6.28776"));
    EXPECT_TRUE(d.bids[1].qty.is_zero());  // removal
    ASSERT_EQ(d.asks.size(), 1u);
    EXPECT_EQ(d.asks[0].px, *parse_price("47211.39"));
}

TEST(BinanceParser, DecodesTrade) {
    BinanceParser p;
    ASSERT_EQ(p.parse(kTrade), MsgType::Trade) << p.error();
    const auto& t = p.trade();
    EXPECT_EQ(t.symbol.view(), "BTCUSDT");
    EXPECT_EQ(t.trade_id, 12345u);
    EXPECT_EQ(t.px, *parse_price("47211.39"));
    EXPECT_EQ(t.qty, *parse_qty("0.01"));
    EXPECT_EQ(t.trade_time_ms, 1766000000455);
    EXPECT_TRUE(t.buyer_is_maker);
}

TEST(BinanceParser, ToleratesFieldReordering) {
    BinanceParser p;
    constexpr std::string_view reordered =
        R"({"data":{"a":[],"b":[["1.0","2.0"]],"u":9,"U":8,"s":"ETHUSDT","E":1,"e":"depthUpdate"},"stream":"x"})";
    ASSERT_EQ(p.parse(reordered), MsgType::Depth) << p.error();
    EXPECT_EQ(p.depth().symbol.view(), "ETHUSDT");
    EXPECT_EQ(p.depth().first_id, 8u);
    EXPECT_EQ(p.depth().bids.size(), 1u);
}

TEST(BinanceParser, ReusesBuffersAcrossMessages) {
    BinanceParser p;
    ASSERT_EQ(p.parse(kDepth), MsgType::Depth);
    constexpr std::string_view small =
        R"({"stream":"s","data":{"e":"depthUpdate","E":2,"s":"BTCUSDT","U":161,"u":161,"b":[],"a":[]}})";
    ASSERT_EQ(p.parse(small), MsgType::Depth);
    EXPECT_TRUE(p.depth().bids.empty());  // previous levels cleared
    EXPECT_EQ(p.depth().first_id, 161u);
}

TEST(BinanceParser, ClassifiesControlAndUnknown) {
    BinanceParser p;
    EXPECT_EQ(p.parse(R"({"result":null,"id":1})"), MsgType::Control);
    EXPECT_EQ(p.parse(R"({"stream":"x","data":{"e":"kline","E":1}})"), MsgType::Unknown);
}

TEST(BinanceParser, RejectsMalformed) {
    BinanceParser p;
    for (std::string_view bad : {
             std::string_view("not json"),
             std::string_view("[1,2]"),
             std::string_view(R"({"stream":"x","data":{"E":1}})"),
             std::string_view(R"({"stream":"x","data":{"e":"depthUpdate","E":1,"s":"X","U":1,"u":2,"b":[["1"]],"a":[]}})"),
             std::string_view(R"({"stream":"x","data":{"e":"depthUpdate","E":1,"s":"X","U":1,"u":2,"b":[["abc","1"]],"a":[]}})"),
             std::string_view(R"({"stream":"x","data":{"e":"trade","E":1,"s":"X"}})"),
         }) {
        EXPECT_EQ(p.parse(bad), MsgType::Error) << bad;
        EXPECT_FALSE(p.error().empty());
    }
}

TEST(BinanceParser, DecodesRestSnapshot) {
    BinanceParser p;
    DepthSnapshot s;
    ASSERT_TRUE(p.parse_snapshot(
        R"({"lastUpdateId":1027024,"bids":[["4.00000000","431.00000000"]],"asks":[["4.00000200","12.00000000"],["4.1","1"]]})",
        s))
        << p.error();
    EXPECT_EQ(s.last_update_id, 1027024u);
    ASSERT_EQ(s.bids.size(), 1u);
    ASSERT_EQ(s.asks.size(), 2u);
    EXPECT_EQ(s.asks[0].px, *parse_price("4.000002"));
}

TEST(BinanceParser, SnapshotErrorResponseIsRejected) {
    BinanceParser p;
    DepthSnapshot s;
    EXPECT_FALSE(p.parse_snapshot(R"({"code":-1121,"msg":"Invalid symbol."})", s));
}
