#include "property_game/game_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace property_game;

namespace {
std::vector<PlayerSetup> humans(std::size_t n = 2) {
    std::vector<PlayerSetup> players;
    for (std::size_t i = 0; i < n; ++i) {
        players.push_back({"Player " + std::to_string(i + 1), ControllerKind::human, std::nullopt});
    }
    return players;
}
}

TEST_CASE("New game initializes all players, deeds and bank inventories", "[setup]") {
    const GameState game{make_us_board(), {}, humans(6)};
    CHECK(game.players().size() == 6);
    CHECK(game.phase() == TurnPhase::awaiting_start_order);
    CHECK_FALSE(game.current_player());
    CHECK(game.completed_moves() == 0);
    CHECK_FALSE(game.bank().cash_reserve);
    CHECK(game.bank().parking_escrow == 0);
    CHECK(game.bank().houses_available == 32U);
    CHECK(game.bank().hotels_available == 12U);
    for (std::size_t i = 0; i < game.players().size(); ++i) {
        const auto& player = game.players()[i];
        CHECK(player.id == static_cast<PlayerId>(i + 1));
        CHECK(&game.player(player.id) == &player);
        CHECK(player.cash == 1500);
        CHECK(player.location == game.board().at_position(0).id);
        CHECK(player.active);
        CHECK_FALSE(player.jailed);
        CHECK(player.failed_jail_rolls == 0);
        CHECK(player.completed_circuits == 0);
    }
    for (const auto& space : game.board().spaces()) {
        if (space.deed) {
            const auto& record = game.property(space.id);
            CHECK_FALSE(record.owner);
            CHECK_FALSE(record.mortgage_principal);
            CHECK(record.development_costs.empty());
        } else {
            CHECK_THROWS_AS(game.property(space.id), std::invalid_argument);
        }
    }
    CHECK_THROWS_AS(game.player(static_cast<PlayerId>(0)), std::out_of_range);
    CHECK_THROWS_AS(game.property(static_cast<SpaceId>(999)), std::out_of_range);
}

TEST_CASE("Human and AI controllers retain independent stable identities", "[setup]") {
    auto players = humans(3);
    players[0].name = "Same name";
    players[1] = {"Same name", ControllerKind::random_ai, std::nullopt};
    players[2] = {"Computer", ControllerKind::predefined_ai, std::string{"example-profile"}};
    const GameState game{make_us_board(), {}, players};
    CHECK(game.players()[0].id != game.players()[1].id);
    CHECK(game.players()[0].setup.controller == ControllerKind::human);
    CHECK(game.players()[1].setup.controller == ControllerKind::random_ai);
    CHECK(game.players()[2].setup.personality_id == "example-profile");
}

TEST_CASE("Finite bank budget funds starting balances without creating currency", "[setup]") {
    SetupRules rules;
    rules.starting_cash = 2000;
    rules.bank_budget = 10'000;
    rules.house_limit = 0;
    rules.hotel_limit = 3;
    const GameState game{make_us_board(), rules, humans(3)};
    CHECK(game.bank().cash_reserve == 4000);
    CHECK_FALSE(game.bank().houses_available);
    CHECK(game.bank().hotels_available == 3U);
    CHECK(game.players()[0].cash == 2000);
    rules.bank_budget = 6000;
    rules.hotel_limit = 0;
    const GameState exhausted{make_us_board(), rules, humans(3)};
    CHECK(exhausted.bank().cash_reserve == 0);
    CHECK_FALSE(exhausted.bank().hotels_available);
    rules.bank_budget = 5999;
    CHECK_THROWS_AS((GameState{make_us_board(), rules, humans(3)}), std::invalid_argument);
}

TEST_CASE("Zero and wide starting balances work without narrowing", "[setup]") {
    SetupRules rules;
    rules.starting_cash = 0;
    rules.bank_budget = 0;
    const GameState zero{make_us_board(), rules, humans()};
    CHECK(zero.bank().cash_reserve == 0);
    CHECK(zero.players()[0].cash == 0);
    rules.starting_cash = 3'000'000'000;
    rules.bank_budget = 7'000'000'000;
    const GameState wide{make_us_board(), rules, humans()};
    CHECK(wide.players()[1].cash == 3'000'000'000);
    CHECK(wide.bank().cash_reserve == 1'000'000'000);
    rules.starting_cash = std::numeric_limits<Money>::max();
    CHECK_THROWS_AS((GameState{make_us_board(), rules, humans()}), std::overflow_error);
}

TEST_CASE("Invalid player setup and rule bounds are rejected", "[setup]") {
    SetupRules rules;
    auto players = humans();
    SECTION("Too few players") { players = humans(1); }
    SECTION("Too many players") { players = humans(7); }
    SECTION("Blank name") { players[0].name = "  "; }
    SECTION("Missing predefined personality") { players[0].controller = ControllerKind::predefined_ai; }
    SECTION("Human with AI profile") { players[0].personality_id = "not-human"; }
    SECTION("Negative cash") { rules.starting_cash = -1; }
    SECTION("Negative GO salary") { rules.go_salary = -1; }
    SECTION("Negative jail fine") { rules.jail_fine = -1; }
    SECTION("Zero jail attempts") { rules.jail_attempt_limit = 0; }
    SECTION("Too few die sides") { rules.dice_sides = 1; }
    SECTION("Too many die sides") { rules.dice_sides = 21; }
    SECTION("Negative budget") { rules.bank_budget = -1; }
    CHECK_THROWS_AS((GameState{make_us_board(), rules, players}), std::invalid_argument);
}

TEST_CASE("Starting location uses the GO identifier instead of a fixed numeric ID", "[setup]") {
    auto spaces = make_us_board().spaces();
    spaces[0].id = static_cast<SpaceId>(800);
    const GameState game{BoardDefinition{"custom", 1, "$", spaces}, {}, humans()};
    CHECK(game.players()[0].location == static_cast<SpaceId>(800));
    CHECK(game.board().position_of(game.players()[0].location) == 0);
    CHECK(game.property(spaces[1].id).development_costs.empty());
}
