//
// Created by morgo on 11.05.2026.
//

#include "TelegramNotifier.hpp"

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/asio/use_awaitable.hpp>

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include <nlohmann/json.hpp>

#include <openssl/err.h>
#include <openssl/ssl.h>

#include <boost/beast/version.hpp>
#include <stdexcept>
#include <utility>

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ssl = asio::ssl;

using tcp = asio::ip::tcp;

TelegramNotifier::TelegramNotifier(asio::io_context& io, std::string token, std::string chat_id)
    : io{io}, ctx{ssl::context::tlsv12_client}, token{std::move(token)}, chat_id{std::move(chat_id)} {
    ctx.set_default_verify_paths();
    ctx.set_verify_mode(ssl::verify_peer);
    ctx.set_verify_callback(ssl::host_name_verification("api.telegram.org"));
}

asio::awaitable<void> TelegramNotifier::send_message(std::string_view text) {
    const std::string host = "api.telegram.org";
    const std::string port = "443";
    const std::string target = "/bot" + token + "/sendMessage";

    tcp::resolver resolver{io};
    beast::ssl_stream<tcp::socket> stream{io, ctx};

    const auto results = co_await resolver.async_resolve(host, port, asio::use_awaitable);

    co_await asio::async_connect(stream.next_layer(), results.begin(), results.end(), asio::use_awaitable);

    if (!SSL_set_tlsext_host_name(stream.native_handle(), host.c_str())) {
        throw beast::system_error(
            beast::error_code(static_cast<int>(::ERR_get_error()), asio::error::get_ssl_category()),
            "Failed to set Telegram SNI hostname");
    }

    co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);

    nlohmann::json body_json{{"chat_id", chat_id}, {"text", std::string{text}}, {"disable_web_page_preview", true}};

    const std::string body = body_json.dump();

    http::request<http::string_body> req{http::verb::post, target, 11};

    req.set(http::field::host, host);
    req.set(http::field::user_agent, BOOST_BEAST_VERSION_STRING);
    req.set(http::field::content_type, "application/json");
    req.body() = body;
    req.prepare_payload();

    co_await http::async_write(stream, req, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> res;

    co_await http::async_read(stream, buffer, res, asio::use_awaitable);

    if (res.result() != http::status::ok) {
        throw std::runtime_error("Telegram sendMessage failed: HTTP " + std::to_string(res.result_int()) +
                                 " body=" + res.body());
    }

    beast::error_code ec;
    co_await stream.async_shutdown(asio::redirect_error(asio::use_awaitable, ec));

    co_return;
}