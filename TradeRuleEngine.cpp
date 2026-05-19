#include "TradeRuleEngine.hpp"

void TradeRuleEngine::add_rule(const TradeRule& rule) {
    rules_.push_back(rule);
}

std::vector<TradeCommand> TradeRuleEngine::evaluate(const TopOfBook& top, const std::string& symbol) {
    std::vector<TradeCommand> commands;

    for (auto& rule : rules_) {
        if (!rule.enabled || !rule_matches_symbol(rule, symbol)) {
            continue;
        }

        const double observed_price = observed_price_for(rule, top);
        const bool active = is_triggered(rule, observed_price);

        if (active && !rule.triggered) {
            commands.push_back(TradeCommand{
                .rule_name = rule.name,
                .symbol = rule.symbol,
                .side = rule.side,
                .amount_kind = rule.amount_kind,
                .amount = rule.amount,
                .trigger_price = rule.trigger_price,
                .observed_price = observed_price,
            });

            rule.triggered = true;

            if (rule.one_shot) {
                rule.enabled = false;
            }
        }

        if (!active && !rule.one_shot) {
            rule.triggered = false;
        }
    }

    return commands;
}

bool TradeRuleEngine::rule_matches_symbol(const TradeRule& rule, const std::string& symbol) {
    return rule.symbol.empty() || rule.symbol == symbol;
}

double TradeRuleEngine::observed_price_for(const TradeRule& rule, const TopOfBook& top) {
    // Для покупки используем лучший ask: это ближайшая цена, по которой можно купить.
    // Для продажи используем лучший bid: это ближайшая цена, по которой можно продать.
    return rule.side == TradeSide::Buy ? top.ask.price : top.bid.price;
}

bool TradeRuleEngine::is_triggered(const TradeRule& rule, double observed_price) {
    switch (rule.trigger) {
        case TradeTrigger::PriceAbove:
            return observed_price >= rule.trigger_price;
        case TradeTrigger::PriceBelow:
            return observed_price <= rule.trigger_price;
    }

    return false;
}
