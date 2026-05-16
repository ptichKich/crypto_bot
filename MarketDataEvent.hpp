#pragma once

#include "BookSnapshot.hpp"

#include <string>

struct  MarketDataEvent {
    std::string stream;
    std::string symbol;
    BookSnapshot snapshot;
};

