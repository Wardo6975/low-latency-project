// Micro-benchmarks for other hot-path primitives.

#include <benchmark/benchmark.h>

#include "tb/core/clock.hpp"
#include "tb/core/decimal.hpp"
#include "tb/core/object_pool.hpp"

namespace {

void Clock_Ticks(benchmark::State& state) {
    for (auto _ : state) benchmark::DoNotOptimize(tb::clock::ticks());
}
BENCHMARK(Clock_Ticks);

void Clock_SteadyNs(benchmark::State& state) {
    for (auto _ : state) benchmark::DoNotOptimize(tb::clock::mono_ns());
}
BENCHMARK(Clock_SteadyNs);

void Decimal_ParsePrice(benchmark::State& state) {
    const std::string_view s = "27123.45000000";
    for (auto _ : state) {
        benchmark::DoNotOptimize(s.data());
        benchmark::DoNotOptimize(tb::parse_decimal(s));
    }
}
BENCHMARK(Decimal_ParsePrice);

struct Order {
    std::uint64_t id;
    std::int64_t px, qty;
};

void ObjectPool_AcquireRelease(benchmark::State& state) {
    static tb::ObjectPool<Order, 4096> pool;
    for (auto _ : state) {
        Order* o = pool.acquire(Order{1, 2, 3});
        benchmark::DoNotOptimize(o);
        pool.release(o);
    }
}
BENCHMARK(ObjectPool_AcquireRelease);

void Heap_NewDelete(benchmark::State& state) {
    for (auto _ : state) {
        auto* o = new Order{1, 2, 3};
        benchmark::DoNotOptimize(o);
        delete o;
    }
}
BENCHMARK(Heap_NewDelete);

}  // namespace
