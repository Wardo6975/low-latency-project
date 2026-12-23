#include <gtest/gtest.h>

#include <limits>

#include "tb/core/decimal.hpp"
#include "tb/core/types.hpp"

using namespace tb;

TEST(Decimal, ParsesTypicalExchangeStrings) {
    EXPECT_EQ(parse_decimal("27123.45000000"), 2'712'345'000'000LL);
    EXPECT_EQ(parse_decimal("0.00000001"), 1);
    EXPECT_EQ(parse_decimal("1"), kScale);
    EXPECT_EQ(parse_decimal("1."), kScale);
    EXPECT_EQ(parse_decimal(".5"), kScale / 2);
    EXPECT_EQ(parse_decimal("-2.5"), -(kScale * 5 / 2));
    EXPECT_EQ(parse_decimal("+3"), 3 * kScale);
    EXPECT_EQ(parse_decimal("0"), 0);
}

TEST(Decimal, AcceptsTrailingZerosBeyondPrecision) {
    EXPECT_EQ(parse_decimal("1.0000000000000"), kScale);
}

TEST(Decimal, RejectsPrecisionLoss) {
    EXPECT_FALSE(parse_decimal("0.000000001"));  // 9th significant decimal
}

TEST(Decimal, RejectsMalformed) {
    for (const char* s : {"", "-", ".", "1.2.3", "abc", "1e5", "1,5", " 1", "1 "}) {
        EXPECT_FALSE(parse_decimal(s)) << "input: '" << s << "'";
    }
}

TEST(Decimal, DetectsOverflow) {
    // int64 max is ~9.22e18 raw → ~92'233'720'368 whole units.
    EXPECT_TRUE(parse_decimal("92233720368"));
    EXPECT_FALSE(parse_decimal("92233720369"));
    EXPECT_FALSE(parse_decimal("99999999999999999999999"));
}

TEST(Decimal, HandlesInt64Min) {
    EXPECT_EQ(parse_decimal("-92233720368.54775808"), std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(format_decimal(std::numeric_limits<std::int64_t>::min()), "-92233720368.54775808");
}

TEST(Decimal, FormatsTrimmed) {
    EXPECT_EQ(format_decimal(kScale), "1");
    EXPECT_EQ(format_decimal(kScale + kScale / 2), "1.5");
    EXPECT_EQ(format_decimal(1), "0.00000001");
    EXPECT_EQ(format_decimal(-kScale / 4), "-0.25");
    EXPECT_EQ(format_decimal(0), "0");
}

TEST(Decimal, RoundTrips) {
    for (const char* s : {"27123.45", "0.001", "100", "-0.00000001"}) {
        const auto v = parse_decimal(s);
        ASSERT_TRUE(v);
        EXPECT_EQ(format_decimal(*v), s);
    }
}

TEST(Types, NotionalUses128BitIntermediate) {
    const Price p = *parse_price("100000");   // 1e5
    const Qty q = *parse_qty("1000");         // 1e3
    EXPECT_EQ(notional(p, q).raw, 100'000'000LL * kScale);
    EXPECT_EQ(notional(*parse_price("27000.5"), *parse_qty("0.002")).raw, *parse_decimal("54.001"));
}

TEST(Types, FixedArithmeticAndOrdering) {
    const Price a = Price::from_units(10);
    const Price b = *parse_price("10.5");
    EXPECT_LT(a, b);
    EXPECT_EQ((b - a).raw, kScale / 2);
    EXPECT_EQ(opposite(Side::Buy), Side::Sell);
}

TEST(Types, SymbolIsPodAndTruncates) {
    static_assert(std::is_trivially_copyable_v<Symbol>);
    EXPECT_EQ(Symbol("BTCUSDT").view(), "BTCUSDT");
    EXPECT_EQ(Symbol("ABCDEFGHIJKLMNOPQRSTUVWXYZ").view().size(), Symbol::kMax);
    EXPECT_EQ(Symbol("ETHUSDT"), Symbol("ETHUSDT"));
}
