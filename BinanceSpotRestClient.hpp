#pragma once

#include <coroutine>
#include <cstdint>
#include <string>
#include <string_view>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>

#include "TradingTypes.hpp"

class BinanceSpotRestClient {
public:
    BinanceSpotRestClient(
        boost::asio::io_context& io,
        std::string api_key,
        std::string private_key_path,
        TradingMode mode
    );

    boost::asio::awaitable<TradeExecutionResult> place_market_order(const TradeCommand& command);

private:
    boost::asio::awaitable<std::int64_t> fetch_server_time_ms();
    boost::asio::awaitable<TradeExecutionResult> send_signed_market_order(
        const TradeCommand& command,
        std::int64_t server_time_ms
    );

    std::string sign_payload_ed25519(std::string_view payload) const;

private:
    boost::asio::io_context& io_;
    boost::asio::ssl::context tls_ctx_;
    std::string api_key_;
    std::string private_key_path_;
    TradingMode mode_;
};
