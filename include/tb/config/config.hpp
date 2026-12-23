#pragma once
// Runtime configuration (TOML) and the safety rails that gate live trading.
//
// Secrets never live in config files: API keys are read from environment
// variables by the gateway (M5). A config that contains anything that looks
// like a secret is rejected outright.

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "tb/core/types.hpp"

namespace tb {

enum class Mode : std::uint8_t {
    Replay,  // recorded data, simulated fills, no network
    Paper,   // live market data, simulated fills, never sends orders
    Live,    // real orders to the configured environment
};

enum class Environment : std::uint8_t {
    Testnet,     // exchange sandbox: fake money
    Production,  // real money
};

[[nodiscard]] std::string_view to_string(Mode m) noexcept;
[[nodiscard]] std::string_view to_string(Environment e) noexcept;

struct Endpoints {
    std::string rest;
    std::string market_ws;
    std::string trade_ws;
};

// Binance Spot endpoints. To be re-verified against the exchange docs in M2.
[[nodiscard]] Endpoints binance_endpoints(Environment env);

struct RiskLimits {
    Qty max_order_qty{};
    Notional max_order_notional{};
    Qty max_position{};
    std::uint32_t max_orders_per_sec{0};
    std::uint32_t price_collar_bps{0};  // reject orders priced further than this from mid
};

// CPU core per hot thread; -1 = don't pin.
struct CpuLayout {
    int market_data{-1};
    int strategy{-1};
    int gateway{-1};
};

struct Config {
    Mode mode{Mode::Paper};
    Environment environment{Environment::Testnet};
    std::string venue{"binance"};
    std::vector<std::string> symbols;
    RiskLimits risk;
    CpuLayout cpus;
    std::string log_level{"info"};
    std::string replay_file;  // required in replay mode

    [[nodiscard]] Endpoints endpoints() const { return binance_endpoints(environment); }
};

class ConfigError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class SafetyError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Parses and validates config text. Throws ConfigError.
[[nodiscard]] Config parse_config(std::string_view toml_text);

// Reads and parses a file. Throws ConfigError.
[[nodiscard]] Config load_config(const std::filesystem::path& path);

// Name of the environment variable that must be "1" to allow live mode.
inline constexpr const char* kEnableLiveEnv = "TB_ENABLE_LIVE";

// Final gate before anything starts. Throws SafetyError if live trading is
// requested without explicit opt-in. `enable_live_value` is the value of
// TB_ENABLE_LIVE (nullptr if unset) — passed in so it is testable.
void enforce_safety(const Config& cfg, const char* enable_live_value);

}  // namespace tb
