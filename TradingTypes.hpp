#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

enum class TradeSide {
    Buy,
    Sell,
};

enum class TradeTrigger {
    PriceAbove,
    PriceBelow,
};

enum class TradeAmountKind {
    BaseQuantity,
    QuoteOrderQty,
};

enum class TradingMode {
    DryRun,
    Validate,
    Live,
};

struct TradeRule {
    std::string name;
    std::string symbol;
    TradeSide side{};
    TradeTrigger trigger{};
    double trigger_price{};
    TradeAmountKind amount_kind{};
    std::string amount;
    bool enabled{false};
    bool triggered{false};
    bool one_shot{true};
};

struct TradeCommand {
    std::string rule_name;
    std::string symbol;
    TradeSide side{};
    TradeAmountKind amount_kind{};
    std::string amount;
    double trigger_price{};
    double observed_price{};
};

struct TradeExecutionResult {
    bool ok{false};
    TradingMode mode{TradingMode::DryRun};
    int http_status{0};
    std::string response_body;
    std::string error_message;
};

inline std::string to_string(TradeSide side) {
    switch (side) {
        case TradeSide::Buy:
            return "BUY";
        case TradeSide::Sell:
            return "SELL";
    }

    return "UNKNOWN";
}

inline std::string to_string(TradeAmountKind amount_kind) {
    switch (amount_kind) {
        case TradeAmountKind::BaseQuantity:
            return "quantity";
        case TradeAmountKind::QuoteOrderQty:
            return "quoteOrderQty";
    }

    return "unknown";
}

inline std::string to_string(TradingMode mode) {
    switch (mode) {
        case TradingMode::DryRun:
            return "dry-run";
        case TradingMode::Validate:
            return "validate";
        case TradingMode::Live:
            return "live";
    }

    return "unknown";
}

inline TradingMode parse_trading_mode(std::string_view value) {
    if (value == "dry-run" || value == "paper" || value == "disabled") {
        return TradingMode::DryRun;
    }

    if (value == "validate" || value == "test") {
        return TradingMode::Validate;
    }

    if (value == "live") {
        return TradingMode::Live;
    }

    throw std::runtime_error("Unknown BINANCE_TRADING_MODE: " + std::string{value});
}
