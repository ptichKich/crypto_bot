#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

#include "NotificationQueue.hpp"
#include "ServiceCoroutines.hpp"
#include "TradeQueue.hpp"
#include "TradeRuleEngine.hpp"
#include "TradingTypes.hpp"
#include "WebSocketClient.hpp"
#include "BotState.hpp"

namespace asio = boost::asio;

std::string get_env_or_throw(const char* name) {
    const char* value = std::getenv(name);

    if (value == nullptr || *value == '\0') {
        throw std::runtime_error(std::string{"Missing environment variable: "} + name);
    }

    return std::string{value};
}

std::string get_env_or_default(const char* name, std::string default_value) {
    const char* value = std::getenv(name);

    if (value == nullptr || *value == '\0') {
        return default_value;
    }

    return std::string{value};
}

int main() {
    try {
        asio::io_context io;

        bool stop_requested = false;
        std::shared_ptr<WebSocketClient> current_client;
        NotificationQueue notifications{io};
        TradeQueue trades{io};
        TradeRuleEngine trade_rules;
        BotState bot_state;

        const auto telegram_token = get_env_or_throw("TELEGRAM_BOT_TOKEN");
        const auto telegram_chat_id = get_env_or_throw("TELEGRAM_CHAT_ID");

        const auto trading_mode_text = get_env_or_default("TRADING_MODE", "dry-run");
        const auto trading_mode = parse_trading_mode(trading_mode_text);

        std::string binance_api_key;
        std::string binance_private_key_path;

        if (trading_mode != TradingMode::DryRun) {
            binance_api_key = get_env_or_throw("BINANCE_API_KEY");
            binance_private_key_path = get_env_or_throw("BINANCE_PRIVATE_KEY_PATH");
        } else {
            binance_api_key = get_env_or_default("BINANCE_API_KEY", "");
            binance_private_key_path = get_env_or_default("BINANCE_PRIVATE_KEY_PATH", "");
        }

        BinanceSpotRestClient rest_client{
            io,
            std::move(binance_api_key),
            std::move(binance_private_key_path),
            trading_mode
        };

        asio::signal_set signals{io, SIGINT, SIGTERM};

        signals.async_wait([&](const boost::system::error_code& ec, int signal_number) {
            if (ec) {
                return;
            }

            std::cerr << "\nshutdown signal received: " << signal_number << '\n';

            stop_requested = true;

            if (current_client) {
                current_client->cancel();
            }

            notifications.close();
            trades.close();
        });

        asio::co_spawn(
            io,
            ServiceCoroutines::run_market_data(io,
                                               stop_requested,
                                               current_client,
                                               notifications,
                                               trade_rules,
                                               trades,
                                               bot_state),
            [&](std::exception_ptr ep) {
                if (!ep) {
                    return;
                }

                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception& e) {
                    std::cerr << "fatal market data coroutine error: " << e.what() << '\n';
                }

                notifications.close();
                trades.close();
            }
            );

        asio::co_spawn(
            io,
            ServiceCoroutines::run_telegram_sender(io, notifications, bot_state, telegram_token, telegram_chat_id),
            [](std::exception_ptr ep) {
                if (!ep) {
                    return;
                }

                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception& e) {
                    std::cerr << "fatal telegram sender coroutine error: " << e.what() << '\n';
                }
            }
            );

        asio::co_spawn(
            io,
            ServiceCoroutines::run_trade_executor(
                io,
                trades,
                notifications,
                bot_state,
                rest_client,
                binance_api_key,
                binance_private_key_path,
                trading_mode_text
                ),
            [](std::exception_ptr ep) {
                if (!ep) {
                    return;
                }

                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception& e) {
                    std::cerr << "fatal trade executor coroutine error: " << e.what() << '\n';
                }
            }
            );

        asio::co_spawn(
            io,
            ServiceCoroutines::run_telegram_command_receiver(
                io,
                stop_requested,
                trade_rules,
                notifications,
                bot_state,
                rest_client,
                telegram_token,
                telegram_chat_id
                ),
            [](std::exception_ptr ep) {
                if (!ep) {
                    return;
                }

                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception& e) {
                    std::cerr << "fatal telegram command reciever coroutine error: " << e.what() << '\n';
                }
            });

        io.run();
    } catch (const std::exception& e) {
        std::cerr << "main error: " << e.what() << '\n';
    }

    return 0;
}