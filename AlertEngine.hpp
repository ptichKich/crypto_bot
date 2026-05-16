#pragma once

#include <string>
#include <vector>

#include "BookSnapshot.hpp"

enum class AlertType {
    PriceAbove,
    PriceBelow,
    SpreadAbove,
    VolumeAbove,          // Новый тип
    PriceChangePercentAbove    // Новый тип
};

struct AlertRule {
    std::string name;
    AlertType type;
    double threshold;
    bool enabled = true;
    bool triggered = false;
    std::string symbol;    // Для какого символа правило
    double previous_price = 0.0; // Для PriceChangePercent
};

struct Alert {
    std::string rule_name;
    AlertType type;
    double value;
    double threshold;
    std::string message;
};

class AlertEngine {
public:
    void add_rule(const AlertRule& rule);
    std::vector<Alert> evaluate(const TopOfBook& top, const std::string& symbol);

private:
    std::vector<AlertRule> rules;

    bool is_triggered(const AlertRule& rule, const TopOfBook& top);
    double current_value(const AlertRule& rule, const TopOfBook& top);
    std::string make_message(const AlertRule& rule, double value, const std::string& symbol);
};
