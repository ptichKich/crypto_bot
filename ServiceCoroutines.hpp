//
// Created by morgo on 12.05.2026.
//

#pragma once

#include <chrono>
#include <coroutine>
#include <memory>
#include <string>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>

#include "BinanceSpotRestClient.hpp"

namespace asio = boost::asio;

class WebSocketClient;
class NotificationQueue;
class TradeQueue;
class TradeRuleEngine;
struct BotState;

class ServiceCoroutines {
public:
    static asio::awaitable<void> run_market_data(
        asio::io_context& io,
        bool& stop_requested,
        std::shared_ptr<WebSocketClient>& current_client,
        NotificationQueue& notifications,
        TradeRuleEngine& trade_rule_engine,
        TradeQueue& trades,
        BotState& bot_state
    );

    static asio::awaitable<void> sleep_for(std::chrono::seconds delay);

    static asio::awaitable<void> run_telegram_sender(
        asio::io_context& io,
        NotificationQueue& notifications,
        BotState& bot_state,
        std::string telegram_token,
        std::string telegram_chat_id
    );

    static asio::awaitable<void> run_trade_executor(
        asio::io_context& io,
        TradeQueue& trades,
        NotificationQueue& notifications,
        BotState& bot_state,
        BinanceSpotRestClient& rest_client,
        std::string binance_api_key,
        std::string binance_private_key_path,
        std::string trading_mode_text
    );

    static asio::awaitable<void> run_telegram_command_receiver(
    asio::io_context& io,
    bool& stop_requested,
    TradeRuleEngine& trade_rules,
    NotificationQueue& notifications,
    BotState& bot_state,
    BinanceSpotRestClient& rest_client,
    std::string telegram_token,
    std::string allowed_chat_id
);
};
