//
// Created by morgo on 11.05.2026.
//

#include "BookSnapshot.hpp"
#include <iostream>

TopOfBook make_top_of_book(const BookSnapshot& snapshot) {
    if (snapshot.bids.empty() || snapshot.asks.empty()) {
        std::cerr << "empty book snapshot\n";
        throw std::runtime_error("empty book snapshot");
    }

    const auto& best_bid = snapshot.bids.front();
    const auto& best_ask = snapshot.asks.front();

    const double spread = best_ask.price - best_bid.price;
    const double mid = (best_bid.price + best_ask.price) / 2.0;

    return TopOfBook{
        .bid = best_bid,
        .ask = best_ask,
        .spread = spread,
        .mid = mid,
    };
}
