#pragma once
// Fixed-memory log-linear latency histogram (HDR-style).
//
// Values are bucketed by power of two, and each power of two is split into
// 16 linear sub-buckets, so any recorded value is reported with at most
// ~6% relative error. record() is a few instructions with no allocation,
// so it is safe on the hot path. Not thread-safe: one per thread.

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace tb::metrics {

class Histogram {
    static constexpr int kSubBits = 4;
    static constexpr std::uint64_t kSub = 1u << kSubBits;  // 16
    static constexpr std::size_t kGroups = 64 - kSubBits + 1;

public:
    void record(std::uint64_t v) noexcept {
        ++counts_[index(v)];
        ++count_;
        sum_ += v;
        min_ = std::min(min_, v);
        max_ = std::max(max_, v);
    }

    [[nodiscard]] std::uint64_t count() const noexcept { return count_; }
    [[nodiscard]] std::uint64_t min() const noexcept { return count_ ? min_ : 0; }
    [[nodiscard]] std::uint64_t max() const noexcept { return max_; }
    [[nodiscard]] double mean() const noexcept {
        return count_ ? static_cast<double>(sum_) / static_cast<double>(count_) : 0.0;
    }

    // Upper bound of the bucket holding the p-th percentile (p in [0, 100]).
    [[nodiscard]] std::uint64_t percentile(double p) const noexcept {
        if (count_ == 0) return 0;
        const auto target = static_cast<std::uint64_t>(
            std::max(1.0, static_cast<double>(count_) * std::clamp(p, 0.0, 100.0) / 100.0));
        std::uint64_t seen = 0;
        for (std::size_t i = 0; i < counts_.size(); ++i) {
            seen += counts_[i];
            if (seen >= target) return std::min(upper_bound(i), max_);
        }
        return max_;
    }

    void reset() noexcept { *this = Histogram{}; }

    static constexpr std::size_t index(std::uint64_t v) noexcept {
        if (v < kSub) return static_cast<std::size_t>(v);
        const int msb = 63 - std::countl_zero(v);
        const int shift = msb - kSubBits;  // >= 0
        const std::uint64_t top = v >> shift;  // in [16, 31]
        return static_cast<std::size_t>(shift + 1) * kSub + static_cast<std::size_t>(top - kSub);
    }

    static constexpr std::uint64_t upper_bound(std::size_t idx) noexcept {
        const std::size_t g = idx / kSub;
        const std::uint64_t r = idx % kSub;
        if (g == 0) return r;
        const auto shift = static_cast<int>(g - 1);
        const std::uint64_t top = r + kSub;
        if (shift >= 59 && top == 2 * kSub - 1) return std::numeric_limits<std::uint64_t>::max();
        return ((top + 1) << shift) - 1;
    }

private:
    std::array<std::uint64_t, kGroups * kSub> counts_{};
    std::uint64_t count_{0};
    std::uint64_t sum_{0};
    std::uint64_t min_{std::numeric_limits<std::uint64_t>::max()};
    std::uint64_t max_{0};
};

}  // namespace tb::metrics
