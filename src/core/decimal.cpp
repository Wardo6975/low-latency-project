#include "tb/core/decimal.hpp"

#include <limits>

namespace tb {

std::optional<std::int64_t> parse_decimal(std::string_view s) noexcept {
    if (s.empty()) return std::nullopt;

    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '-' || s[0] == '+') {
        neg = (s[0] == '-');
        i = 1;
    }
    if (i == s.size()) return std::nullopt;

    // Accumulate as a non-negative magnitude, checking overflow against
    // the int64 limit (one larger for negatives).
    const std::uint64_t limit =
        neg ? static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1
            : static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());

    std::uint64_t value = 0;
    bool any_digit = false;
    bool seen_dot = false;
    int frac_digits = 0;

    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '.') {
            if (seen_dot) return std::nullopt;
            seen_dot = true;
            continue;
        }
        if (c < '0' || c > '9') return std::nullopt;
        any_digit = true;
        const auto d = static_cast<std::uint64_t>(c - '0');

        if (seen_dot) {
            if (frac_digits == kDecimals) {
                // Beyond our precision: only zeros are allowed.
                if (d != 0) return std::nullopt;
                continue;
            }
            ++frac_digits;
        }
        if (value > (limit - d) / 10) return std::nullopt;
        value = value * 10 + d;
    }
    if (!any_digit) return std::nullopt;

    // Scale up the remaining fractional places.
    for (; frac_digits < kDecimals; ++frac_digits) {
        if (value > limit / 10) return std::nullopt;
        value *= 10;
    }

    if (neg) {
        // -(2^63) is representable; compute without signed overflow.
        return value == limit ? std::numeric_limits<std::int64_t>::min()
                              : -static_cast<std::int64_t>(value);
    }
    return static_cast<std::int64_t>(value);
}

std::string format_decimal(std::int64_t raw) {
    const bool neg = raw < 0;
    // Work in unsigned to handle INT64_MIN.
    const std::uint64_t mag = neg ? (~static_cast<std::uint64_t>(raw) + 1)
                                  : static_cast<std::uint64_t>(raw);
    const auto scale = static_cast<std::uint64_t>(kScale);
    const std::uint64_t whole = mag / scale;
    std::uint64_t frac = mag % scale;

    std::string out = neg ? "-" : "";
    out += std::to_string(whole);
    if (frac != 0) {
        std::string f = std::to_string(frac);
        f.insert(0, static_cast<std::size_t>(kDecimals) - f.size(), '0');
        while (!f.empty() && f.back() == '0') f.pop_back();
        out += '.';
        out += f;
    }
    return out;
}

}  // namespace tb
