# Low-Latency Crypto Trading Bot — Architecture Plan

**Language:** C++20 · **Build:** CMake (FetchContent, pinned versions) · **First venue:** Binance Spot (testnet first)
**Status:** approved · M1 and M2 complete

---

## 1. Goals and non-goals

**Goals**
- Keep a correct local order book from the exchange's WebSocket feed.
- Run strategies on every book update, with a hot path that doesn't allocate or take locks.
- Send, cancel and track orders through the exchange's WebSocket order API.
- Run pre-trade risk checks on every order, with a kill switch that always works.
- Measure latency at each stage: feed in → decision → order out → ack.
- Offer three run modes behind one interface: **replay** (recorded data), **paper** (live data, simulated fills) and **live**. **testnet** is the default live target.

**Non-goals (v1)**
- Kernel bypass, FPGA and colocation. Over the public internet, network time is in milliseconds and dominates, so v1 aims for single-digit-microsecond *internal* latency and leaves hosting near the exchange for later.
- More than one venue. The interfaces are written so a second venue can be added later.

> Note: the software can trade live, but you will supply your own API keys and turn live mode on yourself. Keys are read from environment variables and are never written to disk or committed.

---

## 2. Thread and data-flow layout

```
 ┌──────────────┐  SPSC ring   ┌──────────────┐  SPSC ring   ┌──────────────┐
 │ Market Data  │ ───────────▶ │  Strategy +  │ ───────────▶ │    Order     │
 │   Thread     │  BookUpdate  │  Risk Thread │  OrderReq    │   Gateway    │
 │ (WS + parse) │              │ (hot path)   │ ◀─────────── │ (WS API+sign)│
 └──────────────┘              └──────────────┘  ExecReport  └──────────────┘
        │                              │                             │
        └──────── lock-free log queue ─┴──────── async logger thread ┘
```

- Each hot thread is pinned to its own core and busy-polls.
- Threads talk only through **single-producer/single-consumer lock-free ring buffers** (cache-line padded, power-of-two size).
- Messages are fixed-size POD structs, so there's no heap use on the hot path.
- Logging goes through an asynchronous, low-latency logger (Quill), so the hot path never waits on I/O.

---

## 3. Components

| Module | Responsibility | Key techniques |
|---|---|---|
| `core/` | Types (Price/Qty as fixed-point int64), clock, ring buffer, object pool | `alignas(64)`, `rdtsc` timestamps, no exceptions on the hot path |
| `net/` | TLS WebSocket client | Boost.Beast + OpenSSL, TCP_NODELAY, reconnects with backoff |
| `md/` | Binance feed handler and L2 order book | simdjson parsing; snapshot + diff-depth sync with sequence-gap detection; flat sorted arrays for price levels |
| `strategy/` | `IStrategy` interface and an example market-maker | Callbacks: `on_book`, `on_trade`, `on_exec`; returns order intents |
| `risk/` | Pre-trade checks | Max order qty/notional, max position, price collar against mid, order-rate limit, kill switch (atomic flag + cancel-all) |
| `oms/` | Order state machine and position tracking | New→Ack→PartFill→Filled/Canceled/Rejected; client-order-ID mapping |
| `gateway/` | Binance WebSocket API order entry | HMAC-SHA256 signing (or Ed25519), keeps under the exchange's rate limits |
| `sim/` | Paper and replay venue | Queue-position-aware fill model, configurable latency |
| `record/` | Raw feed recorder | Binary append-only files for deterministic replay |
| `config/` | TOML config | Symbols, risk limits, mode, CPU pinning |
| `metrics/` | Latency histograms | HDR-style histograms, printed at shutdown or on signal |

---

## 4. Dependencies

M1 (via CMake FetchContent, pinned): `quill` v14.1.0, `toml++` v3.5.2, `googletest` v1.18.0, `benchmark` v1.10.0.
M2 (FetchContent): `simdjson` v5.5.0. System packages via `find_package`: Boost ≥ 1.83 (Beast, header-only) and OpenSSL 3.

---

## 5. Project layout

```
trading-bot/
├── CMakeLists.txt, CMakePresets.json, cmake/
├── config/          example.toml (no secrets)
├── include/tb/      public headers per module
├── src/             module implementations + main.cpp
├── tests/           unit tests (order book, risk, OMS, ring buffer)
├── bench/           micro-benchmarks (ring buffer, book update, parse)
├── tools/           recorder / replayer CLIs
└── README.md
```

Builds use `-O3 -march=native`, with LTO in Release. Debug builds use ASan and UBSan.

---

## 6. Safety rails (non-negotiable)

1. The default mode is **paper**. Live mode needs `mode = "live"` in the config **and** the `TB_ENABLE_LIVE=1` environment variable.
2. The **testnet** endpoint is the default. Production endpoints must be named explicitly.
3. Hard risk limits are checked before any order is sent. Any breach sets the kill switch.
4. On shutdown, a book desync or a lost connection, the bot cancels all open orders and stops quoting.
5. API keys come only from environment variables, and `.gitignore` covers anything secret-shaped.

---

## 7. Milestones

| # | Deliverable | Done when |
|---|---|---|
| M1 ✅ | Scaffold: CMake, core types, SPSC ring, logger, CI-able tests | `ctest` passes; ring-buffer benchmark runs |
| M2 ✅ | Market data: WebSocket client, Binance depth/trade parser, synced L2 book | Live book matches the REST snapshot; gaps are detected and resynced |
| M3 | Recorder + replay; paper venue with a fill model | Recorded sessions replay deterministically |
| M4 | Strategy API + example market-maker; risk module; OMS | The strategy quotes in paper mode, and risk limits are tested |
| M5 | Order gateway against the Binance **testnet** | Orders go in and are acked and cancelled on testnet; latency histograms are reported |
| M6 | Hardening: reconnects, kill switch, soak test, tuning | Runs on testnet for 24h without a desync or a leaked order |

---

## 8. Open questions

- **Exchange:** is Binance Spot right? Alternatives are Coinbase Advanced, Kraken, OKX or Bybit. Binance is assumed because it has a solid testnet and a WebSocket order API.
- **Strategy:** is a simple market-maker the right example, or do you have a strategy in mind?
- **Target OS:** macOS for development and Linux for deployment? Thread pinning and busy-polling only behave well on Linux.
