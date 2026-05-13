//
// Created by morgo on 12.05.2026.
//

#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <coroutine>

namespace asio = boost::asio;

class WebSocketClient;
class NotificationQueue;

class ServiceCoroutines {
public:
    static asio::awaitable<void> run_market_data(asio::io_context& io,
                                                 bool& stop_requested,
                                                 std::shared_ptr<WebSocketClient>& current_client,
                                                 NotificationQueue& notifications);

    static asio::awaitable<void> sleep_for(std::chrono::seconds delay);

    static asio::awaitable<void> run_telegram_sender(asio::io_context& io,
                                                     NotificationQueue& notifications,
                                                     std::string telegram_token,
                                                     std::string telegram_chat_id);
};
