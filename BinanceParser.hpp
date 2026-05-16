//
// Created by morgo on 10.05.2026.
//

#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include "BookSnapshot.hpp"
#include "MarketDataEvent.hpp"

class BinanceParser {
public:
    static BookSnapshot parse_partial_book_depth(std::string_view message);

    static MarketDataEvent parse_combined_partial_book_depth(std::string_view message);

private:
    static BookSnapshot parse_partial_book_depth_payload(const nlohmann::json& payload);

    static PriceLevel parse_price_level(const nlohmann::json& level);
};