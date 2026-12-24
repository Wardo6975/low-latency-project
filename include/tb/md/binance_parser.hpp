#pragma once
// Binance Spot market-data decoder built on simdjson's On-Demand API, which
// parses lazily straight from the buffer — no DOM tree is built.
//
// Handles combined-stream frames:
//   {"stream":"btcusdt@depth@100ms","data":{"e":"depthUpdate",...}}
//   {"stream":"btcusdt@trade","data":{"e":"trade",...}}
// and the REST depth snapshot: {"lastUpdateId":...,"bids":[...],"asks":[...]}.

#include <memory>
#include <string>
#include <string_view>

#include "tb/md/messages.hpp"

namespace tb::md {

enum class MsgType : std::uint8_t {
    Depth,    // depth() holds the decoded update
    Trade,    // trade() holds the decoded trade
    Control,  // non-data frame, e.g. a SUBSCRIBE response
    Unknown,  // well-formed but an event type we don't handle
    Error,    // malformed; error() explains
};

class BinanceParser {
public:
    BinanceParser();
    ~BinanceParser();
    BinanceParser(const BinanceParser&) = delete;
    BinanceParser& operator=(const BinanceParser&) = delete;

    // Decodes one WebSocket text frame. The input is copied into an internal
    // padded buffer (simdjson may read up to SIMDJSON_PADDING bytes past the end).
    MsgType parse(std::string_view frame);

    [[nodiscard]] const DepthUpdate& depth() const noexcept { return depth_; }
    [[nodiscard]] const Trade& trade() const noexcept { return trade_; }
    [[nodiscard]] std::string_view error() const noexcept { return error_; }

    // Decodes a REST /api/v3/depth response. Returns false (see error()) on failure.
    bool parse_snapshot(std::string_view body, DepthSnapshot& out);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    DepthUpdate depth_;
    Trade trade_;
    std::string_view error_;
};

}  // namespace tb::md
