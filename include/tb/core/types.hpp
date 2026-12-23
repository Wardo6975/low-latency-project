#pragma once
// Core value types. Prices and quantities are fixed-point int64 so that
// arithmetic is exact and comparisons are a single integer compare —
// never use double for money on the hot path.

#include <algorithm>
#include <compare>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace tb {

// 8 decimal places matches Binance's precision for prices and quantities.
inline constexpr int kDecimals = 8;
inline constexpr std::int64_t kScale = 100'000'000;

// Strongly-typed fixed-point wrapper so Price and Qty can't be mixed up.
template <typename Tag>
struct Fixed {
    std::int64_t raw{0};  // value * kScale

    static constexpr Fixed from_raw(std::int64_t r) noexcept { return Fixed{r}; }
    static constexpr Fixed from_units(std::int64_t whole) noexcept { return Fixed{whole * kScale}; }

    // For display / analytics only. Never round-trip through this.
    [[nodiscard]] constexpr double to_double() const noexcept {
        return static_cast<double>(raw) / static_cast<double>(kScale);
    }

    constexpr auto operator<=>(const Fixed&) const noexcept = default;
    constexpr Fixed operator+(Fixed o) const noexcept { return Fixed{raw + o.raw}; }
    constexpr Fixed operator-(Fixed o) const noexcept { return Fixed{raw - o.raw}; }
    constexpr Fixed operator-() const noexcept { return Fixed{-raw}; }
    constexpr Fixed& operator+=(Fixed o) noexcept { raw += o.raw; return *this; }
    constexpr Fixed& operator-=(Fixed o) noexcept { raw -= o.raw; return *this; }
    [[nodiscard]] constexpr bool is_zero() const noexcept { return raw == 0; }
};

struct PriceTag {};
struct QtyTag {};
using Price = Fixed<PriceTag>;
using Qty = Fixed<QtyTag>;

// Notional = price * qty, still scaled by kScale. Uses 128-bit intermediate
// so that e.g. 100'000 USDT * 1'000 BTC does not overflow.
struct Notional {
    std::int64_t raw{0};
    constexpr auto operator<=>(const Notional&) const noexcept = default;
    [[nodiscard]] constexpr double to_double() const noexcept {
        return static_cast<double>(raw) / static_cast<double>(kScale);
    }
};

[[nodiscard]] constexpr Notional notional(Price p, Qty q) noexcept {
    const __int128 prod = static_cast<__int128>(p.raw) * q.raw;
    return Notional{static_cast<std::int64_t>(prod / kScale)};
}

enum class Side : std::uint8_t { Buy = 0, Sell = 1 };

[[nodiscard]] constexpr Side opposite(Side s) noexcept {
    return s == Side::Buy ? Side::Sell : Side::Buy;
}

[[nodiscard]] constexpr std::string_view to_string(Side s) noexcept {
    return s == Side::Buy ? "BUY" : "SELL";
}

enum class OrderType : std::uint8_t { Limit, LimitMaker, Market };
enum class TimeInForce : std::uint8_t { GTC, IOC, FOK };

using OrderId = std::uint64_t;   // our client order id
using SeqNo = std::uint64_t;     // exchange sequence / update id
using Nanos = std::int64_t;      // nanoseconds

// Fixed-size, trivially-copyable symbol so messages stay POD.
struct Symbol {
    static constexpr std::size_t kMax = 15;
    char data[kMax + 1]{};

    constexpr Symbol() = default;
    explicit Symbol(std::string_view s) noexcept {
        const auto n = std::min(s.size(), kMax);
        std::memcpy(data, s.data(), n);
        data[n] = '\0';
    }
    [[nodiscard]] std::string_view view() const noexcept { return {data}; }
    friend bool operator==(const Symbol& a, const Symbol& b) noexcept {
        return std::memcmp(a.data, b.data, sizeof(a.data)) == 0;
    }
};

}  // namespace tb
