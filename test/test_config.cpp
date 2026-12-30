#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <limits>
#include <type_traits>

#include <keikoupp/config.hpp>
#include <keikoupp/event.hpp>

using namespace keikoupp;

// analyzer<...> とは独立に、config.hpp / event.hpp の NTTP 利用可否のみを検証する。
template <TimeMode M>
struct mode_tag {};

template <Config C>
struct config_tag {};

TEST_CASE("Config has expected default-construction and fields") {
    constexpr Config c{0.1, 1.0, 4.0, 0.5, 3.0, 20, 3};
    STATIC_REQUIRE(std::is_aggregate_v<Config>);
    STATIC_REQUIRE(c.alpha == 0.1);
    STATIC_REQUIRE(c.spike_k == 1.0);
    STATIC_REQUIRE(c.spike_h == 4.0);
    STATIC_REQUIRE(c.shift_k == 0.5);
    STATIC_REQUIRE(c.shift_h == 3.0);
    STATIC_REQUIRE(c.window == 20);
    STATIC_REQUIRE(c.spike_confirm == 3);
    STATIC_REQUIRE(Config{}.alpha == 0.0);
    STATIC_REQUIRE(Config{}.spike_confirm == 0);

    STATIC_REQUIRE(std::is_same_v<decltype(c.alpha), double>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.spike_k), double>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.spike_h), double>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.shift_k), double>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.shift_h), double>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.window), std::size_t>);
    STATIC_REQUIRE(std::is_same_v<decltype(c.spike_confirm), std::size_t>);
    STATIC_REQUIRE(sizeof(Config) == 5 * sizeof(double) + 2 * sizeof(std::size_t));
}

TEST_CASE("config validation accepts valid values and rejects invalid ones") {
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();
    STATIC_REQUIRE(detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(detail::valid_config(Config{1.0, 0.0, 0.0, 0.0, 0.0, 2, 1}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.0, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{-0.1, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{1.1, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{nan, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{inf, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{-inf, 1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, -1.0, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, nan, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, inf, 4.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, -1.0, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, nan, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, inf, 0.5, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, -1.0, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, nan, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, inf, 3.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, -1.0, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, nan, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, inf, 20, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, 3.0, 0, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, 3.0, 1, 3}));
    STATIC_REQUIRE(!detail::valid_config(Config{0.1, 1.0, 4.0, 0.5, 3.0, 20, 0}));
}

TEST_CASE("time_mode and event are scoped enums usable in NTTP") {
    STATIC_REQUIRE(std::is_enum_v<TimeMode>);
    STATIC_REQUIRE(std::is_enum_v<event>);
    STATIC_REQUIRE(!std::is_convertible_v<int, TimeMode>);
    STATIC_REQUIRE(!std::is_convertible_v<int, event>);
    STATIC_REQUIRE(TimeMode::fixed != TimeMode::realtime);
    STATIC_REQUIRE(event::none != event::spike);
    STATIC_REQUIRE(event::spike != event::shift_up);
    STATIC_REQUIRE(event::shift_up != event::shift_down);
    STATIC_REQUIRE(event::shift_down != event::trend_up);
    STATIC_REQUIRE(event::trend_up != event::trend_down);

    STATIC_REQUIRE(std::is_same_v<mode_tag<TimeMode::fixed>, mode_tag<TimeMode::fixed>>);
    STATIC_REQUIRE(std::is_same_v<mode_tag<TimeMode::realtime>,
                                  decltype(mode_tag<TimeMode::realtime>{})>);

    // analyzer の代替: Config を NTTP として扱えることを検証する。
    STATIC_REQUIRE(std::is_same_v<config_tag<Config{0.1, 1, 4, 0.5, 3, 20, 3}>,
                                  config_tag<Config{0.1, 1, 4, 0.5, 3, 20, 3}>>);
}