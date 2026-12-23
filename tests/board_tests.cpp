#include "property_game/board.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <stdexcept>

using namespace property_game;

TEST_CASE("The US profile contains forty distinct spaces and twenty-eight deeds", "[board]") {
    const auto board = make_us_board();
    CHECK(board.profile_id() == "us-classic");
    CHECK(board.version() == 1);
    CHECK(board.currency() == "$");
    CHECK(board.taxes().income_flat == 200);
    CHECK(board.taxes().historical_income_percent == 10);
    CHECK(board.taxes().historical_luxury == 75);
    CHECK(board.taxes().modern_luxury == 100);
    CHECK(board.spaces().size() == 40);
    std::map<GroupId, std::size_t> groups;
    std::size_t deeds = 0;
    for (std::size_t pos = 0; pos < board.spaces().size(); ++pos) {
        const auto& space = board.at_position(pos);
        CHECK(board.position_of(space.id) == pos);
        CHECK(&board.by_id(space.id) == &space);
        if (space.deed) {
            ++deeds;
            ++groups[space.deed->group];
            CHECK(space.deed->mortgage_value == space.deed->price / 2);
        }
    }
    CHECK(deeds == 28);
    CHECK(groups.size() == 10);
    CHECK(groups[GroupId::brown] == 2);
    CHECK(groups[GroupId::dark_blue] == 2);
    CHECK(groups[GroupId::railroad] == 4);
    CHECK(groups[GroupId::utility] == 2);
    for (auto group : {GroupId::light_blue, GroupId::pink, GroupId::orange,
                       GroupId::red, GroupId::yellow, GroupId::green}) {
        CHECK(groups[group] == 3);
    }
    CHECK(board.at_position(0).kind == SpaceKind::go);
    CHECK(board.at_position(10).kind == SpaceKind::jail);
    CHECK(board.at_position(20).kind == SpaceKind::free_parking);
    CHECK(board.at_position(30).kind == SpaceKind::go_to_jail);
    CHECK_THROWS_AS(board.at_position(40), std::out_of_range);
    CHECK_THROWS_AS(board.by_id(static_cast<SpaceId>(999)), std::out_of_range);
}

TEST_CASE("Classic economic fixtures include corrected names and rents", "[board]") {
    const auto board = make_us_board();
    const auto& baltic = board.at_position(3);
    REQUIRE(baltic.deed);
    CHECK(baltic.deed->price == 60);
    CHECK(std::get<StreetRents>(baltic.deed->rents).by_level[1] == 20);
    CHECK(board.at_position(9).name == "Connecticut Avenue");
    const auto& marvin = *board.at_position(29).deed;
    CHECK(std::get<StreetRents>(marvin.rents).by_level[0] == 24);
    const auto& expensive = *board.at_position(39).deed;
    CHECK(expensive.price == 400);
    CHECK(expensive.mortgage_value == 200);
    CHECK(std::get<StreetRents>(expensive.rents).house_cost == 200);
    CHECK(std::get<StreetRents>(expensive.rents).hotel_cost == 200);
    CHECK(std::get<StreetRents>(expensive.rents).by_level[5] == 2000);
    const std::array<Money, 4> expected_rail{25, 50, 100, 200};
    CHECK(std::get<RailroadRents>(board.at_position(5).deed->rents).by_count == expected_rail);
    const std::array<std::uint32_t, 2> expected_utility{4, 10};
    CHECK(std::get<UtilityRents>(board.at_position(12).deed->rents).dice_multiplier == expected_utility);
}

TEST_CASE("Position and stable ID are independent of editable labels", "[board]") {
    auto spaces = make_us_board().spaces();
    const auto old_id = spaces[1].id;
    std::swap(spaces[1], spaces[3]);
    spaces[3].name = "Custom street";
    const BoardDefinition board{"custom", 1, "credits", spaces, TaxDefaults{300, 5, 50, 150}};
    CHECK(board.position_of(old_id) == 3);
    CHECK(board.by_id(old_id).name == "Custom street");
    CHECK(board.currency() == "credits");
    CHECK(board.taxes().income_flat == 300);
}

TEST_CASE("Invalid board definitions fail construction", "[board]") {
    const auto original = make_us_board().spaces();
    auto spaces = original;
    TaxDefaults taxes;
    SECTION("Duplicate ID") { spaces[2].id = spaces[1].id; }
    SECTION("Missing deed") { spaces[1].deed.reset(); }
    SECTION("Deed on a special space") { spaces[2].deed = spaces[1].deed; }
    SECTION("Negative price") { spaces[1].deed->price = -1; }
    SECTION("Mortgage above face value") { spaces[1].deed->mortgage_value = 61; }
    SECTION("Wrong rent schedule") { spaces[1].deed->rents = UtilityRents{{4, 10}}; }
    SECTION("Mixed property group") { spaces[5].deed->group = GroupId::brown; }
    SECTION("Negative housing rent") { std::get<StreetRents>(spaces[1].deed->rents).by_level[1] = -1; }
    SECTION("No start space") { spaces[0].kind = SpaceKind::chance; }
    SECTION("Empty name") { spaces[1].name.clear(); }
    SECTION("Invalid taxes") { taxes.income_flat = -1; }
    CHECK_THROWS_AS((BoardDefinition{"invalid", 1, "$", spaces, taxes}), std::invalid_argument);
}
