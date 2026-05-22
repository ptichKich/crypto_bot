#include "TelegramUpdatesClient.hpp"

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/asio/use_awaitable.hpp>

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/version.hpp>

#include <nlohmann/json.hpp>

#include <openssl/err.h>
#include <openssl/ssl.h>

#include <stdexcept>
#include <utility>

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ssl = asio::ssl;

using tcp = asio::ip::tcp;

TelegramUpdatesClient::TelegramUpdatesClient(
    asio::io_context& io,
    std::string token
)
    : io_{io},
      ctx_{ssl::context::tlsv12_client},
      token_{std::move(token)} {
    ctx_.set_default_verify_paths();
    ctx_.set_verify_mode(ssl::verify_peer);
    ctx_.set_verify_callback(
        ssl::host_name_verification("api.telegram.org")
    );
}

asio::awaitable<std::vector<TelegramIncomingMessage>>
TelegramUpdatesClient::get_updates(
    std::optional<std::int64_t> offset,
    int timeout_seconds
) {
    const std::string host = "api.telegram.org";
    const std::string port = "443";

    std::string target =
        "/bot" + token_ +
        "/getUpdates?timeout=" + std::to_string(timeout_seconds) +
        "&allowed_updates=%5B%22message%22%5D";

    if (offset.has_value()) {
        target += "&offset=" + std::to_string(*offset);
    }

    tcp::resolver resolver{io_};
    beast::ssl_stream<tcp::socket> stream{io_, ctx_};

    const auto results =
        co_await resolver.async_resolve(host, port, asio::use_awaitable);

    co_await asio::async_connect(
        stream.next_layer(),
        results.begin(),
        results.end(),
        asio::use_awaitable
    );

    if (!SSL_set_tlsext_host_name(
            stream.native_handle(),
            host.c_str())) {
        throw beast::system_error(
            beast::error_code(
                static_cast<int>(::ERR_get_error()),
                asio::error::get_ssl_category()
            ),
            "Failed to set Telegram SNI hostname"
        );
    }

    co_await stream.async_handshake(
        ssl::stream_base::client,
        asio::use_awaitable
    );

    http::request<http::empty_body> req{
        http::verb::get,
        target,
        11
    };

    req.set(http::field::host, host);
    req.set(http::field::user_agent, BOOST_BEAST_VERSION_STRING);

    co_await http::async_write(stream, req, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> res;

    co_await http::async_read(
        stream,
        buffer,
        res,
        asio::use_awaitable
    );

    if (res.result() != http::status::ok) {
        throw std::runtime_error(
            "Telegram getUpdates failed: HTTP " +
            std::to_string(res.result_int()) +
            " body=" +
            res.body()
        );
    }

    const auto j = nlohmann::json::parse(res.body());

    if (!j.at("ok").get<bool>()) {
        throw std::runtime_error(
            "Telegram getUpdates returned ok=false: " + res.body()
        );
    }

    std::vector<TelegramIncomingMessage> result;

    for (const auto& update : j.at("result")) {
        if (!update.contains("update_id")) {
            continue;
        }

        if (!update.contains("message")) {
            continue;
        }

        const auto& message = update.at("message");

        if (!message.contains("chat") ||
            !message.at("chat").contains("id")) {
            continue;
        }

        if (!message.contains("text") ||
            !message.at("text").is_string()) {
            continue;
        }

        result.push_back(TelegramIncomingMessage{
            .update_id = update.at("update_id").get<std::int64_t>(),
            .chat_id = std::to_string(
                message.at("chat").at("id").get<std::int64_t>()
            ),
            .text = message.at("text").get<std::string>()
        });
    }

    beast::error_code ec;
    co_await stream.async_shutdown(
        asio::redirect_error(asio::use_awaitable, ec)
    );

    co_return result;
}