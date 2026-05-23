#pragma once

#include <string>
#include <vector>

struct AssetBalance {
    std::string asset;
    std::string free;
    std::string locked;
};

struct AccountBalance {
    std::vector<AssetBalance> balances;
};