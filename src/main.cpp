// trading_bot entry point.
// M1: loads config, applies the safety rails, starts logging and the clock.
// Market data (M2), simulation (M3), strategy/risk/OMS (M4) and the order
// gateway (M5) plug in here in later milestones.

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "tb/config/config.hpp"
#include "tb/core/clock.hpp"
#include "tb/core/decimal.hpp"
#include "tb/log/log.hpp"

namespace {

void usage(const char* argv0) {
    std::fprintf(stderr, "usage: %s [--config <path>]\n", argv0);
}

}  // namespace

int main(int argc, char** argv) {
    std::string config_path = "config/example.toml";
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            usage(argv[0]);
            return 0;
        } else {
            usage(argv[0]);
            return 64;
        }
    }

    tb::Config cfg;
    try {
        cfg = tb::load_config(config_path);
        tb::enforce_safety(cfg, std::getenv(tb::kEnableLiveEnv));
    } catch (const tb::SafetyError& e) {
        std::fprintf(stderr, "SAFETY: %s\n", e.what());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "config error: %s\n", e.what());
        return 1;
    }

    tb::log::init(cfg.log_level);
    tb::clock::calibrate();

    const auto ep = cfg.endpoints();
    TB_LOG_INFO("trading_bot starting: mode={} environment={} venue={} symbols={}",
                tb::to_string(cfg.mode), tb::to_string(cfg.environment), cfg.venue,
                cfg.symbols.size());
    TB_LOG_INFO("endpoints: market_ws={} trade_ws={}", ep.market_ws, ep.trade_ws);
    TB_LOG_INFO("risk: max_order_qty={} max_order_notional={} max_position={} "
                "max_orders_per_sec={} price_collar_bps={}",
                tb::format_decimal(cfg.risk.max_order_qty.raw),
                tb::format_decimal(cfg.risk.max_order_notional.raw),
                tb::format_decimal(cfg.risk.max_position.raw), cfg.risk.max_orders_per_sec,
                cfg.risk.price_collar_bps);
    TB_LOG_INFO("clock: {:.4f} ticks/ns", tb::clock::ticks_per_ns());

    if (cfg.mode == tb::Mode::Live && cfg.environment == tb::Environment::Production) {
        TB_LOG_WARNING("LIVE mode against PRODUCTION: real money is at risk");
    }

    TB_LOG_INFO("M1 scaffold: no market-data or order components yet; exiting cleanly");
    tb::log::shutdown();
    return 0;
}
