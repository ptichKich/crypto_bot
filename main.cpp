#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <string>

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/this_coro.hpp>
#include <boost/asio/use_awaitable.hpp>

#include "AlertEngine.hpp"
#include "BinanceParser.hpp"
#include "BookSnapshot.hpp"
#include "NotificationQueue.hpp"
#include "ServiceCoroutines.hpp"
#include "TelegramNotifier.hpp"
#include "WebSocketClient.hpp"

namespace asio = boost::asio;

std::string get_env_or_throw(const char* name) {
    const char* value = std::getenv(name);

    if (value == nullptr || *value == '\0') {
        throw std::runtime_error(std::string{"Missing environment variable: "} + name);
    }

    return std::string{value};
}

int main() {
    try {
        asio::io_context io;

        bool stop_requested = false;
        std::shared_ptr<WebSocketClient> current_client;
        NotificationQueue notifications{io};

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
        });

        asio::co_spawn(io,
                       ServiceCoroutines::run_market_data(io, stop_requested, current_client, notifications),
                       [&](std::exception_ptr ep) {
                           if (!ep) {
                               return;
                           }

                           try {
                               std::rethrow_exception(ep);
                           } catch (const std::exception& e) {
                               std::cerr << "fatal coroutine error: " << e.what() << '\n';
                           }
                       });

        const auto token = get_env_or_throw("TELEGRAM_BOT_TOKEN");
        const auto chat_id = get_env_or_throw("TELEGRAM_CHAT_ID");

        asio::co_spawn(
            io,
            ServiceCoroutines::run_telegram_sender(io, notifications, token, chat_id),
            [](std::exception_ptr ep) {
                if (!ep) {
                    return;
                }

                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception& e) {
                    std::cerr << "fatal telegram sender coroutine error: " << e.what() << '\n';
                }
            });
        io.run();
    } catch (const std::exception& e) {
        std::cerr << "main error: " << e.what() << '\n';
    }

    return 0;
}