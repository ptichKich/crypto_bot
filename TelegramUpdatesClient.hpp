#pragma once

#include <coroutine>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>

struct TelegramIncomingMessage {
    std::int64_t update_id{};
    std::string chat_id;
    std::string text;
};

class TelegramUpdatesClient {
public:
    TelegramUpdatesClient(
        boost::asio::io_context& io,
        std::string token
    );

    boost::asio::awaitable<std::vector<TelegramIncomingMessage>> get_updates(
        std::optional<std::int64_t> offset,
        int timeout_seconds
    );

private:
    boost::asio::io_context& io_;
    boost::asio::ssl::context ctx_;
    std::string token_;
};