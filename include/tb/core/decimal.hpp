#pragma once
// Exact decimal-string <-> fixed-point conversion. Exchanges send prices as
// strings ("27123.45000000"); parsing them via double would lose precision.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "tb/core/types.hpp"

namespace tb {

// Parses "[-]digits[.digits]" into a value scaled by kScale.
// Returns nullopt on malformed input, overflow, or more than kDecimals
// significant fractional digits (trailing zeros beyond that are accepted).
[[nodiscard]] std::optional<std::int64_t> parse_decimal(std::string_view s) noexcept;

[[nodiscard]] inline std::optional<Price> parse_price(std::string_view s) noexcept {
    if (auto r = parse_decimal(s)) return Price::from_raw(*r);
    return std::nullopt;
}

[[nodiscard]] inline std::optional<Qty> parse_qty(std::string_view s) noexcept {
    if (auto r = parse_decimal(s)) return Qty::from_raw(*r);
    return std::nullopt;
}

// Formats a scaled value with trailing zeros trimmed ("1.5", "100", "0.00000001").
// Not for the hot path (allocates).
[[nodiscard]] std::string format_decimal(std::int64_t raw);

}  // namespace tb
