#pragma once

#include <coroutine>
#include <string>
#include <string_view>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>

class TelegramNotifier {
public:
    TelegramNotifier(boost::asio::io_context& io, std::string token, std::string chat_id);

    boost::asio::awaitable<void> send_message(std::string_view text);

private:
    boost::asio::io_context& io;
    boost::asio::ssl::context ctx;

    std::string token;
    std::string chat_id;
};