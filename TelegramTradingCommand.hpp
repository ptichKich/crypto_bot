#pragma once

#include <cstdint>
#include <string>

enum class TelegramTradingCommandType {
    BuyBelow,
    SellAbove,
    Rules,
    CancelRule,
    CancelAllRules,
    Status,
    Balance,
    Help,
    Invalid
};

struct TelegramTradingCommand {
    TelegramTradingCommandType type{
        TelegramTradingCommandType::Invalid
    };

    std::string symbol;
    double trigger_price{};
    std::string amount;
    std::uint64_t rule_id{};

    std::string error;
};