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
#include "TelegramUpdatesClient.hpp"
#include "TelegramTradingCommandParser.hpp"
#include "TradeRuleEngine.hpp"
#include "TradingTypes.hpp"

#include <optional>
#include <sstream>
#include <unordered_set>

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "BotState.hpp"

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
    TradeRuleEngine& trade_rules,
    TradeQueue& trades,
    BotState& bot_state
    ) {
    const std::string host = "stream.binance.com";
    const std::string port = "9443";
    const std::string target = "/ws";

    // Текущие алерты оставлены как были. Их можно потом убрать или вынести в конфиг.
    std::unordered_map<std::string, AlertEngine> alert_engines;

    // alert_engines["btcusdt"].add_rule(AlertRule{
    //     .name = "BTC above 81600",
    //     .type = AlertType::PriceAbove,
    //     .threshold = 81600.0,
    //     .symbol = "btcusdt"
    // });
    // alert_engines["btcusdt"].add_rule(AlertRule{
    //     .name = "BTC below 81500",
    //     .type = AlertType::PriceBelow,
    //     .threshold = 81500.0,
    //     .symbol = "btcusdt"
    // });
    // alert_engines["btcusdt"].add_rule(AlertRule{
    //     .name = "BTC spread above 1 USDT",
    //     .type = AlertType::SpreadAbove,
    //     .threshold = 1.0,
    //     .symbol = "btcusdt"
    // });
    //
    // alert_engines["ethusdt"].add_rule(AlertRule{
    //     .name = "ETH volume above 100",
    //     .type = AlertType::VolumeAbove,
    //     .threshold = 100.0,
    //     .symbol = "ethusdt"
    // });
    //
    // alert_engines["solusdt"].add_rule(AlertRule{
    //     .name = "SOL price change > 2%",
    //     .type = AlertType::PriceChangePercentAbove,
    //     .threshold = 2.0,
    //     .previous_price = 100.0,
    //     .symbol = "solusdt"
    // });

    // Торговые правила. По умолчанию они выключены, чтобы бот не отправил ордер случайно.
    // Включи нужное правило, выставив .enabled = true, и сначала запусти в BINANCE_TRADING_MODE=validate.
    // trade_rules.add_rule(TradeRule{
    //     .name = "Sell 0.0002 BTC above 82000",
    //     .symbol = "btcusdt",
    //     .side = TradeSide::Sell,
    //     .trigger = TradeTrigger::PriceAbove,
    //     .trigger_price = 82000.0,
    //     .amount_kind = TradeAmountKind::BaseQuantity,
    //     .amount = "0.0002",
    //     .enabled = true,
    //     .one_shot = true,
    // });
    //
    // trade_rules.add_rule(TradeRule{
    //     .name = "Buy BTC for 25 USDT below 80000",
    //     .symbol = "btcusdt",
    //     .side = TradeSide::Buy,
    //     .trigger = TradeTrigger::PriceBelow,
    //     .trigger_price = 80000.0,
    //     .amount_kind = TradeAmountKind::QuoteOrderQty,
    //     .amount = "25",
    //     .enabled = true,
    //     .one_shot = true,
    // });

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
            bot_state.market_ws_connected = true;

            while (!stop_requested) {
                const auto message = co_await current_client->read_message();

                try {
                    const auto event = BinanceParser::parse_combined_partial_book_depth(message);
                    const auto& symbol = event.symbol;
                    const auto& snapshot = event.snapshot;
                    auto& state = bot_state.symbols[symbol];

                    if (snapshot.bids.empty() || snapshot.asks.empty()) {
                        std::cerr << "empty book snapshot\n";
                        continue;
                    }

                    const TopOfBook top_of_book = make_top_of_book(snapshot);
                    state.last_update = std::chrono::steady_clock::now();
                    state.top = top_of_book;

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
    BotState& bot_state,
    std::string telegram_token,
    std::string telegram_chat_id
    ) {
    TelegramNotifier notifier{io, std::move(telegram_token), std::move(telegram_chat_id)};
    co_await notifier.send_message("bot engine started\n");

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

    co_await notifier.send_message("bot engine stopped\n");
    std::cout << "telegram sender stopped\n";
}

asio::awaitable<void> ServiceCoroutines::run_trade_executor(
    asio::io_context& io,
    TradeQueue& trades,
    NotificationQueue& notifications,
    BotState& bot_state,
    BinanceSpotRestClient& rest_client,
    std::string binance_api_key,
    std::string binance_private_key_path,
    std::string trading_mode_text
    ) {
    const TradingMode mode = parse_trading_mode(trading_mode_text);


    const std::string mode_string = to_string(mode);
    std::cout << "trade executor started in mode=" << mode_string << '\n';
    bot_state.trading_mode = mode_string;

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

asio::awaitable<void> ServiceCoroutines::run_telegram_command_receiver(
    asio::io_context& io,
    bool& stop_requested,
    TradeRuleEngine& trade_rules,
    NotificationQueue& notifications,
    BotState& bot_state,
    BinanceSpotRestClient& rest_client,
    std::string telegram_token,
    std::string allowed_chat_id
    ) {
    TelegramUpdatesClient updates{
        io,
        std::move(telegram_token)
    };

    std::optional<std::int64_t> offset;

    // На старте пропускаем старый backlog.
    // offset=-1 берёт обновления с конца очереди и забывает предыдущие.
    {
        const auto pending =
            co_await updates.get_updates(-1, 0);

        if (!pending.empty()) {
            offset = pending.back().update_id + 1;
        }
    }

    const std::unordered_set<std::string> supported_symbols{
        "btcusdt",
        "ethusdt",
        "solusdt"
    };

    while (!stop_requested) {
        std::vector<TelegramIncomingMessage> messages;

        bool get_updates_failed = false;

        try {
            messages = co_await updates.get_updates(offset, 25);
        } catch (const std::exception& e) {
            std::cerr
                << "telegram getUpdates error: "
                << e.what()
                << '\n';

            get_updates_failed = true;
        }

        if (get_updates_failed) {
            co_await sleep_for(std::chrono::seconds{3});
            continue;
        }

        for (const auto& message : messages) {
            offset = message.update_id + 1;

            if (message.chat_id != allowed_chat_id) {
                std::cerr
                    << "ignored telegram command from chat_id="
                    << message.chat_id
                    << '\n';
                continue;
            }

            const auto command =
                TelegramTradingCommandParser::parse(message.text);

            switch (command.type) {
            case TelegramTradingCommandType::Status: {
                std::ostringstream out;
                out << "bot engine status:\n";
                out << "market ws connected: "
                    << (bot_state.market_ws_connected ? "yes" : "no")
                    << "\n\n";
                out << "trading mode: " << bot_state.trading_mode << "\n\n";
                out << "symbols:\n";

                const auto& symbols = bot_state.symbols;
                const auto now = std::chrono::steady_clock::now();

                for (const auto& [symbol, state] : symbols) {
                    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - state.last_update);
                    out << symbol << " " << "mid=" << state.top.mid << " " << "age=" << age.count() << "ms\n";
                }
                notifications.push(out.str());
                break;
            }

            case TelegramTradingCommandType::Balance: {
                try {
                    const auto account =
                        co_await rest_client.fetch_account_balance();

                    std::ostringstream out;
                    out << "balances:\n";

                    if (account.balances.empty()) {
                        out << "no non-zero balances\n";
                    }

                    for (const auto& balance : account.balances) {
                        out
                            << balance.asset
                            << " free=" << balance.free
                            << " locked=" << balance.locked
                            << '\n';
                    }

                    notifications.push(out.str());

                } catch (const std::exception& e) {
                    notifications.push(
                        std::string{"balance error: "} + e.what()
                    );
                }

                break;
            }

            case TelegramTradingCommandType::BuyBelow: {
                if (!supported_symbols.contains(command.symbol)) {
                    notifications.push(
                        "symbol is not subscribed: " + command.symbol
                        );
                    break;
                }

                const auto id = trade_rules.add_rule(TradeRule{
                    .name =
                    "Telegram BUY " + command.symbol +
                    " below " + std::to_string(command.trigger_price),
                    .symbol = command.symbol,
                    .side = TradeSide::Buy,
                    .trigger = TradeTrigger::PriceBelow,
                    .trigger_price = command.trigger_price,
                    .amount_kind = TradeAmountKind::QuoteOrderQty,
                    .amount = command.amount,
                    .enabled = true,
                    .one_shot = true
                });

                notifications.push(
                    "trade rule #" + std::to_string(id) +
                    " added: BUY " + command.symbol +
                    " below " + std::to_string(command.trigger_price) +
                    " for " + command.amount + " USDT"
                    );

                break;
            }

            case TelegramTradingCommandType::SellAbove: {
                if (!supported_symbols.contains(command.symbol)) {
                    notifications.push(
                        "symbol is not subscribed: " + command.symbol
                        );
                    break;
                }

                const auto id = trade_rules.add_rule(TradeRule{
                    .name =
                    "Telegram SELL " + command.symbol +
                    " above " + std::to_string(command.trigger_price),
                    .symbol = command.symbol,
                    .side = TradeSide::Sell,
                    .trigger = TradeTrigger::PriceAbove,
                    .trigger_price = command.trigger_price,
                    .amount_kind = TradeAmountKind::BaseQuantity,
                    .amount = command.amount,
                    .enabled = true,
                    .one_shot = true
                });

                notifications.push(
                    "trade rule #" + std::to_string(id) +
                    " added: SELL " + command.amount + " " +
                    command.symbol +
                    " above " + std::to_string(command.trigger_price)
                    );

                break;
            }

            case TelegramTradingCommandType::Rules: {
                const auto rules = trade_rules.list_rules();

                if (rules.empty()) {
                    notifications.push("no active trade rules");
                    break;
                }

                std::ostringstream out;
                out << "active trade rules:\n";

                for (const auto& rule : rules) {
                    out
                        << "#" << rule.id
                        << " | " << rule.symbol
                        << " | "
                        << (rule.side == TradeSide::Buy ? "BUY" : "SELL")
                        << " | "
                        << (rule.trigger == TradeTrigger::PriceBelow
                                ? "below "
                                : "above ")
                        << rule.trigger_price
                        << " | amount=" << rule.amount
                        << '\n';
                }

                notifications.push(out.str());
                break;
            }

            case TelegramTradingCommandType::CancelRule: {
                const bool removed =
                    trade_rules.remove_rule(command.rule_id);

                notifications.push(
                    removed
                        ? "trade rule #" +
                          std::to_string(command.rule_id) +
                          " removed"
                        : "trade rule #" +
                          std::to_string(command.rule_id) +
                          " not found"
                    );

                break;
            }

            case TelegramTradingCommandType::CancelAllRules: {
                const bool removed = trade_rules.remove_all_rules();
                notifications.push(
                    removed ? "all trade rules removed" : "no active trade rules"
                    );
                break;
            }

            case TelegramTradingCommandType::Help: {
                notifications.push(
                    "commands:\n"
                    "/buy_below <symbol> <price> <usdt_amount>\n"
                    "/sell_above <symbol> <price> <base_quantity>\n"
                    "/rules\n"
                    "/cancel_rule <id>\n"
                    "/cancel_all_rules\n"
                    "/status\n"
                    "/balance\n"
                    "/help"
                    );
                break;
            }

            case TelegramTradingCommandType::Invalid:
                notifications.push(
                    "invalid command: " + command.error
                    );
                break;
            }
        }
    }

    std::cout << "telegram command receiver stopped\n";
}