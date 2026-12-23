# trading-bot

A low-latency crypto trading bot in C++20, targeting Binance Spot. See [PLAN.md](PLAN.md) for the architecture and milestones.

**Status:** M1 (scaffold) is done. It has the core types, a lock-free SPSC ring, an object pool, the clock, async logging, config and safety rails, plus tests and benchmarks.

## Build

Requirements: a C++20 compiler (Apple clang 17+, GCC 13+ or Clang 17+), CMake 3.25+ and Ninja. Third-party libraries are fetched at pinned versions at configure time.

```bash
cmake --preset release && cmake --build --preset release
ctest --preset release                     # unit tests
./build/release/bench/tb_bench             # micro-benchmarks
./build/release/trading_bot --config config/example.toml
```

`debug` preset = AddressSanitizer + UndefinedBehaviorSanitizer:

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

## Safety

- The default mode is `paper`: live market data with simulated fills, and no orders are ever sent.
- `mode = "live"` **also** requires `export TB_ENABLE_LIVE=1`. Without it the bot exits with code 2.
- `environment` defaults to `testnet`. Real money needs `environment = "production"`.
- Config files must not contain credentials: any key that looks like a secret is rejected. API keys will be read from environment variables (M5).

## Layout

```
include/tb/core/    types (fixed-point Price/Qty), decimal parsing, SPSC ring,
                    object pool, clock (TSC / CNTVCT), thread pinning
include/tb/config/  TOML config + safety gate
include/tb/log/     Quill async logger wrapper
src/                implementations + main.cpp
tests/              GoogleTest unit tests
bench/              Google Benchmark micro-benchmarks
config/             example.toml (no secrets)
```

## M1 benchmark (Apple Silicon laptop, unpinned)

| Benchmark | Result |
|---|---|
| SPSC ring, cross-thread hop (ping-pong / 2) | ~49 ns |
| SPSC ring, cross-thread throughput (64 B msgs) | ~114 M msg/s |
| Object pool acquire+release vs `new`/`delete` | 5 ns vs 64 ns |
| Decimal price parse | ~21 ns |

On a Linux box with isolated, pinned cores (`isolcpus`, `nohz_full`), expect the cross-thread hop to be noticeably lower and much more stable.
