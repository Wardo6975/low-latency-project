#pragma once
// Decoded exchange market-data messages (venue-neutral shapes).

#include <cstdint>
#include <vector>

#include "tb/core/types.hpp"
#include "tb/md/order_book.hpp"

namespace tb::md {

// Incremental book change covering exchange update ids [first_id, last_id].
// Quantities are ABSOLUTE (not deltas); qty == 0 means "remove the level".
// The level vectors are reused between messages, so decoding does not
// allocate once they have grown to a typical size.
struct DepthUpdate {
    Symbol symbol;
    std::int64_t event_time_ms{0};
    SeqNo first_id{0};  // Binance "U"
    SeqNo last_id{0};   // Binance "u"
    std::vector<Level> bids;
    std::vector<Level> asks;
};

// Full book snapshot from REST, valid as of last_update_id.
// Binance sends bids best-first (descending) and asks best-first (ascending).
struct DepthSnapshot {
    SeqNo last_update_id{0};
    std::vector<Level> bids;
    std::vector<Level> asks;
};

struct Trade {
    Symbol symbol;
    std::int64_t event_time_ms{0};
    std::int64_t trade_time_ms{0};
    std::uint64_t trade_id{0};
    Price px;
    Qty qty;
    bool buyer_is_maker{false};  // true → aggressor was the seller
};

}  // namespace tb::md
