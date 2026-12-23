#include "property_game/engine.hpp"
#include "property_game/money.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <stdexcept>
#include <string_view>

using property_game::Money;
using property_game::checked_add;
using property_game::checked_subtract;

namespace {
constexpr auto min_money = std::numeric_limits<Money>::min();
constexpr auto max_money = std::numeric_limits<Money>::max();
}

TEST_CASE("The engine exposes a version independently of the CLI", "[foundation]") {
    const auto version = property_game::engine_version();
    REQUIRE_FALSE(version.empty());
    REQUIRE(version.find('.') != std::string_view::npos);
}

TEST_CASE("Money supports ordinary signed and wide calculations", "[money]") {
    STATIC_REQUIRE(std::numeric_limits<Money>::digits == 63);
    CHECK(checked_add(1500, 200) == 1700);
    CHECK(checked_add(1500, -200) == 1300);
    CHECK(checked_subtract(1500, 200) == 1300);
    CHECK(checked_subtract(50, 100) == -50);
    CHECK(checked_add(3'000'000'000, 200) == 3'000'000'200);
    CHECK(checked_subtract(3'000'000'000, -200) == 3'000'000'200);
}

TEST_CASE("Money operations accept exact representable boundaries", "[money]") {
    CHECK(checked_add(max_money - 1, 1) == max_money);
    CHECK(checked_add(min_money + 1, -1) == min_money);
    CHECK(checked_add(0, min_money) == min_money);
    CHECK(checked_add(min_money, max_money) == -1);
    CHECK(checked_subtract(min_money + 1, 1) == min_money);
    CHECK(checked_subtract(max_money - 1, -1) == max_money);
    CHECK(checked_subtract(min_money, min_money) == 0);
    CHECK(checked_subtract(-1, min_money) == max_money);
    CHECK(checked_subtract(0, max_money) == -max_money);
}

TEST_CASE("Money operations reject overflow and underflow", "[money]") {
    CHECK_THROWS_AS(checked_add(max_money, 1), std::overflow_error);
    CHECK_THROWS_AS(checked_add(min_money, -1), std::overflow_error);
    CHECK_THROWS_AS(checked_add(min_money, min_money), std::overflow_error);
    CHECK_THROWS_AS(checked_add(max_money, max_money), std::overflow_error);
    CHECK_THROWS_AS(checked_subtract(min_money, 1), std::overflow_error);
    CHECK_THROWS_AS(checked_subtract(max_money, -1), std::overflow_error);
    CHECK_THROWS_AS(checked_subtract(0, min_money), std::overflow_error);
    CHECK_THROWS_AS(checked_subtract(min_money, max_money), std::overflow_error);
}
