cmake_minimum_required(VERSION 3.22)

project(crypto_bot LANGUAGES CXX)

# Если build type не указан, по умолчанию делаем Debug.
# Это актуально для Ninja/Makefile. В CLion тоже нормально.
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
            Debug
            Release
            RelWithDebInfo
            MinSizeRel
    )
endif()

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

find_package(Boost REQUIRED COMPONENTS system)
find_package(OpenSSL REQUIRED)

add_executable(crypto_bot
        main.cpp
        WebSocketClient.cpp
        BinanceParser.cpp
        AlertEngine.cpp
        TelegramNotifier.cpp
        ServiceCoroutines.cpp
        BookSnapshot.cpp
        MarketDataEvent.hpp
        TradingTypes.hpp
        TradeRuleEngine.hpp
        TradeRuleEngine.cpp
        TradeQueue.hpp
        BinanceSpotRestClient.hpp
        BinanceSpotRestClient.cpp
        TelegramUpdatesClient.hpp
        TelegramUpdatesClient.cpp
        TelegramTradingCommand.hpp
        TelegramTradingCommandParser.hpp
        TelegramTradingCommandParser.cpp
        BotState.hpp
        AccountBalance.hpp
)

target_compile_features(crypto_bot PRIVATE cxx_std_20)

target_compile_definitions(crypto_bot
        PRIVATE
        BOOST_ASIO_HAS_CO_AWAIT
)

target_link_libraries(crypto_bot
        PRIVATE
        Boost::system
        OpenSSL::SSL
        OpenSSL::Crypto
)


target_compile_definitions(crypto_bot
        PRIVATE
        $<$<CONFIG:Debug>:CRYPTO_BOT_DEBUG>
        $<$<CONFIG:Release>:CRYPTO_BOT_RELEASE>
)