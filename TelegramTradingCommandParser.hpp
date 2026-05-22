#pragma once

#include "TelegramTradingCommand.hpp"

#include <string_view>

class TelegramTradingCommandParser {
public:
    static TelegramTradingCommand parse(std::string_view text);
};