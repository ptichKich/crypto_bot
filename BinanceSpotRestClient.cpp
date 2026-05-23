#include "BinanceSpotRestClient.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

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
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace ssl = asio::ssl;
using tcp = asio::ip::tcp;

namespace {
constexpr std::string_view kHost = "api.binance.com";
constexpr std::string_view kPort = "443";
constexpr std::int64_t kRecvWindowMs = 5000;

struct PkeyDeleter {
    void operator()(EVP_PKEY* pkey) const {
        EVP_PKEY_free(pkey);
    }
};

struct MdCtxDeleter {
    void operator()(EVP_MD_CTX* ctx) const {
        EVP_MD_CTX_free(ctx);
    }
};

std::string uppercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

bool is_unreserved(unsigned char ch) {
    return std::isalnum(ch) != 0 || ch == '-' || ch == '_' || ch == '.' || ch == '~';
}

std::string url_encode(std::string_view input) {
    std::ostringstream out;
    out << std::uppercase << std::hex;

    for (unsigned char ch : input) {
        if (is_unreserved(ch)) {
            out << static_cast<char>(ch);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(ch);
        }
    }

    return out.str();
}

std::string base64_encode(const unsigned char* data, std::size_t size) {
    std::string encoded;
    encoded.resize(4 * ((size + 2) / 3));

    const int written = EVP_EncodeBlock(
        reinterpret_cast<unsigned char*>(encoded.data()),
        data,
        static_cast<int>(size)
    );

    if (written < 0) {
        throw std::runtime_error("EVP_EncodeBlock failed");
    }

    encoded.resize(static_cast<std::size_t>(written));
    return encoded;
}

std::string openssl_last_error() {
    const unsigned long code = ERR_get_error();
    if (code == 0) {
        return "unknown OpenSSL error";
    }

    char buffer[256]{};
    ERR_error_string_n(code, buffer, sizeof(buffer));
    return buffer;
}

void set_sni_or_throw(beast::ssl_stream<tcp::socket>& stream, std::string_view host) {
    const std::string host_string{host};
    if (!SSL_set_tlsext_host_name(stream.native_handle(), host_string.c_str())) {
        throw beast::system_error(
            beast::error_code(static_cast<int>(::ERR_get_error()), asio::error::get_ssl_category()),
            "Failed to set Binance REST SNI hostname"
        );
    }
}

asio::awaitable<void> shutdown_tls_stream(beast::ssl_stream<tcp::socket>& stream) {
    beast::error_code ec;
    co_await stream.async_shutdown(asio::redirect_error(asio::use_awaitable, ec));

    // EOF / stream_truncated during TLS shutdown is common when the peer closes first.
    if (ec && ec != asio::error::eof && ec != ssl::error::stream_truncated) {
        throw beast::system_error(ec, "Binance REST TLS shutdown failed");
    }
}

bool is_zero_decimal_string(const std::string& value) {
    try {
        return std::abs(std::stold(value)) < 1e-18L;
    } catch (...) {
        return false;
    }
}

} // namespace

BinanceSpotRestClient::BinanceSpotRestClient(
    asio::io_context& io,
    std::string api_key,
    std::string private_key_path,
    TradingMode mode
)
    : io_{io},
      tls_ctx_{ssl::context::tlsv12_client},
      api_key_{std::move(api_key)},
      private_key_path_{std::move(private_key_path)},
      mode_{mode} {
    tls_ctx_.set_default_verify_paths();
    tls_ctx_.set_verify_mode(ssl::verify_peer);
    tls_ctx_.set_verify_callback(ssl::host_name_verification(std::string{kHost}));
}

asio::awaitable<TradeExecutionResult> BinanceSpotRestClient::place_market_order(
    const TradeCommand& command
) {
    if (mode_ == TradingMode::DryRun) {
        TradeExecutionResult result;
        result.ok = true;
        result.mode = mode_;
        result.response_body = "dry-run: order was not sent";
        co_return result;
    }

    if (api_key_.empty()) {
        throw std::runtime_error("BINANCE_API_KEY is required for validate/live trading mode");
    }

    if (private_key_path_.empty()) {
        throw std::runtime_error("BINANCE_PRIVATE_KEY_PATH is required for validate/live trading mode");
    }

    const std::int64_t server_time_ms = co_await fetch_server_time_ms();
    co_return co_await send_signed_market_order(command, server_time_ms);
}

asio::awaitable<std::int64_t> BinanceSpotRestClient::fetch_server_time_ms() {
    tcp::resolver resolver{io_};
    beast::ssl_stream<tcp::socket> stream{io_, tls_ctx_};

    const auto results = co_await resolver.async_resolve(kHost, kPort, asio::use_awaitable);
    co_await asio::async_connect(stream.next_layer(), results.begin(), results.end(), asio::use_awaitable);

    set_sni_or_throw(stream, kHost);
    co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);

    http::request<http::empty_body> request{http::verb::get, "/api/v3/time", 11};
    request.set(http::field::host, kHost.data());
    request.set(http::field::user_agent, BOOST_BEAST_VERSION_STRING);

    co_await http::async_write(stream, request, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> response;
    co_await http::async_read(stream, buffer, response, asio::use_awaitable);

    if (response.result() != http::status::ok) {
        throw std::runtime_error(
            "Binance server time request failed: HTTP " +
            std::to_string(response.result_int()) + " body=" + response.body()
        );
    }

    const auto body = nlohmann::json::parse(response.body());
    const auto server_time = body.at("serverTime").get<std::int64_t>();

    co_await shutdown_tls_stream(stream);
    co_return server_time;
}

asio::awaitable<TradeExecutionResult> BinanceSpotRestClient::send_signed_market_order(
    const TradeCommand& command,
    std::int64_t server_time_ms
) {
    const std::string symbol = uppercase(command.symbol);
    const std::string side = to_string(command.side);
    const std::string amount_key = to_string(command.amount_kind);

    const std::string query =
        "symbol=" + url_encode(symbol) +
        "&side=" + url_encode(side) +
        "&type=MARKET" +
        "&" + amount_key + "=" + url_encode(command.amount) +
        "&recvWindow=" + std::to_string(kRecvWindowMs) +
        "&timestamp=" + std::to_string(server_time_ms);

    const std::string signature = url_encode(sign_payload_ed25519(query));

    const std::string endpoint =
        mode_ == TradingMode::Validate ? "/api/v3/order/test" : "/api/v3/order";

    const std::string target = endpoint + "?" + query + "&signature=" + signature;

    tcp::resolver resolver{io_};
    beast::ssl_stream<tcp::socket> stream{io_, tls_ctx_};

    const auto results = co_await resolver.async_resolve(kHost, kPort, asio::use_awaitable);
    co_await asio::async_connect(stream.next_layer(), results.begin(), results.end(), asio::use_awaitable);

    set_sni_or_throw(stream, kHost);
    co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);

    http::request<http::empty_body> request{http::verb::post, target, 11};
    request.set(http::field::host, kHost.data());
    request.set(http::field::user_agent, BOOST_BEAST_VERSION_STRING);
    request.set("X-MBX-APIKEY", api_key_);
    request.prepare_payload();

    co_await http::async_write(stream, request, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> response;
    co_await http::async_read(stream, buffer, response, asio::use_awaitable);

    TradeExecutionResult result;
    result.ok = response.result() == http::status::ok;
    result.mode = mode_;
    result.http_status = response.result_int();
    result.response_body = response.body();

    if (!result.ok) {
        result.error_message =
            "Binance order request failed: HTTP " +
            std::to_string(result.http_status) +
            " body=" + result.response_body;
    }

    co_await shutdown_tls_stream(stream);
    co_return result;
}

asio::awaitable<AccountBalance> BinanceSpotRestClient::fetch_account_balance() {
    const auto timestamp = co_await fetch_server_time_ms();

    std::string query =
        "recvWindow=5000"
        "&timestamp=" + std::to_string(timestamp);

    const std::string signature = sign_payload_ed25519(query);

    const std::string target =
        "/api/v3/account?" +
        query +
        "&signature=" +
        url_encode(signature);

    auto response_body = co_await send_signed_get_request(target);

    const auto j = nlohmann::json::parse(response_body);

    AccountBalance account;

    for (const auto& item : j.at("balances")) {
        const auto asset = item.at("asset").get<std::string>();
        const auto free = item.at("free").get<std::string>();
        const auto locked = item.at("locked").get<std::string>();

        if (is_zero_decimal_string(free) && is_zero_decimal_string(locked)) {
            continue;
        }


        account.balances.push_back(AssetBalance{
            .asset = asset,
            .free = free,
            .locked = locked
        });
    }

    co_return account;
}

asio::awaitable<std::string> BinanceSpotRestClient::send_signed_get_request(const std::string& target) {
    tcp::resolver resolver{io_};
    beast::ssl_stream<tcp::socket> stream{io_, tls_ctx_};

    const auto results =
        co_await resolver.async_resolve(kHost, "443", asio::use_awaitable);

    co_await asio::async_connect(
        stream.next_layer(),
        results.begin(),
        results.end(),
        asio::use_awaitable
    );

    if (!SSL_set_tlsext_host_name(stream.native_handle(), kHost.data())) {
        throw beast::system_error(
            beast::error_code(
                static_cast<int>(::ERR_get_error()),
                asio::error::get_ssl_category()
            ),
            "Failed to set Binance REST SNI hostname"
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

    req.set(http::field::host, kHost.data());
    req.set(http::field::user_agent, BOOST_BEAST_VERSION_STRING);
    req.set("X-MBX-APIKEY", api_key_);

    co_await http::async_write(stream, req, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> res;

    co_await http::async_read(
        stream,
        buffer,
        res,
        asio::use_awaitable
    );

    beast::error_code ec;
    co_await stream.async_shutdown(
        asio::redirect_error(asio::use_awaitable, ec)
    );

    if (res.result() != http::status::ok) {
        throw std::runtime_error(
            "Binance GET failed: HTTP " +
            std::to_string(res.result_int()) +
            " body=" +
            res.body()
        );
    }

    co_return res.body();
}

std::string BinanceSpotRestClient::sign_payload_ed25519(std::string_view payload) const {
    FILE* raw_file = std::fopen(private_key_path_.c_str(), "rb");
    if (raw_file == nullptr) {
        throw std::runtime_error("Unable to open Ed25519 private key file: " + private_key_path_);
    }

    std::unique_ptr<FILE, decltype(&std::fclose)> file{raw_file, &std::fclose};

    std::unique_ptr<EVP_PKEY, PkeyDeleter> private_key{
        PEM_read_PrivateKey(file.get(), nullptr, nullptr, nullptr)
    };

    if (!private_key) {
        throw std::runtime_error("Unable to load Ed25519 private key: " + openssl_last_error());
    }

    std::unique_ptr<EVP_MD_CTX, MdCtxDeleter> ctx{EVP_MD_CTX_new()};
    if (!ctx) {
        throw std::runtime_error("EVP_MD_CTX_new failed: " + openssl_last_error());
    }

    if (EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, private_key.get()) != 1) {
        throw std::runtime_error("EVP_DigestSignInit failed: " + openssl_last_error());
    }

    std::size_t signature_size = 0;
    if (EVP_DigestSign(
            ctx.get(),
            nullptr,
            &signature_size,
            reinterpret_cast<const unsigned char*>(payload.data()),
            payload.size()
        ) != 1) {
        throw std::runtime_error("EVP_DigestSign size query failed: " + openssl_last_error());
    }

    std::vector<unsigned char> signature(signature_size);
    if (EVP_DigestSign(
            ctx.get(),
            signature.data(),
            &signature_size,
            reinterpret_cast<const unsigned char*>(payload.data()),
            payload.size()
        ) != 1) {
        throw std::runtime_error("EVP_DigestSign failed: " + openssl_last_error());
    }

    signature.resize(signature_size);
    return base64_encode(signature.data(), signature.size());
}
