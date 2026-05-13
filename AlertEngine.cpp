//
// Created by morgo on 11.05.2026.
//

#include "AlertEngine.hpp"

#include <sstream>

void AlertEngine::add_rule(const AlertRule& rule) {
    rules.push_back(rule);
}

std::vector<Alert> AlertEngine::evaluate(const TopOfBook& top) {
    std::vector<Alert> alerts;

    for (auto& rule : rules) {
        if (!rule.enabled) {
            continue;
        }

        const bool active = is_triggered(rule, top);
        if (active && !rule.triggered) {
            const double value = current_value(rule, top);

            alerts.push_back(Alert{.rule_name = rule.name,
                                   .type = rule.type,
                                   .value = value,
                                   .threshold = rule.threshold,
                                   .message = make_message(rule, value)});

            rule.triggered = true;
        }

        // Условие перестало выполняться — переармим алерт.
        // Если цена снова пересечёт порог, алерт сработает ещё раз.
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
    }

    return 0.0;
}

std::string AlertEngine::make_message(const AlertRule& rule, double value) {
    std::ostringstream out;

    out << "[ALERT] " << rule.name << " | ";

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
    }

    out << rule.threshold << " | current=" << value;

    return out.str();
}