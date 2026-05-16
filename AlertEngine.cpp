//
// Created by morgo on 11.05.2026.
//

#include "AlertEngine.hpp"

#include <sstream>

void AlertEngine::add_rule(const AlertRule& rule) {
    rules.push_back(rule);
}

std::vector<Alert> AlertEngine::evaluate(const TopOfBook& top, const std::string& symbol) {
    std::vector<Alert> alerts;

    for (auto& rule : rules) {
        if (!rule.enabled) {
            continue;
        }

        // Проверяем, относится ли правило к текущему символу
        if (!rule.symbol.empty() && rule.symbol != symbol) {
            continue;
        }

        const bool active = is_triggered(rule, top);
        if (active && !rule.triggered) {
            const double value = current_value(rule, top);

            alerts.push_back(Alert{
                .rule_name = rule.name,
                .type = rule.type,
                .value = value,
                .threshold = rule.threshold,
                .message = make_message(rule, value, symbol)
            });

            rule.triggered = true;
        }

        if (!active) {
            rule.triggered = false;
        }
    }

    return alerts;
}

bool AlertEngine::is_triggered(const AlertRule& rule, const TopOfBook& top) {
    switch (rule.type) {
    case AlertType::PriceAbove:
        return top.mid > rule.threshold;
    case AlertType::PriceBelow:
        return top.mid < rule.threshold;
    case AlertType::SpreadAbove:
        return top.spread > rule.threshold;
    case AlertType::VolumeAbove: // Новый алерт: объём выше порога
        return top.bid.quantity > rule.threshold || top.ask.quantity > rule.threshold;
    case AlertType::PriceChangePercentAbove: // Новый алерт: изменение цены в %
        return (top.mid - rule.previous_price) / rule.previous_price * 100 > rule.threshold;
    }

    return false;
}

double AlertEngine::current_value(const AlertRule& rule, const TopOfBook& top) {
    switch (rule.type) {
    case AlertType::PriceAbove:
    case AlertType::PriceBelow:
        return top.mid;
    case AlertType::SpreadAbove:
        return top.spread;
    case AlertType::VolumeAbove:
        return std::max(top.bid.quantity, top.ask.quantity);
    case AlertType::PriceChangePercentAbove:
        return (top.mid - rule.previous_price) / rule.previous_price * 100;
    }

    return 0.0;
}

std::string AlertEngine::make_message(const AlertRule& rule, double value, const std::string& symbol) {
    std::ostringstream out;
    out << "[ALERT] " << symbol << " | " << rule.name << " | ";

    switch (rule.type) {
    case AlertType::PriceAbove:
        out << "mid price above ";
        break;
    case AlertType::PriceBelow:
        out << "mid price below ";
        break;
    case AlertType::SpreadAbove:
        out << "spread above ";
        break;
    case AlertType::VolumeAbove:
        out << "volume above ";
        break;
    case AlertType::PriceChangePercentAbove:
        out << "price change > ";
        break;
    }

    out << rule.threshold << " | current=" << value;

    return out.str();
}
