// Market-data hot path: decode a depth frame and apply it to a deep book.

#include <benchmark/benchmark.h>

#include <string>

#include "tb/md/binance_parser.hpp"
#include "tb/md/order_book.hpp"

namespace {

using namespace tb;
using namespace tb::md;

// A depth frame with n bid and n ask levels near the top of a ~47k book.
std::string make_frame(int n) {
    std::string f = R"({"stream":"btcusdt@depth@100ms","data":{"e":"depthUpdate","E":1766000000123,"s":"BTCUSDT","U":1000,"u":1100,"b":[)";
    for (int i = 0; i < n; ++i) {
        if (i) f += ',';
        f += "[\"47211." + std::to_string(10 + i) + "000000\",\"" + std::to_string(i % 3) + ".25000000\"]";
    }
    f += R"(],"a":[)";
    for (int i = 0; i < n; ++i) {
        if (i) f += ',';
        f += "[\"47212." + std::to_string(10 + i) + "000000\",\"" + std::to_string(i % 3) + ".50000000\"]";
    }
    f += "]}}";
    return f;
}

void seed(OrderBook& book) {
    for (int i = 0; i < 1000; ++i) {
        book.apply(Side::Buy, Price::from_raw(4'721'100'000'000 - i * 1'000'000), Qty::from_units(1));
        book.apply(Side::Sell, Price::from_raw(4'721'300'000'000 + i * 1'000'000), Qty::from_units(1));
    }
}

void Md_ParseDepth(benchmark::State& state) {
    const std::string frame = make_frame(static_cast<int>(state.range(0)));
    BinanceParser p;
    for (auto _ : state) benchmark::DoNotOptimize(p.parse(frame));
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(frame.size()));
}
BENCHMARK(Md_ParseDepth)->Arg(5)->Arg(20)->Arg(100);

void Md_ParseAndApply(benchmark::State& state) {
    const std::string frame = make_frame(static_cast<int>(state.range(0)));
    BinanceParser p;
    OrderBook book(Symbol("BTCUSDT"));
    seed(book);
    for (auto _ : state) {
        p.parse(frame);
        const auto& d = p.depth();
        for (const auto& l : d.bids) book.apply(Side::Buy, l.px, l.qty);
        for (const auto& l : d.asks) book.apply(Side::Sell, l.px, l.qty);
        benchmark::DoNotOptimize(book.best_bid());
    }
}
BENCHMARK(Md_ParseAndApply)->Arg(5)->Arg(20)->Arg(100);

void Book_UpdateTopLevel(benchmark::State& state) {
    OrderBook book(Symbol("BTCUSDT"));
    seed(book);
    const Price best = book.best_bid()->px;
    std::int64_t q = 1;
    for (auto _ : state) {
        book.apply(Side::Buy, best, Qty::from_raw(q++));
        benchmark::DoNotOptimize(book.best_bid());
    }
}
BENCHMARK(Book_UpdateTopLevel);

}  // namespace
