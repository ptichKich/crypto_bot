#pragma once

#include "BookSnapshot.hpp"
#include <unordered_map>
#include <chrono>
#include <string>

struct SymbolStatus {
    TopOfBook top;
    std::chrono::steady_clock::time_point last_update;
};

struct BotState {
    std::unordered_map<std::string, SymbolStatus> symbols;

    bool market_ws_connected = false;
    std::string trading_mode;
};
