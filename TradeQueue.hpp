#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <utility>

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/system/error_code.hpp>

#include "TradingTypes.hpp"

namespace asio = boost::asio;

class TradeQueue {
public:
    explicit TradeQueue(asio::io_context& io, std::size_t max_size = 128)
        : max_size_{max_size}, wait_timer_{io} {
        wait_timer_.expires_at(std::chrono::steady_clock::time_point::max());
    }

    void push(TradeCommand command) {
        if (closed_) {
            return;
        }

        if (items_.size() >= max_size_) {
            items_.pop_front();
        }

        items_.push_back(std::move(command));

        boost::system::error_code ignored;
        wait_timer_.cancel(ignored);
    }

    asio::awaitable<std::optional<TradeCommand>> pop() {
        for (;;) {
            if (!items_.empty()) {
                auto command = std::move(items_.front());
                items_.pop_front();
                co_return command;
            }

            if (closed_) {
                co_return std::nullopt;
            }

            boost::system::error_code ec;
            wait_timer_.expires_at(std::chrono::steady_clock::time_point::max());
            co_await wait_timer_.async_wait(asio::redirect_error(asio::use_awaitable, ec));
        }
    }

    void close() {
        closed_ = true;

        boost::system::error_code ignored;
        wait_timer_.cancel(ignored);
    }

    [[nodiscard]] bool closed() const {
        return closed_;
    }

    [[nodiscard]] std::size_t size() const {
        return items_.size();
    }

private:
    std::size_t max_size_{};
    asio::steady_timer wait_timer_;
    std::deque<TradeCommand> items_;
    bool closed_{false};
};
