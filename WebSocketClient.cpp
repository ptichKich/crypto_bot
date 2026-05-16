//
// Created by morgo on 11.05.2026.
//

#include "WebSocketClient.hpp"

#include <iostream>

WebSocketClient::WebSocketClient(asio::io_context& io,
                                 std::string_view host,
                                 std::string_view port,
                                 std::string_view target)
    : ctx{ssl::context::tlsv12_client}, ws{io, ctx}, resolver{io}, host{host}, port{port}, target{target} {
    ctx.set_default_verify_paths();
    ctx.set_verify_mode(ssl::verify_peer);
    ctx.set_verify_callback(ssl::host_name_verification(this->host));
}

asio::awaitable<void> WebSocketClient::connect() {
    // DNS resolve
    const auto results = co_await resolver.async_resolve(host, port, asio::use_awaitable);

    // TCP connect
    co_await asio::async_connect(beast::get_lowest_layer(ws), results, asio::use_awaitable);

    // SNI для TLS
    if (!SSL_set_tlsext_host_name(ws.next_layer().native_handle(), host.c_str())) {
        throw beast::system_error(
            beast::error_code(static_cast<int>(::ERR_get_error()), asio::error::get_ssl_category()),
            "Failed to set SNI hostname");
    }

    // TLS handshake
    co_await ws.next_layer().async_handshake(ssl::stream_base::client, asio::use_awaitable);

    // WebSocket timeout'ы у Beast применяются именно к async-операциям
    ws.set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));

    // Заголовки HTTP-запроса, которым делается WebSocket upgrade
    ws.set_option(websocket::stream_base::decorator([](websocket::request_type& req) {
        req.set(http::field::user_agent, std::string(BOOST_BEAST_VERSION_STRING) + " websocket-client-coro");
    }));

    const std::string host_and_port = host + ":" + port;

    // WebSocket handshake
    co_await ws.async_handshake(host_and_port, target, asio::use_awaitable);

    connected = true;

    ws.control_callback([](websocket::frame_type kind, beast::string_view payload) {
        switch (kind) {
        case websocket::frame_type::ping:
            std::cout << "[PING], payload size = " << payload.size() << '\n';
            break;

        case websocket::frame_type::pong:
            std::cout << "[PONG], payload size = " << payload.size() << '\n';
            break;

        case websocket::frame_type::close:
            std::cout << "[CLOSE] " << payload << '\n';
            break;

        default:
            break;
        }
    });

    std::cout << "connected\n";
    co_return;
}

asio::awaitable<std::string> WebSocketClient::read_message() {
    co_await ws.async_read(buffer, asio::use_awaitable);

    auto message = beast::buffers_to_string(buffer.data());

    buffer.consume(buffer.size());

    co_return message;
}

asio::awaitable<void> WebSocketClient::write_message(std::string message) {
    ws.text(true);

    co_await ws.async_write(asio::buffer(message), asio::use_awaitable);
}

asio::awaitable<void> WebSocketClient::close() {
    if (!connected) {
        co_return;
    }

    connected = false;

    beast::error_code ec;
    co_await ws.async_close(websocket::close_code::normal, asio::redirect_error(asio::use_awaitable, ec));

    if (ec && ec != websocket::error::closed && ec != asio::error::operation_aborted && ec != asio::error::eof) {
        std::cerr << "websocket close error: " << ec.message() << '\n';
    }
    co_return;
}

void WebSocketClient::cancel() {
    resolver.cancel();

    beast::error_code ignored;
    beast::get_lowest_layer(ws).cancel(ignored);
}