//
// Created by morgo on 12.05.2026.
//

#include "ServiceCoroutines.hpp"

#include "AlertEngine.hpp"
#include "BinanceParser.hpp"
#include "BinanceSpotRestClient.hpp"
#include "BookSnapshot.hpp"
#include "NotificationQueue.hpp"
#include "TelegramNotifier.hpp"
#include "TradeQueue.hpp"
#include "TradeRuleEngine.hpp"
#include "TradingTypes.hpp"
#include "WebSocketClient.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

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

        throw std::runtime_error("Binance control request failed: " + message);
    }
}

std::string make_trade_trigger_message(const TradeCommand& command) {
    std::ostringstream out;
    out << "[TRADE TRIGGER] "
        << command.rule_name
        << " | symbol=" << command.symbol
        << " | side=" << to_string(command.side)
        << " | " << to_string(command.amount_kind) << '=' << command.amount
        << " | trigger=" << command.trigger_price
        << " | observed=" << command.observed_price;
    return out.str();
}

std::string make_trade_result_message(const TradeCommand& command, const TradeExecutionResult& result) {
    std::ostringstream out;
    out << (result.ok ? "[TRADE OK] " : "[TRADE ERROR] ")
        << "mode=" << to_string(result.mode)
        << " | rule=" << command.rule_name
        << " | symbol=" << command.symbol
        << " | side=" << to_string(command.side)
        << " | " << to_string(command.amount_kind) << '=' << command.amount
        << " | trigger=" << command.trigger_price
        << " | observed=" << command.observed_price;

    if (result.http_status != 0) {
        out << " | http=" << result.http_status;
    }

    if (!result.error_message.empty()) {
        out << " | error=" << result.error_message;
    } else if (!result.response_body.empty()) {
        out << " | response=" << result.response_body;
    }

    return out.str();
}

} // namespace

asio::awaitable<void> ServiceCoroutines::run_market_data(
    asio::io_context& io,
    bool& stop_requested,
    std::shared_ptr<WebSocketClient>& current_client,
    NotificationQueue& notifications,
    TradeQueue& trades
) {
    const std::string host = "stream.binance.com";
    const std::string port = "9443";
    const std::string target = "/ws";

    // Текущие алерты оставлены как были. Их можно потом убрать или вынести в конфиг.
    std::unordered_map<std::string, AlertEngine> alert_engines;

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

    alert_engines["ethusdt"].add_rule(AlertRule{
        .name = "ETH volume above 100",
        .type = AlertType::VolumeAbove,
        .threshold = 100.0,
        .symbol = "ethusdt"
    });

    alert_engines["solusdt"].add_rule(AlertRule{
        .name = "SOL price change > 2%",
        .type = AlertType::PriceChangePercentAbove,
        .threshold = 2.0,
        .previous_price = 100.0,
        .symbol = "solusdt"
    });

    // Торговые правила. По умолчанию они выключены, чтобы бот не отправил ордер случайно.
    // Включи нужное правило, выставив .enabled = true, и сначала запусти в BINANCE_TRADING_MODE=validate.
    TradeRuleEngine trade_rules;
    trade_rules.add_rule(TradeRule{
        .name = "Sell 0.0002 BTC above 82000",
        .symbol = "btcusdt",
        .side = TradeSide::Sell,
        .trigger = TradeTrigger::PriceAbove,
        .trigger_price = 77000.0,
        .amount_kind = TradeAmountKind::BaseQuantity,
        .amount = "0.0002",
        .enabled = true,
        .one_shot = true,
    });

    trade_rules.add_rule(TradeRule{
        .name = "Buy BTC for 25 USDT below 80000",
        .symbol = "btcusdt",
        .side = TradeSide::Buy,
        .trigger = TradeTrigger::PriceBelow,
        .trigger_price = 80000.0,
        .amount_kind = TradeAmountKind::QuoteOrderQty,
        .amount = "25",
        .enabled = true,
        .one_shot = true,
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

            co_await wait_for_success_response(*current_client, 2);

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

                    const TopOfBook top_of_book = make_top_of_book(snapshot);

                    const auto alerts = alert_engines[symbol].evaluate(top_of_book, symbol);
                    for (const auto& alert : alerts) {
                        std::cout << alert.message << '\n';
                        notifications.push(alert.message);
                    }

                    const auto trade_commands = trade_rules.evaluate(top_of_book, symbol);
                    for (const auto& command : trade_commands) {
                        const auto trigger_message = make_trade_trigger_message(command);
                        std::cout << trigger_message << '\n';
                        notifications.push(trigger_message);
                        trades.push(command);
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
    trades.close();
    std::cout << "market data stopped\n";
}

asio::awaitable<void> ServiceCoroutines::sleep_for(std::chrono::seconds delay) {
    auto executor = co_await asio::this_coro::executor;

    asio::steady_timer timer{executor};
    timer.expires_after(delay);

    co_await timer.async_wait(asio::use_awaitable);
}

asio::awaitable<void> ServiceCoroutines::run_telegram_sender(
    asio::io_context& io,
    NotificationQueue& notifications,
    std::string telegram_token,
    std::string telegram_chat_id
) {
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

asio::awaitable<void> ServiceCoroutines::run_trade_executor(
    asio::io_context& io,
    TradeQueue& trades,
    NotificationQueue& notifications,
    std::string binance_api_key,
    std::string binance_private_key_path,
    std::string trading_mode_text
) {
    const TradingMode mode = parse_trading_mode(trading_mode_text);
    BinanceSpotRestClient rest_client{
        io,
        std::move(binance_api_key),
        std::move(binance_private_key_path),
        mode
    };

    std::cout << "trade executor started in mode=" << to_string(mode) << '\n';

    for (;;) {
        auto command = co_await trades.pop();
        if (!command.has_value()) {
            break;
        }

        try {
            const auto result = co_await rest_client.place_market_order(*command);
            const auto result_message = make_trade_result_message(*command, result);
            std::cout << result_message << '\n';
            notifications.push(result_message);
        } catch (const std::exception& e) {
            TradeExecutionResult result;
            result.ok = false;
            result.mode = mode;
            result.error_message = e.what();
            const auto result_message = make_trade_result_message(*command, result);
            std::cerr << result_message << '\n';
            notifications.push(result_message);
        }
    }

    std::cout << "trade executor stopped\n";
}
