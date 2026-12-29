#include "property_game/game_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <stdexcept>
#include <utility>

using namespace property_game;

namespace {
constexpr auto alice = static_cast<PlayerId>(1);
constexpr auto bob = static_cast<PlayerId>(2);
constexpr auto charlie = static_cast<PlayerId>(3);

GameState game(SetupRules rules = {}, BoardDefinition board = make_us_board(), std::uint64_t seed = 42) {
    return GameState{std::move(board), rules,
        {{"Alice", ControllerKind::human, std::nullopt}, {"Bob", ControllerKind::human, std::nullopt}}, seed};
}

void start(GameState& g) {
    g.roll_for_order(alice, DiceRoll{2, 2});
    g.roll_for_order(bob, DiceRoll{1, 1});
}

void land_and_resolve(GameState& g, PlayerId who, DiceRoll dice) {
    REQUIRE(g.roll_movement(who, dice).outcome == MoveOutcome::landed);
    g.resolve_no_action_landing(who);
}

GameState jailed_game(Money cash = 1500) {
    SetupRules rules;
    rules.dice_sides = 20;
    rules.starting_cash = cash;
    auto g = game(rules);
    start(g);
    REQUIRE(g.roll_movement(alice, DiceRoll{14, 16}).outcome == MoveOutcome::sent_to_jail);
    land_and_resolve(g, bob, {19, 1});
    REQUIRE(g.current_player() == alice);
    return g;
}
} // namespace

TEST_CASE("Seeded dice are portable, bounded and resume from explicit state", "[dice]") {
    DiceGenerator first(0);
    DiceGenerator second(0);
    // Golden sequence: seed zero, SplitMix64 and unbiased bounded mapping.
    const auto first_roll = first.roll(6);
    CHECK(first_roll == DiceRoll{2, 1});
    CHECK(first_roll == second.roll(6));
    for (std::uint32_t sides = 2; sides <= 20; ++sides) {
        for (int i = 0; i < 300; ++i) {
            const auto r = first.roll(sides);
            CHECK(r == second.roll(sides));
            CHECK(r.first >= 1U);
            CHECK(r.first <= sides);
            CHECK(r.second >= 1U);
            CHECK(r.second <= sides);
        }
    }
    DiceGenerator resumed(first.state());
    CHECK(resumed.roll(20) == first.roll(20));
    const auto state = first.state();
    CHECK_THROWS_AS(first.roll(1), std::invalid_argument);
    CHECK(first.state() == state);
}

TEST_CASE("Highest starting roll wins; only tied players reroll", "[turn]") {
    GameState g{make_us_board(), {},
        {{"Alice", ControllerKind::human, std::nullopt}, {"Bob", ControllerKind::human, std::nullopt},
         {"Charlie", ControllerKind::human, std::nullopt}}, 23};
    CHECK(g.next_order_player() == alice);
    CHECK_THROWS_AS(g.roll_for_order(bob, DiceRoll{6, 6}), std::logic_error);
    const auto initial_state = g.rng_state();
    CHECK_THROWS_AS(g.roll_for_order(alice, DiceRoll{0, 6}), std::invalid_argument);
    CHECK(g.rng_state() == initial_state);
    g.roll_for_order(alice, DiceRoll{2, 3});
    g.roll_for_order(bob, DiceRoll{3, 3});
    g.roll_for_order(charlie, DiceRoll{4, 2});
    CHECK(g.next_order_player() == bob);
    CHECK_FALSE(g.current_player());
    g.roll_for_order(bob, DiceRoll{3, 4});
    g.roll_for_order(charlie, DiceRoll{4, 4});
    CHECK(g.current_player() == charlie);
    CHECK_FALSE(g.next_order_player());
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.completed_moves() == 0U);
    CHECK(g.rng_state() == initial_state);
    // Clockwise setup order starts from the winning player.
    land_and_resolve(g, charlie, {4, 6});
    CHECK(g.current_player() == alice);
}

TEST_CASE("Landing on a deed blocks further rolls until the transaction resolver", "[turn]") {
    auto g = game();
    start(g);
    const auto initial_rng = g.rng_state();
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{7, 1}), std::invalid_argument);
    CHECK_THROWS_AS(g.roll_movement(bob, DiceRoll{1, 2}), std::logic_error);
    CHECK(g.rng_state() == initial_rng);
    const auto move = g.roll_movement(alice, DiceRoll{1, 2});
    CHECK(move.outcome == MoveOutcome::landed);
    CHECK(g.board().position_of(move.position) == 3U);
    REQUIRE(g.pending_landing());
    CHECK(g.pending_landing()->dice == DiceRoll{1, 2});
    CHECK(g.phase() == TurnPhase::awaiting_landing);
    CHECK(g.completed_moves() == 0U);
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{1, 2}), std::logic_error);
    CHECK_THROWS_AS(g.resolve_no_action_landing(alice), std::logic_error);
    CHECK(g.player(alice).cash == 1500);
    CHECK(g.pending_landing()->space == g.board().at_position(3).id);
}

TEST_CASE("Just visiting and ordinary doubles differ from three consecutive doubles", "[turn]") {
    auto g = game();
    start(g);
    land_and_resolve(g, alice, {5, 5});
    CHECK_FALSE(g.player(alice).jailed);
    CHECK(g.current_player() == alice);
    CHECK(g.consecutive_doubles() == 1U);
    land_and_resolve(g, alice, {5, 5});
    CHECK(g.consecutive_doubles() == 2U);
    const auto move = g.roll_movement(alice, DiceRoll{6, 6});
    CHECK(move.outcome == MoveOutcome::sent_to_jail);
    CHECK(g.board().position_of(move.position) == 10U);
    CHECK(g.player(alice).jailed);
    CHECK(g.player(alice).cash == 1500);
    CHECK(g.completed_moves() == 3U);
    CHECK(g.consecutive_doubles() == 0U);
    CHECK(g.current_player() == bob);
    CHECK_FALSE(g.pending_landing());
}

TEST_CASE("Ordinary move onto go-to-jail square ends turn without salary", "[turn]") {
    auto g = game();
    start(g);
    land_and_resolve(g, alice, {4, 6});
    land_and_resolve(g, bob, {4, 6});
    land_and_resolve(g, alice, {4, 6});
    land_and_resolve(g, bob, {4, 6});
    const auto result = g.roll_movement(alice, DiceRoll{4, 6});
    CHECK(result.outcome == MoveOutcome::sent_to_jail);
    CHECK(result.salary_paid == 0);
    CHECK(g.player(alice).jailed);
    CHECK(g.current_player() == bob);
    CHECK_FALSE(g.pending_landing());
}

TEST_CASE("Passing or landing on GO pays once; finite reserve cannot mint money", "[turn]") {
    SetupRules rules;
    rules.dice_sides = 20;
    SECTION("Unlimited funding") {}
    SECTION("Finite reserve") { rules.bank_budget = 3100; }
    auto g = game(rules);
    start(g);
    land_and_resolve(g, alice, {19, 1});
    // Keep Bob's turn from receiving any GO salary.
    land_and_resolve(g, bob, {19, 1});
    const auto result = g.roll_movement(alice, DiceRoll{19, 1});
    CHECK(g.board().position_of(result.position) == 0U);
    CHECK(g.player(alice).completed_circuits == 1U);
    const Money expected = rules.bank_budget ? 100 : 200;
    CHECK(result.salary_paid == expected);
    CHECK(result.salary_shortfall == 200 - expected);
    CHECK(g.player(alice).cash == 1500 + expected);
    if (rules.bank_budget) {
        CHECK(g.bank().cash_reserve == 0);
    }
    g.resolve_no_action_landing(alice);
    CHECK_THROWS_AS(g.resolve_no_action_landing(alice), std::logic_error);
    CHECK(g.player(alice).cash == 1500 + expected);
}

TEST_CASE("Crossing GO into a deed counts a circuit; direct jail suppresses salary and circuit", "[turn]") {
    SetupRules rules;
    rules.dice_sides = 20;
    auto spaces = make_us_board().spaces();
    bool moved_jail = false;
    SECTION("Deed at position one") {}
    SECTION("Custom go-to-jail at position one") {
        std::swap(spaces[1], spaces[30]);
        moved_jail = true;
    }
    auto g = game(rules, BoardDefinition{"test", 1, "$", spaces});
    start(g);
    land_and_resolve(g, alice, {19, 1});
    land_and_resolve(g, bob, {19, 1});
    const auto result = g.roll_movement(alice, DiceRoll{10, 11});
    if (moved_jail) {
        CHECK(g.player(alice).completed_circuits == 0U);
        CHECK(result.outcome == MoveOutcome::sent_to_jail);
        CHECK(result.salary_paid == 0);
        CHECK(g.player(alice).cash == 1500);
    } else {
        CHECK(g.player(alice).completed_circuits == 1U);
        CHECK(result.outcome == MoveOutcome::landed);
        CHECK(result.salary_paid == 200);
        CHECK(g.player(alice).cash == 1700);
        CHECK(g.pending_landing());
    }
}

TEST_CASE("Paying jail fine before rolling permits ordinary doubles", "[jail]") {
    auto g = jailed_game();
    CHECK_FALSE(g.pay_jail_fine(alice));
    CHECK_FALSE(g.player(alice).jailed);
    CHECK(g.player(alice).cash == 1450);
    land_and_resolve(g, alice, {5, 5});
    CHECK(g.current_player() == alice);
    CHECK(g.consecutive_doubles() == 1U);
}

TEST_CASE("Jail doubles release uses that roll and does not grant an extra roll", "[jail]") {
    auto g = jailed_game();
    land_and_resolve(g, alice, {5, 5});
    CHECK_FALSE(g.player(alice).jailed);
    CHECK(g.player(alice).cash == 1500);
    CHECK(g.current_player() == bob);
    CHECK(g.consecutive_doubles() == 0U);
}

TEST_CASE("On the third failed jail roll the fine is mandatory and that roll is preserved", "[jail]") {
    auto g = jailed_game();
    for (std::uint32_t attempt = 1; attempt <= 2; ++attempt) {
        const auto result = g.roll_movement(alice, DiceRoll{1, 2});
        CHECK(result.outcome == MoveOutcome::stayed_in_jail);
        CHECK(g.player(alice).failed_jail_rolls == attempt);
        CHECK(g.player(alice).cash == 1500);
        land_and_resolve(g, bob, {19, 1});
    }
    const auto result = g.roll_movement(alice, DiceRoll{1, 2});
    CHECK(result.outcome == MoveOutcome::landed);
    CHECK(g.board().position_of(result.position) == 13U);
    CHECK_FALSE(g.player(alice).jailed);
    CHECK(g.player(alice).failed_jail_rolls == 0U);
    CHECK(g.player(alice).cash == 1450);
    REQUIRE(g.pending_landing());
    CHECK(g.pending_landing()->dice == DiceRoll{1, 2});
    CHECK_FALSE(g.pending_landing()->extra_roll);
}

TEST_CASE("Unfunded compulsory jail fine pauses with the original roll and no negative cash", "[jail]") {
    auto g = jailed_game(0);
    CHECK_THROWS_AS(g.pay_jail_fine(alice), std::logic_error);
    for (int attempt = 0; attempt < 2; ++attempt) {
        g.roll_movement(alice, DiceRoll{1, 2});
        land_and_resolve(g, bob, {19, 1});
    }
    const auto moves = g.completed_moves();
    const auto result = g.roll_movement(alice, DiceRoll{1, 2});
    CHECK(result.outcome == MoveOutcome::jail_fine_due);
    REQUIRE(g.pending_jail_fine());
    CHECK(g.pending_jail_fine()->movement_roll == DiceRoll{1, 2});
    CHECK(g.pending_jail_fine()->amount == 50);
    CHECK(g.player(alice).cash == 0);
    CHECK(g.player(alice).jailed);
    CHECK(g.completed_moves() == moves);
    CHECK(g.phase() == TurnPhase::awaiting_jail_fine);
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{6, 6}), std::logic_error);
    CHECK_THROWS_AS(g.pay_jail_fine(alice), std::logic_error);
    CHECK(g.pending_jail_fine()->movement_roll == DiceRoll{1, 2});
}

TEST_CASE("Overflow rejects the whole movement without changing cash, position or counter", "[turn]") {
    SetupRules rules;
    rules.dice_sides = 20;
    rules.starting_cash = std::numeric_limits<Money>::max() / 2;
    rules.go_salary = std::numeric_limits<Money>::max();
    auto g = game(rules);
    start(g);
    land_and_resolve(g, alice, {19, 1});
    land_and_resolve(g, bob, {19, 1});
    const auto moves = g.completed_moves();
    const auto rng = g.rng_state();
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{19, 1}), std::overflow_error);
    CHECK(g.player(alice).cash == rules.starting_cash);
    CHECK(g.board().position_of(g.player(alice).location) == 20U);
    CHECK(g.player(alice).completed_circuits == 0U);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.completed_moves() == moves);
    CHECK(g.rng_state() == rng);
}

TEST_CASE("A forty-step roll earns exactly one salary and permits the doubles follow-up", "[turn]") {
    SetupRules rules;
    rules.dice_sides = 20;
    auto g = game(rules);
    start(g);
    const auto result = g.roll_movement(alice, DiceRoll{20, 20});
    CHECK(result.salary_paid == 200);
    CHECK(g.player(alice).completed_circuits == 1U);
    CHECK(g.player(alice).location == g.board().at_position(0).id);
    g.resolve_no_action_landing(alice);
    CHECK(g.current_player() == alice);
    CHECK(g.player(alice).cash == 1700);
}

TEST_CASE("A configurable one-attempt jail rule pays the finite bank exactly once", "[jail]") {
    SetupRules rules;
    rules.dice_sides = 20;
    rules.jail_attempt_limit = 1;
    rules.bank_budget = 4000;
    auto g = game(rules);
    start(g);
    g.roll_movement(alice, DiceRoll{14, 16});
    land_and_resolve(g, bob, {19, 1});
    const auto result = g.roll_movement(alice, DiceRoll{1, 2});
    CHECK(result.outcome == MoveOutcome::landed);
    CHECK(g.player(alice).cash == 1450);
    CHECK(g.bank().cash_reserve == 1050);
    CHECK_FALSE(g.player(alice).jailed);
    CHECK_THROWS_AS(g.pay_jail_fine(alice), std::logic_error);
    CHECK(g.bank().cash_reserve == 1050);
}
