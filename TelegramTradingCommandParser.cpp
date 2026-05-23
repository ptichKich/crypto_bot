#include "TelegramTradingCommandParser.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::vector<std::string> split_words(std::string_view text) {
    std::istringstream input{std::string{text}};
    std::vector<std::string> words;

    for (std::string word; input >> word;) {
        words.push_back(std::move(word));
    }

    return words;
}

std::string lowercase(std::string value) {
    std::transform(
        value.begin(),
        value.end(),
        value.begin(),
        [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        }
        );

    return value;
}

std::string normalize_command(std::string command) {
    command = lowercase(std::move(command));

    const auto at_pos = command.find('@');
    if (at_pos != std::string::npos) {
        command.erase(at_pos);
    }

    return command;
}

bool parse_positive_double(std::string_view text, double& out) {
    try {
        std::size_t consumed = 0;
        const std::string copy{text};

        out = std::stod(copy, &consumed);

        return consumed == copy.size() && out > 0.0;
    } catch (...) {
        return false;
    }
}

bool parse_positive_u64(std::string_view text, std::uint64_t& out) {
    try {
        std::size_t consumed = 0;
        const std::string copy{text};

        const auto value = std::stoull(copy, &consumed);

        if (consumed != copy.size() || value == 0) {
            return false;
        }

        out = value;
        return true;
    } catch (...) {
        return false;
    }
}
} // namespace

TelegramTradingCommand
TelegramTradingCommandParser::parse(std::string_view text) {
    const auto words = split_words(text);

    if (words.empty()) {
        return {
            .type = TelegramTradingCommandType::Invalid,
            .error = "empty command"
        };
    }

    const std::string command = normalize_command(words[0]);

    if (command == "/help") {
        return {.type = TelegramTradingCommandType::Help};
    }

    if (command == "/rules") {
        return {.type = TelegramTradingCommandType::Rules};
    }

    if (command == "/status") {
        return {.type = TelegramTradingCommandType::Status};
    }

    if (command == "/balance") {
        return {.type =  TelegramTradingCommandType::Balance};
    }

    if (command == "/cancel_rule") {
        if (words.size() != 2) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error = "usage: /cancel_rule <id>"
            };
        }

        std::uint64_t rule_id = 0;
        if (!parse_positive_u64(words[1], rule_id)) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error = "rule id must be a positive integer"
            };
        }

        return {
            .type = TelegramTradingCommandType::CancelRule,
            .rule_id = rule_id
        };
    }

    if (command == "/cancel_all_rules") {
        if (words.size() != 1) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error = "usage: /cancel_all_rules"
            };
        }
        return {
            .type = TelegramTradingCommandType::CancelAllRules
        };
    }

    if (command == "/buy_below" || command == "/sell_above") {
        if (words.size() != 4) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error =
                command == "/buy_below"
                    ? "usage: /buy_below <symbol> <price> <usdt_amount>"
                    : "usage: /sell_above <symbol> <price> <base_quantity>"
            };
        }

        double trigger_price = 0.0;
        if (!parse_positive_double(words[2], trigger_price)) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error = "price must be a positive number"
            };
        }

        double amount_as_double = 0.0;
        if (!parse_positive_double(words[3], amount_as_double)) {
            return {
                .type = TelegramTradingCommandType::Invalid,
                .error = "amount must be a positive number"
            };
        }

        return {
            .type =
            command == "/buy_below"
                ? TelegramTradingCommandType::BuyBelow
                : TelegramTradingCommandType::SellAbove,
            .symbol = lowercase(words[1]),
            .trigger_price = trigger_price,
            .amount = words[3]
        };
    }

    return {
        .type = TelegramTradingCommandType::Invalid,
        .error = "unknown command; use /help"
    };
}