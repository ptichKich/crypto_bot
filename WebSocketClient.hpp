//
// Created by morgo on 10.05.2026.
//

#pragma once

#include <coroutine>
#include <string>
#include <string_view>
#include <utility>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>

#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

#include <openssl/err.h>
#include <openssl/ssl.h>

#ifndef BOOST_ASIO_HAS_CO_AWAIT
#error "Boost.Asio does not see C++20 coroutine support"
#endif

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace ssl = asio::ssl;
using tcp = asio::ip::tcp;

class WebSocketClient {
public:
    WebSocketClient(asio::io_context& io, std::string_view host, std::string_view port, std::string_view target);

    asio::awaitable<void> connect();
    asio::awaitable<std::string> read_message();
    asio::awaitable<void> write_message(std::string message);
    asio::awaitable<void> close();
    void cancel();

private:
    ssl::context ctx;
    websocket::stream<beast::ssl_stream<tcp::socket>> ws;
    tcp::resolver resolver;
    beast::flat_buffer buffer;

    std::string host;
    std::string port;
    std::string target;

    bool connected = false;
};