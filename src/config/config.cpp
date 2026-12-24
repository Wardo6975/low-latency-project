#include "tb/config/config.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <sstream>

#include <toml++/toml.hpp>

#include "tb/core/decimal.hpp"

namespace tb {

std::string_view to_string(Mode m) noexcept {
    switch (m) {
        case Mode::Replay: return "replay";
        case Mode::Paper:  return "paper";
        case Mode::Live:   return "live";
    }
    return "?";
}

std::string_view to_string(Environment e) noexcept {
    switch (e) {
        case Environment::Testnet:    return "testnet";
        case Environment::Production: return "production";
    }
    return "?";
}

Endpoints binance_endpoints(Environment env) {
    if (env == Environment::Production) {
        return {"https://api.binance.com",
                "wss://stream.binance.com:9443",
                "wss://ws-api.binance.com:443/ws-api/v3"};
    }
    return {"https://testnet.binance.vision",
            "wss://stream.testnet.binance.vision",
            "wss://ws-api.testnet.binance.vision/ws-api/v3"};
}

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Refuse configs that carry credentials: they belong in the environment.
void reject_secrets(const toml::table& tbl, const std::string& path) {
    static constexpr std::array kForbidden{"secret", "api_key", "apikey", "private_key",
                                           "password", "token"};
    for (const auto& [key, node] : tbl) {
        const std::string k = lower(key.str());
        const std::string full = path.empty() ? std::string(key.str()) : path + "." + std::string(key.str());
        for (const char* bad : kForbidden) {
            if (k.find(bad) != std::string::npos) {
                throw ConfigError("config key '" + full +
                                  "' looks like a credential; secrets must come from environment "
                                  "variables, never config files");
            }
        }
        if (const auto* sub = node.as_table()) reject_secrets(*sub, full);
    }
}

std::string require_string(const toml::table& tbl, std::string_view key, std::string_view where) {
    const auto v = tbl[key].value<std::string>();
    if (!v) throw ConfigError(std::string(where) + "." + std::string(key) + " must be a string");
    return *v;
}

// Decimals are given as strings ("0.001") so they are exact.
std::int64_t require_decimal(const toml::table& tbl, std::string_view key, std::string_view where) {
    const auto node = tbl[key];
    if (!node) throw ConfigError(std::string(where) + "." + std::string(key) + " is required");
    const auto s = node.value<std::string>();
    if (!s) {
        throw ConfigError(std::string(where) + "." + std::string(key) +
                          " must be a quoted decimal string, e.g. \"0.001\"");
    }
    const auto v = parse_decimal(*s);
    if (!v || *v <= 0) {
        throw ConfigError(std::string(where) + "." + std::string(key) +
                          " must be a positive decimal, got '" + *s + "'");
    }
    return *v;
}

std::uint32_t require_positive_int(const toml::table& tbl, std::string_view key, std::string_view where) {
    const auto v = tbl[key].value<std::int64_t>();
    if (!v || *v <= 0 || *v > 1'000'000) {
        throw ConfigError(std::string(where) + "." + std::string(key) +
                          " must be an integer in 1..1000000");
    }
    return static_cast<std::uint32_t>(*v);
}

int optional_cpu(const toml::table& tbl, std::string_view key) {
    const auto v = tbl[key].value<std::int64_t>();
    if (!v) return -1;
    if (*v < -1 || *v > 1023) throw ConfigError("threads." + std::string(key) + " must be -1..1023");
    return static_cast<int>(*v);
}

}  // namespace

Config parse_config(std::string_view text) {
    toml::table root;
    try {
        root = toml::parse(text);
    } catch (const toml::parse_error& e) {
        std::ostringstream os;
        os << "TOML parse error: " << e.description() << " at " << e.source().begin;
        throw ConfigError(os.str());
    }

    reject_secrets(root, "");

    Config cfg;

    // ---- [run]
    const auto* run = root["run"].as_table();
    if (!run) throw ConfigError("missing [run] table");

    const std::string mode = lower(require_string(*run, "mode", "run"));
    if (mode == "replay")     cfg.mode = Mode::Replay;
    else if (mode == "paper") cfg.mode = Mode::Paper;
    else if (mode == "live")  cfg.mode = Mode::Live;
    else throw ConfigError("run.mode must be one of: replay, paper, live");

    const std::string env = lower((*run)["environment"].value_or(std::string("testnet")));
    if (env == "testnet")         cfg.environment = Environment::Testnet;
    else if (env == "production") cfg.environment = Environment::Production;
    else throw ConfigError("run.environment must be 'testnet' or 'production'");

    cfg.log_level = lower((*run)["log_level"].value_or(std::string("info")));
    cfg.replay_file = (*run)["replay_file"].value_or(std::string());
    if (cfg.mode == Mode::Replay && cfg.replay_file.empty()) {
        throw ConfigError("run.replay_file is required in replay mode");
    }

    // ---- [venue]
    const auto* venue = root["venue"].as_table();
    if (!venue) throw ConfigError("missing [venue] table");
    cfg.venue = lower(require_string(*venue, "name", "venue"));
    if (cfg.venue != "binance") throw ConfigError("venue.name: only 'binance' is supported");

    const auto* syms = (*venue)["symbols"].as_array();
    if (!syms || syms->empty()) throw ConfigError("venue.symbols must be a non-empty array");
    for (const auto& el : *syms) {
        const auto s = el.value<std::string>();
        if (!s || s->empty() || s->size() > Symbol::kMax) {
            throw ConfigError("venue.symbols entries must be strings of 1..15 chars");
        }
        std::string up = *s;
        std::transform(up.begin(), up.end(), up.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        cfg.symbols.push_back(std::move(up));
    }

    // ---- [risk] (always required — even paper mode exercises risk checks)
    const auto* risk = root["risk"].as_table();
    if (!risk) throw ConfigError("missing [risk] table");
    cfg.risk.max_order_qty      = Qty::from_raw(require_decimal(*risk, "max_order_qty", "risk"));
    cfg.risk.max_order_notional = Notional{require_decimal(*risk, "max_order_notional", "risk")};
    cfg.risk.max_position       = Qty::from_raw(require_decimal(*risk, "max_position", "risk"));
    cfg.risk.max_orders_per_sec = require_positive_int(*risk, "max_orders_per_sec", "risk");
    cfg.risk.price_collar_bps   = require_positive_int(*risk, "price_collar_bps", "risk");

    // ---- [market_data] (optional)
    cfg.market_data.environment = cfg.environment;
    if (const auto* md = root["market_data"].as_table()) {
        if (const auto e = (*md)["environment"].value<std::string>()) {
            const std::string v = lower(*e);
            if (v == "testnet")         cfg.market_data.environment = Environment::Testnet;
            else if (v == "production") cfg.market_data.environment = Environment::Production;
            else throw ConfigError("market_data.environment must be 'testnet' or 'production'");
        }
        if (const auto sp = (*md)["depth_speed"].value<std::string>()) {
            if (*sp == "100ms")       cfg.market_data.depth_100ms = true;
            else if (*sp == "1000ms") cfg.market_data.depth_100ms = false;
            else throw ConfigError("market_data.depth_speed must be '100ms' or '1000ms'");
        }
        if (const auto n = (*md)["snapshot_limit"].value<std::int64_t>()) {
            if (*n < 5 || *n > 5000) throw ConfigError("market_data.snapshot_limit must be 5..5000");
            cfg.market_data.snapshot_limit = static_cast<std::uint32_t>(*n);
        }
        if (const auto n = (*md)["verify_every_s"].value<std::int64_t>()) {
            if (*n < 0 || *n > 86'400) throw ConfigError("market_data.verify_every_s must be 0..86400");
            cfg.market_data.verify_every_s = static_cast<std::uint32_t>(*n);
        }
    }

    // ---- [threads] (optional)
    if (const auto* th = root["threads"].as_table()) {
        cfg.cpus.market_data = optional_cpu(*th, "market_data");
        cfg.cpus.strategy    = optional_cpu(*th, "strategy");
        cfg.cpus.gateway     = optional_cpu(*th, "gateway");
    }

    return cfg;
}

Config load_config(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw ConfigError("cannot open config file: " + path.string());
    std::ostringstream ss;
    ss << in.rdbuf();
    return parse_config(ss.str());
}

void enforce_safety(const Config& cfg, const char* enable_live_value) {
    if (cfg.mode != Mode::Live) return;  // replay/paper never send orders

    const bool opted_in = enable_live_value != nullptr && std::string_view(enable_live_value) == "1";
    if (!opted_in) {
        throw SafetyError(std::string("run.mode = \"live\" also requires the environment variable ") +
                          kEnableLiveEnv + "=1. Refusing to start.");
    }
}

}  // namespace tb
