#include "tb/md/binance_parser.hpp"

#include <cstring>
#include <vector>

#include <simdjson.h>

#include "tb/core/decimal.hpp"

namespace tb::md {

namespace od = simdjson::ondemand;

struct BinanceParser::Impl {
    od::parser parser;
    std::vector<char> buf;  // padded copy of the current input

    // Copies `in` into the padded buffer and starts iterating it.
    simdjson::simdjson_result<od::document> iterate(std::string_view in) {
        const std::size_t need = in.size() + simdjson::SIMDJSON_PADDING;
        if (buf.size() < need) buf.resize(need * 2);
        std::memcpy(buf.data(), in.data(), in.size());
        return parser.iterate(buf.data(), in.size(), buf.size());
    }
};

namespace {

// Parses [["price","qty"], ...] into `out` (cleared first).
bool parse_levels(od::value v, std::vector<Level>& out) {
    out.clear();
    od::array arr;
    if (v.get_array().get(arr)) return false;
    for (auto entry : arr) {
        od::array pair;
        if (entry.get_array().get(pair)) return false;
        std::string_view px_s, qty_s;
        int idx = 0;
        for (auto x : pair) {
            std::string_view s;
            if (x.get_string().get(s)) return false;
            if (idx == 0) px_s = s;
            else if (idx == 1) qty_s = s;
            ++idx;
        }
        if (idx != 2) return false;
        const auto px = parse_price(px_s);
        const auto qty = parse_qty(qty_s);
        if (!px || !qty) return false;
        out.push_back(Level{*px, *qty});
    }
    return true;
}

template <typename T>
bool get_field(od::object& obj, std::string_view key, T& out) {
    return !obj[key].get(out);
}

}  // namespace

BinanceParser::BinanceParser() : impl_(std::make_unique<Impl>()) {
    impl_->buf.resize(64 * 1024);
    depth_.bids.reserve(1024);
    depth_.asks.reserve(1024);
}

BinanceParser::~BinanceParser() = default;

MsgType BinanceParser::parse(std::string_view frame) {
    od::document doc;
    if (impl_->iterate(frame).get(doc)) {
        error_ = "invalid JSON";
        return MsgType::Error;
    }
    od::object root;
    if (doc.get_object().get(root)) {
        error_ = "frame is not a JSON object";
        return MsgType::Error;
    }

    od::object data;
    const auto data_err = root["data"].get_object().get(data);
    if (data_err == simdjson::NO_SUCH_FIELD) return MsgType::Control;  // e.g. {"result":null,"id":1}
    if (data_err) {
        error_ = "bad 'data' field";
        return MsgType::Error;
    }

    std::string_view event;
    if (!get_field(data, "e", event)) {
        error_ = "missing event type 'e'";
        return MsgType::Error;
    }

    if (event == "depthUpdate") {
        std::int64_t E = 0;
        std::string_view sym;
        std::uint64_t U = 0, u = 0;
        od::value b, a;
        if (!get_field(data, "E", E) || !get_field(data, "s", sym)) {
            error_ = "depthUpdate: missing header field";
            return MsgType::Error;
        }
        depth_.symbol = Symbol(sym);
        if (!get_field(data, "U", U) || !get_field(data, "u", u)) {
            error_ = "depthUpdate: missing update ids";
            return MsgType::Error;
        }
        if (data["b"].get(b) || !parse_levels(b, depth_.bids)) {
            error_ = "depthUpdate: bad bids";
            return MsgType::Error;
        }
        if (data["a"].get(a) || !parse_levels(a, depth_.asks)) {
            error_ = "depthUpdate: bad asks";
            return MsgType::Error;
        }
        depth_.event_time_ms = E;
        depth_.first_id = U;
        depth_.last_id = u;
        return MsgType::Depth;
    }

    if (event == "trade") {
        Trade t{};
        std::string_view sym, p, q;
        if (!get_field(data, "E", t.event_time_ms) || !get_field(data, "s", sym)) {
            error_ = "trade: missing field";
            return MsgType::Error;
        }
        t.symbol = Symbol(sym);
        if (!get_field(data, "t", t.trade_id) || !get_field(data, "p", p)) {
            error_ = "trade: missing field";
            return MsgType::Error;
        }
        const auto px = parse_price(p);
        if (!get_field(data, "q", q)) {
            error_ = "trade: missing field";
            return MsgType::Error;
        }
        const auto qty = parse_qty(q);
        if (!get_field(data, "T", t.trade_time_ms) || !get_field(data, "m", t.buyer_is_maker)) {
            error_ = "trade: missing field";
            return MsgType::Error;
        }
        if (!px || !qty) {
            error_ = "trade: bad price/qty";
            return MsgType::Error;
        }
        t.px = *px;
        t.qty = *qty;
        trade_ = t;
        return MsgType::Trade;
    }

    return MsgType::Unknown;
}

bool BinanceParser::parse_snapshot(std::string_view body, DepthSnapshot& out) {
    od::document doc;
    od::object root;
    if (impl_->iterate(body).get(doc) || doc.get_object().get(root)) {
        error_ = "snapshot: invalid JSON";
        return false;
    }
    std::uint64_t id = 0;
    if (!get_field(root, "lastUpdateId", id)) {
        error_ = "snapshot: missing lastUpdateId (exchange error response?)";
        return false;
    }
    od::value b, a;
    if (root["bids"].get(b) || !parse_levels(b, out.bids)) {
        error_ = "snapshot: bad bids";
        return false;
    }
    if (root["asks"].get(a) || !parse_levels(a, out.asks)) {
        error_ = "snapshot: bad asks";
        return false;
    }
    out.last_update_id = id;
    return true;
}

}  // namespace tb::md
