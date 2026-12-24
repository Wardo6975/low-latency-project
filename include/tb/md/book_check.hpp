#pragma once
// Verifies a live, stream-maintained book against an independent REST snapshot.
//
// The snapshot (id X) almost never lands exactly on a stream event boundary,
// so we compare right after applying the first event whose range [U, u]
// reaches X (the "straddling" event). At that moment:
//     local book  ==  snapshot  +  all updates in (X, u]
// and every update in (X, u] is contained in the straddling event. So any
// price level NOT in that event must match the snapshot exactly; a level that
// IS in it legitimately holds the newer value. Any other difference is a bug
// or lost data.

#include <cstddef>
#include <string>

#include "tb/md/messages.hpp"
#include "tb/md/order_book.hpp"

namespace tb::md {

struct BookCheckResult {
    std::size_t compared{0};    // price levels checked (both sides)
    std::size_t explained{0};   // differences accounted for by the straddling event
    std::size_t mismatches{0};  // unexplained differences — must be zero
    std::string first_mismatch; // human-readable description of the first one

    [[nodiscard]] bool ok() const noexcept { return mismatches == 0; }
};

// Compares the best `depth` snapshot levels per side (and every local level
// within that price range). `straddle` may be null when the book's update id
// equals the snapshot id exactly.
[[nodiscard]] BookCheckResult compare_with_snapshot(const OrderBook& book, const DepthSnapshot& snap,
                                                    const DepthUpdate* straddle, std::size_t depth);

}  // namespace tb::md
