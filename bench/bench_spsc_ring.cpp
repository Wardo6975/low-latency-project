// SPSC ring benchmarks.
//  * SingleThread: push+pop cost with no contention (lower bound).
//  * CrossThreadThroughput: sustained messages/sec, producer → consumer core.
//  * PingPong: one-way hop latency ≈ round-trip / 2 between two threads —
//    the number that matters for "feed → strategy → gateway".
//
// Pin threads on Linux for stable numbers (macOS cannot pin).

#include <benchmark/benchmark.h>

#include <atomic>
#include <cstdint>
#include <thread>

#include "tb/core/platform.hpp"
#include "tb/core/spsc_ring.hpp"

namespace {

// 64-byte message, roughly a top-of-book update.
struct Msg {
    std::uint64_t seq;
    std::int64_t bid_px, bid_qty, ask_px, ask_qty;
    std::uint64_t ts;
    std::uint64_t pad[2];
};
static_assert(sizeof(Msg) == 64);

void SpscRing_SingleThread(benchmark::State& state) {
    static tb::SpscRing<Msg, 1024> ring;
    Msg in{}, out{};
    for (auto _ : state) {
        ++in.seq;
        ring.try_push(in);
        ring.try_pop(out);
        benchmark::DoNotOptimize(out);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(SpscRing_SingleThread);

void SpscRing_CrossThreadThroughput(benchmark::State& state) {
    static tb::SpscRing<Msg, 4096> ring;
    std::atomic<bool> stop{false};

    std::thread consumer([&] {
        Msg m{};
        while (!stop.load(std::memory_order_relaxed)) {
            if (!ring.try_pop(m)) tb::cpu_relax();
            benchmark::DoNotOptimize(m);
        }
        while (ring.try_pop(m)) {}  // drain
    });

    Msg m{};
    for (auto _ : state) {
        ++m.seq;
        while (!ring.try_push(m)) tb::cpu_relax();
    }
    stop.store(true);
    consumer.join();
    state.SetItemsProcessed(state.iterations());
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(sizeof(Msg)));
}
BENCHMARK(SpscRing_CrossThreadThroughput)->UseRealTime();

void SpscRing_PingPong(benchmark::State& state) {
    static tb::SpscRing<Msg, 64> to_peer;
    static tb::SpscRing<Msg, 64> from_peer;
    std::atomic<bool> stop{false};

    std::thread peer([&] {
        Msg m{};
        while (!stop.load(std::memory_order_relaxed)) {
            if (to_peer.try_pop(m)) {
                while (!from_peer.try_push(m)) tb::cpu_relax();
            } else {
                tb::cpu_relax();
            }
        }
    });

    Msg m{};
    for (auto _ : state) {
        ++m.seq;
        while (!to_peer.try_push(m)) tb::cpu_relax();
        Msg reply{};
        while (!from_peer.try_pop(reply)) tb::cpu_relax();
        benchmark::DoNotOptimize(reply);
    }
    stop.store(true);
    peer.join();
    state.counters["one_way_ns"] = benchmark::Counter(
        static_cast<double>(state.iterations()) * 2.0,
        benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(SpscRing_PingPong)->UseRealTime();

}  // namespace
