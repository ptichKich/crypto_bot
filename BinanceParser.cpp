//
// Created by morgo on 10.05.2026.
//

#include "BinanceParser.hpp"

#include <stdexcept>
#include <string>

PriceLevel BinanceParser::parse_price_level(const nlohmann::json& level) {
    if (!level.is_array() || level.size() != 2) {
        throw std::runtime_error("Invalid price level format");
    }

    return PriceLevel{.price = std::stod(level.at(0).get<std::string>()),
                      .quantity = std::stod(level.at(1).get<std::string>())};
}

BookSnapshot BinanceParser::parse_partial_book_depth(std::string_view message) {
    using json = nlohmann::json;

    const json j = json::parse(message.begin(), message.end());

    BookSnapshot snapshot{.last_update_id = j.at("lastUpdateId").get<std::uint64_t>()};

    const auto& bids = j.at("bids");
    const auto& asks = j.at("asks");

    if (!bids.is_array() || !asks.is_array()) {
        throw std::runtime_error("Invalid book snapshot format");
    }

    snapshot.bids.reserve(bids.size());
    snapshot.asks.reserve(asks.size());

    for (const auto& bid : bids) {
        snapshot.bids.push_back(parse_price_level(bid));
    }

    for (const auto& ask : asks) {
        snapshot.asks.push_back(parse_price_level(ask));
    }

    return snapshot;
}