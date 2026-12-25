#include <gtest/gtest.h>

#include <random>

#include "tb/config/config.hpp"
#include "tb/metrics/histogram.hpp"
#include "tb/net/url.hpp"

using tb::metrics::Histogram;
using tb::net::parse_url;

TEST(Url, ParsesStreamAndRestUrls) {
    auto u = parse_url("wss://stream.binance.com:9443/stream?streams=btcusdt@trade");
    ASSERT_TRUE(u);
    EXPECT_EQ(u->scheme, "wss");
    EXPECT_EQ(u->host, "stream.binance.com");
    EXPECT_EQ(u->port, "9443");
    EXPECT_EQ(u->target, "/stream?streams=btcusdt@trade");

    u = parse_url("https://api.binance.com/api/v3/depth?symbol=BTCUSDT&limit=1000");
    ASSERT_TRUE(u);
    EXPECT_EQ(u->port, "443");
    EXPECT_EQ(u->target, "/api/v3/depth?symbol=BTCUSDT&limit=1000");

    u = parse_url("https://example.com");
    ASSERT_TRUE(u);
    EXPECT_EQ(u->target, "/");
}

TEST(Url, RejectsUnencryptedAndMalformed) {
    for (const char* bad : {"http://api.binance.com/", "ws://x/", "api.binance.com", "https://",
                            "https://host:/x", "https://host:12a/"}) {
        EXPECT_FALSE(parse_url(bad)) << bad;
    }
}

TEST(Config, BinanceEndpointsAreTlsAndParse) {
    for (auto env : {tb::Environment::Testnet, tb::Environment::Production}) {
        const auto ep = tb::binance_endpoints(env);
        EXPECT_TRUE(parse_url(ep.rest));
        EXPECT_TRUE(parse_url(ep.market_ws + "/stream?streams=btcusdt@trade"));
        EXPECT_TRUE(parse_url(ep.trade_ws));
    }
}

TEST(Config, MarketDataSectionDefaultsAndOverrides) {
    const std::string base = R"(
[run]
mode = "paper"
environment = "testnet"
[venue]
name = "binance"
symbols = ["BTCUSDT"]
[risk]
max_order_qty = "0.001"
max_order_notional = "100"
max_position = "0.005"
max_orders_per_sec = 5
price_collar_bps = 50
)";
    auto c = tb::parse_config(base);
    EXPECT_EQ(c.market_data.environment, tb::Environment::Testnet);  // follows run.environment
    EXPECT_EQ(c.market_data.snapshot_limit, 1000u);

    c = tb::parse_config(base + "[market_data]\nenvironment=\"production\"\nsnapshot_limit=500\n"
                                "verify_every_s=10\ndepth_speed=\"1000ms\"\n");
    EXPECT_EQ(c.market_data.environment, tb::Environment::Production);
    EXPECT_EQ(c.environment, tb::Environment::Testnet);  // orders still testnet
    EXPECT_EQ(c.market_data.snapshot_limit, 500u);
    EXPECT_EQ(c.market_data.verify_every_s, 10u);
    EXPECT_FALSE(c.market_data.depth_100ms);

    EXPECT_THROW((void)tb::parse_config(base + "[market_data]\nsnapshot_limit=9000\n"), tb::ConfigError);
    EXPECT_THROW((void)tb::parse_config(base + "[market_data]\ndepth_speed=\"5ms\"\n"), tb::ConfigError);
}

TEST(Histogram, BucketBoundsContainValue) {
    std::mt19937_64 rng(7);
    for (int i = 0; i < 100'000; ++i) {
        const std::uint64_t v = rng() >> (rng() % 64);
        const auto idx = Histogram::index(v);
        EXPECT_LE(v, Histogram::upper_bound(idx)) << v;
        if (idx > 0) EXPECT_GT(v, Histogram::upper_bound(idx - 1)) << v;
    }
}

TEST(Histogram, PercentilesWithinRelativeError) {
    Histogram h;
    for (std::uint64_t v = 1; v <= 10'000; ++v) h.record(v);
    EXPECT_EQ(h.count(), 10'000u);
    EXPECT_EQ(h.min(), 1u);
    EXPECT_EQ(h.max(), 10'000u);
    EXPECT_NEAR(static_cast<double>(h.percentile(50)), 5000.0, 5000.0 * 0.07);
    EXPECT_NEAR(static_cast<double>(h.percentile(99)), 9900.0, 9900.0 * 0.07);
    EXPECT_EQ(h.percentile(100), 10'000u);
    EXPECT_NEAR(h.mean(), 5000.5, 1e-9);
}

TEST(Histogram, EmptyIsZero) {
    Histogram h;
    EXPECT_EQ(h.percentile(99), 0u);
    EXPECT_EQ(h.min(), 0u);
}
