//
// Created by morgo on 10.05.2026.
//

#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include "BookSnapshot.hpp"

class BinanceParser {
public:
    static BookSnapshot parse_partial_book_depth(std::string_view message);

private:
    static PriceLevel parse_price_level(const nlohmann::json& level);
};