#pragma once
// Fixed-size POD events the market-data thread publishes to the strategy
// thread over an SPSC ring. The book stays owned by the market-data thread;
// consumers get a top-of-book copy, so nothing is shared across threads.

#include <cstdint>
#include <variant>

#include "tb/core/spsc_ring.hpp"
#include "tb/core/types.hpp"
#include "tb/md/messages.hpp"
#include "tb/md/order_book.hpp"

namespace tb::md {

struct BookTop {
    static constexpr std::size_t kLevels = 5;

    Symbol symbol;
    SeqNo update_id{0};
    std::int64_t exch_time_ms{0};  // exchange event time
    std::uint64_t recv_ticks{0};   // clock::ticks() when the frame arrived
    std::uint64_t pub_ticks{0};    // clock::ticks() when published
    std::uint8_t n_bids{0};
    std::uint8_t n_asks{0};
    Level bids[kLevels]{};         // best first
    Level asks[kLevels]{};
};

struct TradeTick {
    Trade trade;
    std::uint64_t recv_ticks{0};
};

// The book for this symbol is unusable (gap, disconnect) until the next BookTop.
struct BookInvalid {
    Symbol symbol;
};

using MdEvent = std::variant<BookTop, TradeTick, BookInvalid>;
static_assert(std::is_trivially_copyable_v<MdEvent>);

using MdRing = SpscRing<MdEvent, 4096>;

}  // namespace tb::md
