#pragma once

#include <string>
#include <vector>

#include "BookSnapshot.hpp"
#include "TradingTypes.hpp"

class TradeRuleEngine {
public:
    std::vector<TradeCommand> evaluate(const TopOfBook& top, const std::string& symbol);

    std::uint64_t add_rule(TradeRule rule);
    bool remove_rule(std::uint64_t id);
    bool remove_all_rules();

    std::vector<TradeRule> list_rules() const;

private:
    static bool rule_matches_symbol(const TradeRule& rule, const std::string& symbol);
    static double observed_price_for(const TradeRule& rule, const TopOfBook& top);
    static bool is_triggered(const TradeRule& rule, double observed_price);

private:
    std::vector<TradeRule> rules_;
    std::uint64_t next_rule_id_{1};
};
