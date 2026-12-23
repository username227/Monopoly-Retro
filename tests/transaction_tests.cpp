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

GameState start(SetupRules rules = {}, BoardDefinition board = make_us_board(), bool three = false) {
    rules.dice_sides = 20;
    std::vector<PlayerSetup> players{{"Alice", ControllerKind::human, std::nullopt},
                                      {"Bob", ControllerKind::human, std::nullopt}};
    if (three) {
        players.push_back({"Charlie", ControllerKind::human, std::nullopt});
    }
    GameState g{std::move(board), rules, std::move(players), 42};
    g.roll_for_order(alice, DiceRoll{4, 4});
    g.roll_for_order(bob, DiceRoll{1, 2});
    if (three) {
        g.roll_for_order(charlie, DiceRoll{2, 2});
    }
    return g;
}

void land(GameState& g, PlayerId who, DiceRoll roll, std::size_t position) {
    REQUIRE(g.roll_movement(who, roll).outcome == MoveOutcome::landed);
    REQUIRE(g.pending_landing());
    REQUIRE(g.board().position_of(g.pending_landing()->space) == position);
}

void park(GameState& g, PlayerId who) {
    land(g, who, {1, 19}, 20);
    g.resolve_no_action_landing(who);
}

SpaceId at(const GameState& g, std::size_t pos) {
    return g.board().at_position(pos).id;
}
} // namespace

TEST_CASE("Purchase transfers price once and ordinary rent transfers to the owner", "[transaction]") {
    SetupRules rules;
    rules.bank_budget = 4000;
    auto g = start(rules);
    land(g, alice, {1, 2}, 3);
    CHECK(g.can_purchase_landing(alice));
    CHECK_FALSE(g.can_purchase_landing(bob));
    CHECK_THROWS_AS(g.purchase_landing(bob), std::logic_error);
    g.purchase_landing(alice);
    CHECK(g.property(at(g, 3)).owner == alice);
    CHECK(g.player(alice).cash == 1440);
    CHECK(g.bank().cash_reserve == 1060);
    CHECK_THROWS_AS(g.purchase_landing(alice), std::logic_error);
    land(g, bob, {1, 2}, 3);
    CHECK_FALSE(g.can_purchase_landing(bob));
    CHECK_THROWS_AS(g.decline_landing(bob), std::logic_error);
    const auto rent = g.resolve_owned_landing(bob);
    REQUIRE(rent);
    CHECK(rent->amount == 4);
    CHECK(rent->recipient == alice);
    CHECK(rent->payer == bob);
    CHECK(rent->cause == PaymentCause::rent);
    CHECK(g.player(alice).cash == 1444);
    CHECK(g.player(bob).cash == 1496);
    CHECK(g.bank().cash_reserve == 1060);
    CHECK(g.completed_moves() == 2U);
    CHECK_THROWS_AS(g.resolve_owned_landing(bob), std::logic_error);
}

TEST_CASE("Auction opening, raise, pass, reservation and settlement are atomic", "[auction]") {
    SetupRules rules;
    rules.bank_budget = 5000;
    rules.auction_opening = 10;
    rules.auction_increment = 5;
    auto g = start(rules, make_us_board(), true);
    land(g, alice, {1, 2}, 3);
    g.decline_landing(alice);
    REQUIRE(g.auction());
    CHECK(g.auction()->next_bidder == alice);
    CHECK(g.minimum_bid() == 10);
    CHECK_THROWS_AS(g.bid(bob, 10), std::logic_error);
    CHECK_THROWS_AS(g.bid(alice, 9), std::logic_error);
    CHECK_THROWS_AS(g.bid(alice, 1501), std::logic_error);
    g.bid(alice, 10);
    CHECK(g.player(alice).cash == 1500);
    CHECK(g.auction()->next_bidder == bob);
    CHECK(g.minimum_bid() == 15);
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{1, 2}), std::logic_error);
    g.bid(bob, 20);
    CHECK(g.auction()->next_bidder == charlie);
    g.pass_auction(charlie);
    CHECK(g.auction()->next_bidder == alice);
    CHECK_THROWS_AS(g.bid(charlie, 30), std::logic_error);
    CHECK_THROWS_AS(g.bid(alice, 24), std::logic_error);
    g.bid(alice, 25);
    g.pass_auction(bob);
    CHECK_FALSE(g.auction());
    CHECK_FALSE(g.minimum_bid());
    CHECK(g.property(at(g, 3)).owner == alice);
    CHECK(g.player(alice).cash == 1475);
    CHECK(g.player(bob).cash == 1500);
    CHECK(g.bank().cash_reserve == 525);
    CHECK(g.current_player() == bob);
    CHECK(g.completed_moves() == 1U);
}

TEST_CASE("Decline with no bids or disabled auction leaves title with bank", "[auction]") {
    SetupRules rules;
    SECTION("Enabled") {}
    SECTION("Disabled") { rules.auctions_enabled = false; }
    auto g = start(rules);
    land(g, alice, {1, 2}, 3);
    g.decline_landing(alice);
    if (rules.auctions_enabled) {
        g.pass_auction(alice);
        g.pass_auction(bob);
    }
    CHECK_FALSE(g.auction());
    CHECK_FALSE(g.property(at(g, 3)).owner);
    CHECK(g.player(alice).cash == 1500);
    CHECK(g.current_player() == bob);
}

TEST_CASE("Unaffordable list price does not prevent a funded auction bid", "[auction]") {
    SetupRules rules;
    rules.starting_cash = 10;
    auto g = start(rules);
    land(g, alice, {1, 2}, 3);
    CHECK_FALSE(g.can_purchase_landing(alice));
    CHECK_THROWS_AS(g.purchase_landing(alice), std::logic_error);
    g.decline_landing(alice);
    g.bid(alice, 10);
    CHECK_THROWS_AS(g.bid(bob, 11), std::logic_error);
    g.pass_auction(bob);
    CHECK(g.property(at(g, 3)).owner == alice);
    CHECK(g.player(alice).cash == 0);
}

TEST_CASE("An auction preserves the landing player's doubles even if another player wins", "[auction]") {
    auto g = start();
    land(g, alice, {3, 3}, 6);
    g.decline_landing(alice);
    g.pass_auction(alice);
    g.bid(bob, 1);
    CHECK(g.current_player() == alice);
    CHECK(g.consecutive_doubles() == 1U);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.property(at(g, 6)).owner == bob);
    CHECK(g.player(bob).cash == 1499);
}

TEST_CASE("First circuit restriction excludes ineligible buyers and bidders", "[auction]") {
    SetupRules rules;
    rules.first_circuit_required = true;
    auto g = start(rules);
    land(g, alice, {1, 2}, 3);
    CHECK_FALSE(g.can_purchase_landing(alice));
    g.decline_landing(alice);
    CHECK_FALSE(g.auction());
    park(g, bob);
    land(g, alice, {18, 20}, 1);
    CHECK(g.player(alice).completed_circuits == 1U);
    CHECK(g.can_purchase_landing(alice));
    g.decline_landing(alice);
    REQUIRE(g.auction());
    CHECK(g.auction()->remaining == std::vector<PlayerId>{alice});
    g.bid(alice, 1);
    CHECK(g.property(at(g, 1)).owner == alice);
}

TEST_CASE("Full street group doubles undeveloped rent; own property is free", "[rent]") {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]); // make both brown deeds accessible without a full lap
    auto g = start({}, BoardDefinition{"test", 1, "$", spaces});
    land(g, alice, {1, 2}, 3);
    g.purchase_landing(alice);
    park(g, bob);
    land(g, alice, {1, 2}, 6);
    g.purchase_landing(alice);
    land(g, bob, {11, 15}, 6);
    const auto rent = g.resolve_owned_landing(bob);
    REQUIRE(rent);
    CHECK(rent->amount == 4);
    land(g, alice, {19, 18}, 3);
    const Money before = g.player(alice).cash;
    CHECK_FALSE(g.resolve_owned_landing(alice));
    CHECK(g.player(alice).cash == before);
}

TEST_CASE("Railroad rent scales with ownership count", "[rent]") {
    auto g = start();
    land(g, alice, {2, 3}, 5);
    g.purchase_landing(alice);
    land(g, bob, {2, 3}, 5);
    CHECK(g.resolve_owned_landing(bob)->amount == 25);
    land(g, alice, {4, 6}, 15);
    g.purchase_landing(alice);
    land(g, bob, {4, 6}, 15);
    CHECK(g.resolve_owned_landing(bob)->amount == 50);
    land(g, alice, {4, 6}, 25);
    g.purchase_landing(alice);
    land(g, bob, {4, 6}, 25);
    CHECK(g.resolve_owned_landing(bob)->amount == 100);
    land(g, alice, {4, 6}, 35);
    g.purchase_landing(alice);
    land(g, bob, {4, 6}, 35);
    CHECK(g.resolve_owned_landing(bob)->amount == 200);
}

TEST_CASE("Utility rent uses configured movement or supplementary dice and counts owned utilities", "[rent]") {
    SetupRules rules;
    SECTION("Historical movement dice") {}
    SECTION("Modern fresh dice") { rules.utility_roll_mode = UtilityRollMode::fresh; }
    auto g = start(rules);
    const bool fresh = rules.utility_roll_mode == UtilityRollMode::fresh;
    land(g, alice, {5, 7}, 12);
    g.purchase_landing(alice);
    land(g, bob, {6, 6}, 12);
    const auto rng = g.rng_state();
    if (fresh) {
        CHECK_THROWS_AS(g.resolve_owned_landing(bob, DiceRoll{0, 1}), std::invalid_argument);
    } else {
        CHECK_THROWS_AS(g.resolve_owned_landing(bob, DiceRoll{2, 3}), std::logic_error);
    }
    const auto first = g.resolve_owned_landing(bob, fresh ? std::optional{DiceRoll{2, 3}} : std::nullopt);
    REQUIRE(first);
    CHECK(first->amount == (fresh ? 20 : 48));
    CHECK(g.rng_state() == rng);
    CHECK(g.current_player() == bob);
    CHECK(g.consecutive_doubles() == 1U);
    land(g, bob, {3, 5}, 20);
    g.resolve_no_action_landing(bob);
    land(g, alice, {7, 9}, 28);
    g.purchase_landing(alice);
    land(g, bob, {3, 5}, 28);
    const auto second = g.resolve_owned_landing(bob, fresh ? std::optional{DiceRoll{1, 2}} : std::nullopt);
    REQUIRE(second);
    CHECK(second->amount == (fresh ? 30 : 80));
    CHECK(second->id == first->id + 1);
    CHECK(g.current_player() == alice);
}

TEST_CASE("Fresh utility roll consumes only its own RNG draw", "[rent]") {
    SetupRules rules;
    rules.utility_roll_mode = UtilityRollMode::fresh;
    auto g = start(rules);
    land(g, alice, {5, 7}, 12);
    g.purchase_landing(alice);
    land(g, bob, {5, 7}, 12);
    DiceGenerator reference(g.rng_state());
    const auto expected = reference.roll(20);
    const auto rent = g.resolve_owned_landing(bob);
    REQUIRE(rent);
    CHECK(rent->amount == static_cast<Money>(expected.total()) * 4);
    CHECK(g.rng_state() == reference.state());
}

TEST_CASE("Jailed owner rent permission is independent of auction permission", "[rent]") {
    SetupRules rules;
    rules.jailed_can_auction = false;
    SECTION("Rent allowed") {}
    SECTION("Rent blocked") { rules.jailed_receive_rent = false; }
    auto g = start(rules);
    land(g, alice, {1, 2}, 3);
    g.purchase_landing(alice);
    park(g, bob);
    REQUIRE(g.roll_movement(alice, DiceRoll{13, 14}).outcome == MoveOutcome::sent_to_jail);
    land(g, bob, {11, 12}, 3);
    const auto rent = g.resolve_owned_landing(bob);
    CHECK(rent.has_value() == rules.jailed_receive_rent);
    CHECK(g.player(alice).cash == (rules.jailed_receive_rent ? 1444 : 1440));
}

TEST_CASE("Historical tax choice is required and fixed versus percentage are independent", "[tax]") {
    SetupRules rules;
    rules.bank_budget = 4000;
    auto g = start(rules);
    land(g, alice, {2, 2}, 4);
    CHECK_THROWS_AS(g.resolve_tax_landing(alice), std::logic_error);
    CHECK(g.player(alice).cash == 1500);
    TaxChoice choice = TaxChoice::percentage;
    SECTION("Percentage") {}
    SECTION("Flat") { choice = TaxChoice::flat; }
    const Money expected = choice == TaxChoice::flat ? 200 : 150;
    const auto tax = g.resolve_tax_landing(alice, choice);
    CHECK(tax.amount == expected);
    CHECK(tax.cause == PaymentCause::income_tax);
    CHECK_FALSE(tax.recipient);
    CHECK(g.bank().cash_reserve == 1000 + expected);
    CHECK(g.player(alice).cash == 1500 - expected);
    CHECK(g.current_player() == alice);
    CHECK_THROWS_AS(g.resolve_tax_landing(alice, choice), std::logic_error);
}

TEST_CASE("Gross tax counts printed deed price rather than winning bid and rounds total down", "[tax]") {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[6]);
    SetupRules rules;
    rules.starting_cash = 151;
    rules.income_tax_mode = IncomeTaxMode::percentage;
    rules.income_percent = 13;
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    land(g, alice, {1, 2}, 3);
    g.decline_landing(alice);
    g.bid(alice, 4);
    g.pass_auction(bob);
    park(g, bob);
    land(g, alice, {1, 2}, 6);
    CHECK(g.resolve_tax_landing(alice).amount == 26); // floor((147+60)*13/100)
    CHECK(g.player(alice).cash == 121);
}

TEST_CASE("Modern and custom flat, automatic lower, and luxury taxes use selected settings", "[tax]") {
    SetupRules rules;
    std::size_t position = 4;
    DiceRoll roll{1, 3};
    Money expected = 200;
    SECTION("Modern flat") { rules.income_tax_mode = IncomeTaxMode::flat; }
    SECTION("Custom flat") {
        rules.income_tax_mode = IncomeTaxMode::flat;
        rules.income_flat = 123;
        expected = 123;
    }
    SECTION("Automatic lower") { rules.income_tax_mode = IncomeTaxMode::lower; expected = 150; }
    SECTION("Historical luxury") { position = 38; roll = {18, 20}; expected = 75; }
    SECTION("Modern luxury") { position = 38; roll = {18, 20}; rules.modern_luxury_tax = true; expected = 100; }
    SECTION("Custom luxury") { position = 38; roll = {18, 20}; rules.luxury_tax = 40; expected = 40; }
    auto g = start(rules);
    land(g, alice, roll, position);
    CHECK(g.resolve_tax_landing(alice).amount == expected);
    CHECK(g.player(alice).cash == 1500 - expected);
}

TEST_CASE("Large percentage tax does not overflow an intermediate multiplication", "[tax]") {
    SetupRules rules;
    rules.starting_cash = std::numeric_limits<Money>::max() / 2;
    rules.income_tax_mode = IncomeTaxMode::percentage;
    rules.income_percent = 99;
    auto g = start(rules);
    land(g, alice, {1, 3}, 4);
    const auto expected = (rules.starting_cash / 100) * 99 + (rules.starting_cash % 100) * 99 / 100;
    CHECK(g.resolve_tax_landing(alice).amount == expected);
}

TEST_CASE("Unfunded rent and tax preserve complete obligation without advancing or debiting", "[debt]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.bank_budget = 500;
    rules.income_tax_mode = IncomeTaxMode::flat;
    bool rent = false;
    SECTION("Tax") {}
    SECTION("Rent") { rent = true; }
    auto spaces = make_us_board().spaces();
    std::get<StreetRents>(spaces[3].deed->rents).by_level[0] = 200;
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    PlayerId payer = alice;
    CashObligation obligation;
    if (rent) {
        land(g, alice, {1, 2}, 3);
        g.purchase_landing(alice);
        land(g, bob, {1, 2}, 3);
        payer = bob;
        obligation = g.resolve_owned_landing(bob).value();
        CHECK(obligation.recipient == alice);
    } else {
        land(g, alice, {1, 3}, 4);
        obligation = g.resolve_tax_landing(alice);
        CHECK_FALSE(obligation.recipient);
    }
    const auto bank = g.bank().cash_reserve;
    const auto moves = g.completed_moves();
    CHECK(obligation.amount == 200);
    CHECK(g.pending_debt() == obligation);
    CHECK(g.phase() == TurnPhase::awaiting_debt);
    CHECK(g.current_player() == payer);
    CHECK(g.player(payer).cash == 100);
    CHECK_THROWS_AS(g.pay_pending_debt(payer), std::logic_error);
    CHECK_THROWS_AS(g.roll_movement(payer, DiceRoll{2, 3}), std::logic_error);
    CHECK(g.pending_debt() == obligation);
    CHECK(g.bank().cash_reserve == bank);
    CHECK(g.completed_moves() == moves);
}

TEST_CASE("Transaction rules reject invalid values", "[setup]") {
    SetupRules rules;
    SECTION("Opening") { rules.auction_opening = 0; }
    SECTION("Increment") { rules.auction_increment = -1; }
    SECTION("Flat") { rules.income_flat = -1; }
    SECTION("Percentage") { rules.income_percent = 101; }
    SECTION("Luxury") { rules.luxury_tax = -1; }
    CHECK_THROWS_AS(start(rules), std::invalid_argument);
}

TEST_CASE("Jailed players may bid only when the independent auction permission allows", "[auction]") {
    SetupRules rules;
    SECTION("Enabled") {}
    SECTION("Disabled") { rules.jailed_can_auction = false; }
    auto g = start(rules);
    REQUIRE(g.roll_movement(alice, DiceRoll{14, 16}).outcome == MoveOutcome::sent_to_jail);
    land(g, bob, {1, 2}, 3);
    g.decline_landing(bob);
    REQUIRE(g.auction());
    CHECK(g.auction()->next_bidder == bob);
    g.bid(bob, 1);
    if (rules.jailed_can_auction) {
        REQUIRE(g.auction());
        CHECK(g.auction()->next_bidder == alice);
        g.bid(alice, 2);
        g.pass_auction(bob);
        CHECK(g.property(at(g, 3)).owner == alice);
    } else {
        CHECK(g.property(at(g, 3)).owner == bob);
    }
    CHECK_FALSE(g.auction());
    CHECK(g.player(alice).jailed);
}

TEST_CASE("Unrepresentable group rent rejects the entire landing resolution", "[rent]") {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    std::get<StreetRents>(spaces[6].deed->rents).by_level[0] = std::numeric_limits<Money>::max();
    auto g = start({}, BoardDefinition{"test", 1, "$", spaces});
    land(g, alice, {1, 2}, 3);
    g.purchase_landing(alice);
    park(g, bob);
    land(g, alice, {1, 2}, 6);
    g.purchase_landing(alice);
    land(g, bob, {11, 15}, 6);
    const auto cash = g.player(bob).cash;
    const auto state = g.rng_state();
    const auto moves = g.completed_moves();
    CHECK_THROWS_AS(g.resolve_owned_landing(bob), std::overflow_error);
    CHECK(g.player(bob).cash == cash);
    CHECK(g.player(alice).cash == 1380);
    CHECK(g.rng_state() == state);
    CHECK(g.completed_moves() == moves);
    CHECK(g.phase() == TurnPhase::awaiting_landing);
    CHECK_FALSE(g.pending_debt());
}

TEST_CASE("Automatic lower income tax can also select the flat amount", "[tax]") {
    SetupRules rules;
    rules.starting_cash = 3000;
    rules.income_tax_mode = IncomeTaxMode::lower;
    auto g = start(rules);
    land(g, alice, {1, 3}, 4);
    CHECK(g.resolve_tax_landing(alice).amount == 200);
}
