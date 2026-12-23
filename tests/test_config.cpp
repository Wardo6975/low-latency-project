#include <gtest/gtest.h>

#include <string>

#include "tb/config/config.hpp"
#include "tb/core/decimal.hpp"

using namespace tb;

namespace {

std::string make_config(const std::string& run, const std::string& extra = "") {
    return run + R"(
[venue]
name = "binance"
symbols = ["btcusdt", "ETHUSDT"]

[risk]
max_order_qty = "0.001"
max_order_notional = "100"
max_position = "0.005"
max_orders_per_sec = 5
price_collar_bps = 50
)" + extra;
}

const std::string kPaper = "[run]\nmode = \"paper\"\n";
const std::string kLive = "[run]\nmode = \"live\"\n";

}  // namespace

TEST(Config, ParsesValidPaperConfig) {
    const Config c = parse_config(make_config(kPaper, "[threads]\nstrategy = 3\n"));
    EXPECT_EQ(c.mode, Mode::Paper);
    EXPECT_EQ(c.environment, Environment::Testnet);  // default
    ASSERT_EQ(c.symbols.size(), 2u);
    EXPECT_EQ(c.symbols[0], "BTCUSDT");  // upper-cased
    EXPECT_EQ(c.risk.max_order_qty.raw, *parse_decimal("0.001"));
    EXPECT_EQ(c.risk.max_order_notional.raw, *parse_decimal("100"));
    EXPECT_EQ(c.risk.max_orders_per_sec, 5u);
    EXPECT_EQ(c.cpus.strategy, 3);
    EXPECT_EQ(c.cpus.gateway, -1);
}

TEST(Config, DefaultsToTestnetEndpoints) {
    const Config c = parse_config(make_config(kPaper));
    EXPECT_NE(c.endpoints().trade_ws.find("testnet"), std::string::npos);
}

TEST(Config, ProductionMustBeExplicit) {
    const Config c = parse_config(make_config("[run]\nmode=\"paper\"\nenvironment=\"production\"\n"));
    EXPECT_EQ(c.environment, Environment::Production);
    EXPECT_EQ(c.endpoints().trade_ws.find("testnet"), std::string::npos);
}

TEST(Config, RejectsSecrets) {
    for (const char* bad : {"api_key = \"x\"", "API_SECRET = \"x\"", "[auth]\npassword = \"x\"",
                            "[venue2]\nprivate_key_path = \"k.pem\""}) {
        EXPECT_THROW((void)parse_config(make_config(kPaper, std::string("\n") + bad + "\n")), ConfigError)
            << bad;
    }
}

TEST(Config, RejectsFloatDecimals) {
    std::string text = make_config(kPaper);
    text.replace(text.find("\"0.001\""), 7, "0.001");
    EXPECT_THROW((void)parse_config(text), ConfigError);
}

TEST(Config, RejectsMissingOrInvalidFields) {
    EXPECT_THROW((void)parse_config("[run]\nmode=\"paper\"\n"), ConfigError);       // no venue/risk
    EXPECT_THROW((void)parse_config(make_config("[run]\nmode=\"yolo\"\n")), ConfigError);
    EXPECT_THROW((void)parse_config(make_config("[run]\nmode=\"paper\"\nenvironment=\"mainnet\"\n")),
                 ConfigError);
    EXPECT_THROW((void)parse_config(make_config("[run]\nmode=\"replay\"\n")), ConfigError);  // no file
    EXPECT_THROW((void)parse_config("not = [valid toml"), ConfigError);

    std::string zero_limit = make_config(kPaper);
    zero_limit.replace(zero_limit.find("\"100\""), 5, "\"0\"");
    EXPECT_THROW((void)parse_config(zero_limit), ConfigError);
}

TEST(Safety, PaperAndReplayNeverNeedOptIn) {
    EXPECT_NO_THROW(enforce_safety(parse_config(make_config(kPaper)), nullptr));
}

TEST(Safety, LiveRequiresEnvOptIn) {
    const Config live = parse_config(make_config(kLive));
    EXPECT_THROW(enforce_safety(live, nullptr), SafetyError);
    EXPECT_THROW(enforce_safety(live, "0"), SafetyError);
    EXPECT_THROW(enforce_safety(live, "true"), SafetyError);
    EXPECT_NO_THROW(enforce_safety(live, "1"));
}
