#pragma once

#include "BookSnapshot.hpp"

#include <string>
#include <vector>

enum class AlertType { PriceAbove = 0, PriceBelow, SpreadAbove };

struct AlertRule {
    std::string name;
    AlertType type{};
    double threshold{};
    bool enabled = true;

    bool triggered = false;
};

struct Alert {
    std::string rule_name;
    AlertType type{};
    double value{};
    double threshold{};
    std::string message;
};

class AlertEngine {
public:
    void add_rule(const AlertRule& rule);

    std::vector<Alert> evaluate(const TopOfBook& top);

private:
    static bool is_triggered(const AlertRule& rule, const TopOfBook& top);
    static double current_value(const AlertRule& rule, const TopOfBook& top);
    static std::string make_message(const AlertRule& rule, double value);

private:
    std::vector<AlertRule> rules;
};
