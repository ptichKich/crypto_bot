//
// Created by morgo on 10.05.2026.
//
#pragma once

#include <cstdint>
#include <vector>

struct PriceLevel {
    double price{};
    double quantity{};
};

struct BookSnapshot {
    std::uint64_t last_update_id{};
    std::vector<PriceLevel> bids;
    std::vector<PriceLevel> asks;
};

struct TopOfBook {
    PriceLevel bid;
    PriceLevel ask;
    double spread{};
    double mid{};
};

TopOfBook make_top_of_book(const BookSnapshot& snapshot);