//
// Created by morgo on 12.05.2026.
//

#include "ServiceCoroutines.hpp"
#include "AlertEngine.hpp"
#include "BinanceParser.hpp"
#include "BookSnapshot.hpp"
#include "TelegramNotifier.hpp"
#include "WebSocketClient.hpp"
#include "NotificationQueue.hpp"

#include <nlohmann/json.hpp>
#include <vector>
#include <iostream>

namespace {
std::string make_set_combined_request(std::int64_t id) {
    nlohmann::json request{
        {"method", "SET_PROPERTY"},
        {"params", nlohmann::json::array({"combined", true})},
        {"id", id}
    };

    return request.dump();
}

std::string make_subscribe_request(std::vector<std::string> streams, std::int64_t id) {
    nlohmann::json request{
        {"method", "SUBSCRIBE"},
        {"params", std::move(streams)},
        {"id", id}
    };

    return request.dump();
}

asio::awaitable<void> wait_for_success_response(WebSocketClient& client, std::int64_t expected_id) {
    for (;;) {
        const auto message = co_await client.read_message();

        const auto j = nlohmann::json::parse(message);

        if (!j.is_object() || !j.contains("id")) {
            std::cout << "setup ignored message: " << message << '\n';
            continue;
        }

        const auto id = j.at("id").get<std::int64_t>();

        if (id != expected_id) {
            std::cout << "setup ignored response with id=" << id << '\n';
            continue;
        }

        if (j.contains("result") && j.at("result").is_null()) {
            co_return;
        }

        throw std::runtime_error(
            "Binance control request failed: " + message
            );
    }
}
}

asio::awaitable<void> ServiceCoroutines::run_market_data(asio::io_context& io,
                                                         bool& stop_requested,
                                                         std::shared_ptr<WebSocketClient>& current_client,
                                                         NotificationQueue& notifications) {
    const std::string host = "stream.binance.com";
    const std::string port = "9443";
    const std::string target = "/ws";

    // Создаём отдельные AlertEngine для каждого символа
    std::unordered_map<std::string, AlertEngine> alert_engines;

    // Добавляем алерты для BTC
    alert_engines["btcusdt"].add_rule(AlertRule{
        .name = "BTC above 81600",
        .type = AlertType::PriceAbove,
        .threshold = 81600.0,
        .symbol = "btcusdt"
    });
    alert_engines["btcusdt"].add_rule(AlertRule{
        .name = "BTC below 81500",
        .type = AlertType::PriceBelow,
        .threshold = 81500.0,
        .symbol = "btcusdt"
    });
    alert_engines["btcusdt"].add_rule(AlertRule{
        .name = "BTC spread above 1 USDT",
        .type = AlertType::SpreadAbove,
        .threshold = 1.0,
        .symbol = "btcusdt"
    });

    // Добавляем алерты для ETH
    alert_engines["ethusdt"].add_rule(AlertRule{
        .name = "ETH volume above 100",
        .type = AlertType::VolumeAbove,
        .threshold = 100.0,
        .symbol = "ethusdt"
    });

    // Добавляем алерты для SOL
    alert_engines["solusdt"].add_rule(AlertRule{
        .name = "SOL price change > 2%",
        .type = AlertType::PriceChangePercentAbove,
        .threshold = 2.0,
        .previous_price = 100.0, // Начальная цена (можно обновлять)
        .symbol = "solusdt"
    });

    constexpr auto reconnect_delay = std::chrono::seconds{3};

    while (!stop_requested) {
        bool should_close = false;

        try {
            std::cout << "connecting...\n";

            current_client = std::make_shared<WebSocketClient>(io, host, port, target);

            co_await current_client->connect();
            co_await current_client->write_message(make_set_combined_request(1));

            co_await wait_for_success_response(*current_client, 1);

            co_await current_client->write_message(
                make_subscribe_request(
                    {
                        "ethusdt@depth5@100ms",
                        "solusdt@depth5@100ms",
                        "btcusdt@depth5@100ms",
                    },
                    2
                    )
                );

            co_await wait_for_success_response(
                *current_client,
                2
                );

            std::cout << "dynamic subscriptions configured\n";

            std::cout << "subscribed to all streams\n";

            while (!stop_requested) {
                const auto message = co_await current_client->read_message();

                try {
                    const auto event = BinanceParser::parse_combined_partial_book_depth(message);
                    const auto& symbol = event.symbol;

                    const auto& snapshot = event.snapshot;

                    if (snapshot.bids.empty() || snapshot.asks.empty()) {
                        std::cerr << "empty book snapshot\n";
                        continue;
                    }

                    TopOfBook top_of_book = make_top_of_book(snapshot);

                    // Проверяем алерты для текущего символа
                    auto alerts = alert_engines[symbol].evaluate(top_of_book, symbol);

                    for (const auto& alert : alerts) {
                        std::cout << alert.message << '\n';
                        notifications.push(alert.message);
                    }

                    std::cout
                        << "[" << symbol << "] "
                        << "update=" << snapshot.last_update_id
                        << " | bid=" << top_of_book.bid.price
                        << " x " << top_of_book.bid.quantity
                        << " | ask=" << top_of_book.ask.price
                        << " x " << top_of_book.ask.quantity
                        << " | spread=" << top_of_book.spread
                        << " | mid=" << top_of_book.mid
                        << '\n';
                } catch (const std::exception& e) {
                    std::cerr << "parse error: " << e.what() << '\n';
                    std::cerr << "raw message: " << message << '\n';
                }
            }

            should_close = true;
        } catch (const std::exception& e) {
            if (stop_requested) {
                std::cerr << "shutdown requested, stopping read loop: " << e.what() << '\n';
                should_close = true;
            } else {
                std::cerr << "connection error: " << e.what() << '\n';
            }
        }

        if (current_client && should_close) {
            try {
                co_await current_client->close();
            } catch (const std::exception& e) {
                std::cerr << "close error: " << e.what() << '\n';
            }
        }

        current_client.reset();

        if (stop_requested) {
            break;
        }

        std::cerr << "reconnect in " << reconnect_delay.count() << " seconds...\n";

        co_await sleep_for(reconnect_delay);
    }

    notifications.close();
    std::cout << "market data stopped\n";
}


asio::awaitable<void> ServiceCoroutines::sleep_for(std::chrono::seconds delay) {
    auto executor = co_await asio::this_coro::executor;

    asio::steady_timer timer{executor};
    timer.expires_after(delay);

    co_await timer.async_wait(asio::use_awaitable);
}

asio::awaitable<void> ServiceCoroutines::run_telegram_sender(asio::io_context& io,
                                                             NotificationQueue& notifications,
                                                             std::string telegram_token,
                                                             std::string telegram_chat_id) {
    TelegramNotifier notifier{io, std::move(telegram_token), std::move(telegram_chat_id)};

    for (;;) {
        auto message = co_await notifications.pop();

        if (!message.has_value()) {
            break;
        }

        try {
            co_await notifier.send_message(*message);
            std::cout << "notification message sent\n";
        } catch (const std::exception& e) {
            std::cerr << "telegram send error: " << e.what() << '\n';
        }
    }

    std::cout << "telegram sender stopped\n";
}