# trading-bot

[![CI](https://github.com/Wardo6975/low-latency-project/actions/workflows/ci.yml/badge.svg)](https://github.com/Wardo6975/low-latency-project/actions/workflows/ci.yml)

A low-latency crypto trading bot in C++20, targeting Binance Spot. See [PLAN.md](PLAN.md) for the architecture and milestones.

**Status:** M2 (market data) is done. The bot connects to Binance, keeps a synced L2 order book per symbol, and proves it against independent REST snapshots. It **never sends orders** yet: the order gateway is M5.

## Build

Requirements: a C++20 compiler (Apple clang 17+, GCC 13+ or Clang 17+), CMake 3.25+, Ninja, Boost 1.83+ and OpenSSL 3:

```bash
brew install cmake ninja boost openssl@3          # macOS
sudo apt install cmake ninja-build libboost-dev libssl-dev   # Debian/Ubuntu
```

Smaller libraries (Quill, toml++, simdjson, GoogleTest, Google Benchmark) are fetched at pinned versions at configure time.

```bash
cmake --preset release && cmake --build --preset release
ctest --preset release                     # unit tests
./build/release/bench/tb_bench             # micro-benchmarks
./build/release/trading_bot --config config/example.toml
```

## Run the market-data feed

```bash
# Watch BTCUSDT live; Ctrl-C to stop and print latency stats.
./build/release/trading_bot

# 60 seconds, checking the local book against a fresh REST snapshot every 5 s.
./build/release/trading_bot --duration 60 --verify-every 5
```

Every second it prints the top of book, updates per second and trades per second. On exit it prints feed counters and latency percentiles. The exit code is 3 if any book check failed.

`[market_data]` in the config chooses the feed. `environment = "production"` gives real prices; this is safe because market data is public and this build sends no orders. `testnet` gives the exchange's synthetic sandbox book.

`debug` preset = AddressSanitizer + UndefinedBehaviorSanitizer:

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

## CI

GitHub Actions ([ci.yml](.github/workflows/ci.yml)) builds and runs the unit tests on every pull request and every push to `main`:

| Job | Toolchain | Build |
|---|---|---|
| linux-gcc-release | Ubuntu 24.04, GCC | Release |
| linux-clang-sanitizers | Ubuntu 24.04, Clang | Debug + ASan/UBSan/LSan |
| macos-clang-release | macOS 15 (Apple Silicon), Apple clang | Release |

CI never connects to an exchange. Check the live feed by hand with `--verify-every`.

## Safety

- The default mode is `paper`: live market data with simulated fills, and no orders are ever sent.
- `mode = "live"` **also** requires `export TB_ENABLE_LIVE=1`. Without it the bot exits with code 2.
- `environment` defaults to `testnet`. Real money needs `environment = "production"`.
- Config files must not contain credentials: any key that looks like a secret is rejected. API keys will be read from environment variables (M5).

## Layout

```
include/tb/core/    types (fixed-point Price/Qty), decimal parsing, SPSC ring,
                    object pool, clock (TSC / CNTVCT), thread pinning
include/tb/md/      order book, Binance parser, depth sync, book check, feed thread
include/tb/net/     URL parsing, TLS WebSocket client, HTTPS GET
include/tb/metrics/ log-linear latency histogram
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

## M2 results (same laptop, Binance production feed)

| Measure | Result |
|---|---|
| Book vs independent REST snapshot | 7/7 checks, 0 mismatches (200 levels each); 9/9 on testnet with 3 symbols |
| Frame received → book updated → published (live) | p50 ~10 µs, p99 ~49 µs |
| Parse + apply a depth frame, 5 / 20 / 100 levels per side | 0.8 / 2.8 / 14 µs |
| Update the best level of a 1,000-level book | ~21 ns |
| Exchange event → local receive | p50 ~50 ms (network distance to Binance) |

Parsing dominates the hot path: about 45 ns per price level, mostly decimal-string conversion. That's the first thing to optimise. The 50 ms network leg is the real bottleneck, and only hosting near Binance's servers (AWS Tokyo) fixes it.
