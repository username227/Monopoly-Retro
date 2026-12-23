#include "property_game/game_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

using namespace property_game;

namespace {
constexpr auto alice = static_cast<PlayerId>(1);
constexpr auto bob = static_cast<PlayerId>(2);

GameState start(SetupRules rules = {}, BoardDefinition board = make_us_board()) {
    rules.dice_sides = 20;
    GameState game{std::move(board), rules, {{"Alice", ControllerKind::human, std::nullopt},
                                            {"Bob", ControllerKind::human, std::nullopt}}, 42};
    game.roll_for_order(alice, DiceRoll{5, 5});
    game.roll_for_order(bob, DiceRoll{1, 2});
    return game;
}

SpaceId pos(const GameState& g, std::size_t i) { return g.board().at_position(i).id; }

std::size_t level(const GameState& g, std::size_t i) { return g.property(pos(g, i)).development_costs.size(); }

void land(GameState& g, PlayerId id, DiceRoll roll, std::size_t i) {
    REQUIRE(g.roll_movement(id, roll).outcome == MoveOutcome::landed);
    REQUIRE(g.pending_landing()->space == pos(g, i));
}

void no_action(GameState& g, PlayerId who, DiceRoll roll, std::size_t i) {
    land(g, who, roll, i);
    g.resolve_no_action_landing(who);
}

void buy(GameState& g, PlayerId id, DiceRoll roll, std::size_t i) {
    land(g, id, roll, i);
    g.purchase_landing(id, g.preview_purchase(id));
}

void build(GameState& g, PlayerId id, std::size_t i, unsigned count = 1) {
    for (unsigned n = 0; n < count; ++n) {
        const auto plan = g.preview_build(id, pos(g, i));
        g.build(id, pos(g, i), plan);
    }
}

void sell(GameState& g, PlayerId id, std::size_t i) {
    const auto plan = g.preview_sell(id, pos(g, i));
    g.sell(id, pos(g, i), plan);
}

BoardDefinition adjacent_brown() {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    return {"test", 1, "$", spaces};
}

GameState one_brown(SetupRules rules = {}, BoardDefinition board = adjacent_brown()) {
    auto g = start(rules, std::move(board));
    buy(g, alice, {1, 2}, 3);
    no_action(g, bob, {1, 19}, 20);
    return g;
}

GameState both_brown(SetupRules rules = {}) {
    auto g = one_brown(rules);
    buy(g, alice, {1, 2}, 6);
    no_action(g, bob, {1, 19}, 0);
    return g;
}

void conserved(const GameState& g) {
    if (g.rules().bank_budget) {
        Money sum = g.bank().cash_reserve.value() + g.bank().parking_escrow;
        for (const auto& p : g.players()) {
            sum += p.cash;
        }
        CHECK(sum == *g.rules().bank_budget);
    }
    unsigned houses = 0;
    unsigned hotels = 0;
    for (const auto& s : g.board().spaces()) {
        if (s.kind == SpaceKind::street) {
            const auto n = g.property(s.id).development_costs.size();
            if (n == g.rules().houses_before_hotel + 1U) {
                ++hotels;
            } else {
                houses += static_cast<unsigned>(n);
            }
        }
    }
    if (g.bank().houses_available) {
        CHECK(houses + *g.bank().houses_available == g.rules().house_limit);
    }
    if (g.bank().hotels_available) {
        CHECK(hotels + *g.bank().hotels_available == g.rules().hotel_limit);
    }
}
} // namespace

TEST_CASE("All four combinations of complete group and even building are independent", "[development]") {
    SetupRules rules;
    SECTION("Both required") {}
    SECTION("Only complete group") { rules.require_even_building = false; }
    SECTION("Only even building") { rules.require_complete_group = false; }
    SECTION("Neither required") { rules.require_complete_group = false; rules.require_even_building = false; }
    auto g = one_brown(rules);
    if (rules.require_complete_group) {
        CHECK_THROWS_AS(g.preview_build(alice, pos(g, 3)), std::logic_error);
    } else {
        build(g, alice, 3, 2);
        CHECK(level(g, 3) == 2U);
    }
    buy(g, alice, {1, 2}, 6);
    no_action(g, bob, {1, 19}, 0);
    if (rules.require_complete_group) {
        build(g, alice, 3);
    }
    if (rules.require_even_building) {
        if (level(g, 3) == level(g, 6)) {
            build(g, alice, 3);
        }
        CHECK_THROWS_AS(g.preview_build(alice, pos(g, 3)), std::logic_error);
        CHECK_THROWS_AS(g.preview_sell(alice, pos(g, 6)), std::logic_error);
        build(g, alice, 6);
    } else {
        build(g, alice, 3, 2);
        CHECK(level(g, 6) == 0U);
    }
    conserved(g);
}

TEST_CASE("Hotels return physical houses and redemption of development uses actual unit costs", "[development]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.bank_budget = 4000;
    rules.house_limit = 4;
    rules.hotel_limit = 1;
    auto g = one_brown(rules);
    const auto before = g.player(alice).cash;
    const auto stale = g.preview_build(alice, pos(g, 3));
    g.build(alice, pos(g, 3), stale);
    CHECK_THROWS_AS(g.build(alice, pos(g, 3), stale), std::logic_error);
    build(g, alice, 3, 3);
    CHECK(g.bank().houses_available == 0U);
    build(g, alice, 3);
    CHECK(level(g, 3) == 5U);
    CHECK(g.bank().houses_available == 4U);
    CHECK(g.bank().hotels_available == 0U);
    CHECK_THROWS_AS(g.preview_build(alice, pos(g, 3)), std::logic_error);
    CHECK(g.player(alice).cash == before - 250);
    sell(g, alice, 3);
    CHECK(level(g, 3) == 4U);
    CHECK(g.bank().houses_available == 0U);
    CHECK(g.bank().hotels_available == 1U);
    CHECK(g.player(alice).cash == before - 225);
    conserved(g);
}

TEST_CASE("Short-game hotel at three houses still uses the hotel rent index", "[development][rent]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.houses_before_hotel = 3;
    auto g = one_brown(rules);
    build(g, alice, 3, 4);
    CHECK(level(g, 3) == 4U);
    CHECK(g.bank().houses_available == 32U);
    CHECK(g.bank().hotels_available == 11U);
    no_action(g, alice, {8, 9}, 20);
    land(g, bob, {11, 12}, 3);
    REQUIRE(g.resolve_owned_landing(bob)->amount == 450);
    conserved(g);
}

TEST_CASE("Independent finite building inventories block construction before any debit", "[development]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.require_even_building = false;
    bool houses = false;
    SECTION("House shortage") { rules.house_limit = 1; houses = true; }
    SECTION("Hotel shortage") { rules.hotel_limit = 1; rules.house_limit = 0; }
    auto g = both_brown(rules);
    if (houses) {
        build(g, alice, 3);
    } else {
        build(g, alice, 3, 5);
        build(g, alice, 6, 4);
    }
    const auto balance = g.player(alice).cash;
    CHECK_THROWS_AS(g.preview_build(alice, pos(g, 6)), std::logic_error);
    CHECK(g.player(alice).cash == balance);
    conserved(g);
}

TEST_CASE("Previewed acquisition retains units and chooses higher rent for the surplus", "[redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 0;
    rules.hotel_limit = 0;
    rules.bank_budget = 4000;
    auto g = one_brown(rules);
    build(g, alice, 3, 5);
    const auto original = g.property(pos(g, 3)).development_costs;
    land(g, alice, {1, 2}, 6);
    const auto cash = g.player(alice).cash;
    const auto preview = g.preview_purchase(alice);
    CHECK(preview.development.refund_due == 0);
    CHECK(preview.development.changes.size() == 2U);
    CHECK_THROWS_AS(g.purchase_landing(alice), std::logic_error);
    CHECK(g.player(alice).cash == cash);
    CHECK(level(g, 3) == 5U);
    CHECK_FALSE(g.property(pos(g, 6)).owner);
    auto wrong = preview;
    ++wrong.price;
    CHECK_THROWS_AS(g.purchase_landing(alice, wrong), std::logic_error);
    g.purchase_landing(alice, preview);
    CHECK(level(g, 3) == 3U); // Baltic has the higher marginal rent
    CHECK(level(g, 6) == 2U);
    CHECK(g.player(alice).cash == cash - 60);
    std::vector<DevelopmentUnit> combined = g.property(pos(g, 3)).development_costs;
    const auto& rest = g.property(pos(g, 6)).development_costs;
    combined.insert(combined.end(), rest.begin(), rest.end());
    CHECK(combined == original);
    conserved(g);
}

TEST_CASE("Hotel redistribution with insufficient houses loses the minimum units and refunds half", "[redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 4;
    rules.hotel_limit = 1;
    rules.bank_budget = 4000;
    auto g = one_brown(rules);
    build(g, alice, 3, 5);
    land(g, alice, {1, 2}, 6);
    const auto preview = g.preview_purchase(alice);
    CHECK(preview.development.refund_due == 25);
    CHECK(preview.development.refund_paid == 25);
    CHECK(preview.development.houses_after == 0U);
    CHECK(preview.development.hotels_after == 1U);
    const auto balance = g.player(alice).cash;
    CHECK(g.preview_purchase(alice) == preview); // previews are read-only
    CHECK(g.player(alice).cash == balance);
    g.purchase_landing(alice, preview);
    CHECK(level(g, 3) == 2U);
    CHECK(level(g, 6) == 2U);
    CHECK(g.player(alice).cash == balance - 60 + 25);
    conserved(g);
}

TEST_CASE("Declining an acquisition preview and losing an auction leave improvements unchanged", "[redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    auto g = one_brown(rules);
    build(g, alice, 3, 3);
    land(g, alice, {1, 2}, 6);
    CHECK_FALSE(g.preview_purchase(alice).development.changes.empty());
    g.decline_landing(alice);
    const auto bid = g.preview_bid(alice, 1);
    CHECK_FALSE(bid.development.changes.empty());
    CHECK_THROWS_AS(g.bid(alice, 1), std::logic_error);
    g.bid(alice, 1, bid);
    CHECK(level(g, 3) == 3U);
    g.bid(bob, 2);
    g.pass_auction(alice);
    CHECK(g.property(pos(g, 6)).owner == bob);
    CHECK(level(g, 3) == 3U);
    CHECK(level(g, 6) == 0U);
    conserved(g);
}

TEST_CASE("Winning a deed auction applies the same confirmed redistribution plan", "[redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    auto g = one_brown(rules);
    build(g, alice, 3, 3);
    land(g, alice, {1, 2}, 6);
    g.decline_landing(alice);
    const auto preview = g.preview_bid(alice, 10);
    g.bid(alice, 10, preview);
    g.pass_auction(bob);
    CHECK(level(g, 3) == 2U);
    CHECK(level(g, 6) == 1U);
    CHECK(g.player(alice).cash == preview.cash_after);
    conserved(g);
}

TEST_CASE("Ordinary hotel downgrade shortage can liquidate to zero without orphan pieces", "[development]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 4;
    rules.hotel_limit = 1;
    SECTION("Even building") {}
    SECTION("Uneven building") { rules.require_even_building = false; }
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    build(g, alice, 3, 5);
    no_action(g, alice, {8, 9}, 20);
    build(g, bob, 6, 4);
    no_action(g, bob, {6, 8}, 20);
    CHECK(g.bank().houses_available == 0U);
    const auto plan = g.preview_sell(alice, pos(g, 3));
    CHECK(plan.refund_due == 125);
    REQUIRE(plan.changes.size() == 1U);
    CHECK(plan.changes.front().after.empty());
    g.sell(alice, pos(g, 3), plan);
    CHECK(level(g, 3) == 0U);
    CHECK(level(g, 6) == 4U);
    CHECK(g.bank().hotels_available == 1U);
    conserved(g);
}

TEST_CASE("Mortgages lock interest, block construction and conserve finite cash", "[mortgage]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.bank_budget = 4000;
    rules.mortgage_interest_percent = 13;
    auto g = both_brown(rules);
    const auto before = g.player(alice).cash;
    g.mortgage(alice, pos(g, 3));
    CHECK(g.property(pos(g, 3)).mortgage_principal == 30);
    CHECK(g.property(pos(g, 3)).mortgage_interest_due == 3);
    CHECK(g.redemption_cost(pos(g, 3)) == 33);
    CHECK(g.player(alice).cash == before + 30);
    CHECK_THROWS_AS(g.preview_build(alice, pos(g, 3)), std::logic_error);
    CHECK_THROWS_AS(g.preview_build(alice, pos(g, 6)), std::logic_error);
    CHECK_THROWS_AS(g.mortgage(alice, pos(g, 3)), std::logic_error);
    g.redeem(alice, pos(g, 3));
    CHECK_FALSE(g.property(pos(g, 3)).mortgage_principal);
    CHECK(g.player(alice).cash == before - 3);
    build(g, alice, 6);
    CHECK_THROWS_AS(g.mortgage(alice, pos(g, 3)), std::logic_error);
    sell(g, alice, 6);
    g.mortgage(alice, pos(g, 3));
    conserved(g);
}

TEST_CASE("Mortgage group bonus toggle applies to streets and mortgaged destinations collect no rent", "[mortgage][rent]") {
    SetupRules rules;
    SECTION("Count mortgaged group members") {}
    SECTION("Exclude mortgaged group members") { rules.group_bonus_includes_mortgages = false; }
    auto g = both_brown(rules);
    g.mortgage(alice, pos(g, 6));
    no_action(g, alice, {1, 3}, 10);
    land(g, bob, {1, 2}, 3);
    CHECK(g.resolve_owned_landing(bob)->amount == (rules.group_bonus_includes_mortgages ? 8 : 4));
    no_action(g, alice, {4, 6}, 20);
    land(g, bob, {1, 2}, 6);
    CHECK_FALSE(g.resolve_owned_landing(bob));
}

TEST_CASE("Actual developed rent and gross tax include recorded costs rather than mortgage principal", "[mortgage][tax]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.income_tax_mode = IncomeTaxMode::percentage;
    auto g = one_brown(rules);
    build(g, alice, 3, 2);
    const auto cash = g.player(alice).cash;
    // Move around the board to the tax square. Two movements with a non-double.
    no_action(g, alice, {8, 9}, 20);
    land(g, bob, {11, 12}, 3);
    const auto rent = g.resolve_owned_landing(bob);
    REQUIRE(rent);
    CHECK(rent->amount == 60);
    land(g, alice, {11, 13}, 4);
    const auto tax = g.resolve_tax_landing(alice);
    CHECK(tax.amount == (cash + 60 + 200 + 60 + 100) / 10);
}

TEST_CASE("Mortgage may fund a pending debt without advancing or charging twice", "[mortgage][debt]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 60;
    rules.bank_budget = 300;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[6]);
    auto g = one_brown(rules, BoardDefinition{"test", 1, "$", spaces});
    land(g, alice, {1, 2}, 6);
    const auto obligation = g.resolve_tax_landing(alice);
    CHECK(g.pending_debt() == obligation);
    CHECK(g.player(alice).cash == 40);
    const auto moves = g.completed_moves();
    g.mortgage(alice, pos(g, 3));
    CHECK(g.player(alice).cash == 70);
    CHECK(g.completed_moves() == moves);
    g.pay_pending_debt(alice);
    CHECK(g.player(alice).cash == 10);
    CHECK_THROWS_AS(g.pay_pending_debt(alice), std::logic_error);
    conserved(g);
}

TEST_CASE("Scarce building auction is cash-backed and charges actual premium to the winner", "[development][auction]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 1;
    rules.bank_budget = 4000;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    const auto moves = g.completed_moves();
    g.start_building_auction(alice, {{bob, pos(g, 6)}, {alice, pos(g, 3)}});
    CHECK(g.minimum_building_bid() == 50);
    CHECK_THROWS_AS(g.preview_building_bid(bob, 51), std::logic_error);
    CHECK_THROWS_AS(g.preview_building_bid(alice, 49), std::logic_error);
    const auto a = g.preview_building_bid(alice, 51);
    g.bid_building(alice, 51, a);
    CHECK(level(g, 3) == 0U);
    const auto b = g.preview_building_bid(bob, 61);
    g.bid_building(bob, 61, b);
    g.pass_building(alice);
    CHECK_FALSE(g.building_auction());
    CHECK(g.current_player() == alice);
    CHECK(g.completed_moves() == moves);
    CHECK(level(g, 6) == 1U);
    CHECK(g.property(pos(g, 6)).development_costs.front().cost == 61);
    CHECK(g.bank().houses_available == 0U);
    no_action(g, alice, {8, 9}, 20);
    const auto before = g.player(bob).cash;
    sell(g, bob, 6);
    CHECK(g.player(bob).cash == before + 30);
    conserved(g);
}

TEST_CASE("Invalid construction and mortgage rules are rejected at setup", "[setup]") {
    SetupRules rules;
    SECTION("Hotel threshold") { rules.houses_before_hotel = 2; }
    SECTION("Interest") { rules.mortgage_interest_percent = 101; }
    CHECK_THROWS_AS(start(rules), std::invalid_argument);
}

TEST_CASE("Finite bank refuses a voluntary sale but caps an emergency liquidation refund", "[development][debt]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.bank_budget = 3000;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 2000;
    auto g = one_brown(rules);
    build(g, alice, 3);
    no_action(g, alice, {8, 9}, 20);
    no_action(g, bob, {1, 19}, 0); // consumes the whole finite reserve
    REQUIRE(g.bank().cash_reserve == 0);
    const auto cash = g.player(alice).cash;
    CHECK_THROWS_AS(g.preview_sell(alice, pos(g, 3)), std::logic_error);
    CHECK(level(g, 3) == 1U);
    CHECK(g.player(alice).cash == cash);
    land(g, alice, {11, 13}, 4);
    (void)g.resolve_tax_landing(alice);
    REQUIRE(g.pending_debt());
    const auto liquidation = g.preview_sell(alice, pos(g, 3));
    CHECK(liquidation.refund_due == 25);
    CHECK(liquidation.refund_paid == 0);
    g.sell(alice, pos(g, 3), liquidation);
    CHECK(level(g, 3) == 0U);
    CHECK(g.pending_debt()->amount == 2000);
    CHECK(g.player(alice).cash == cash);
    conserved(g);
}

TEST_CASE("Jail restrictions are independent and mandatory fine liquidation bypasses ordinary mortgage restriction", "[mortgage][jail]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.starting_cash = 100;
    rules.jail_attempt_limit = 1;
    rules.jailed_can_build_sell = false;
    rules.jailed_can_mortgage_redeem = false;
    auto g = one_brown(rules);
    REQUIRE(g.roll_movement(alice, DiceRoll{13, 14}).outcome == MoveOutcome::sent_to_jail);
    no_action(g, bob, {1, 19}, 0);
    REQUIRE(g.player(alice).jailed);
    CHECK_THROWS_AS(g.preview_build(alice, pos(g, 3)), std::logic_error);
    CHECK_THROWS_AS(g.mortgage(alice, pos(g, 3)), std::logic_error);
    REQUIRE(g.roll_movement(alice, DiceRoll{1, 2}).outcome == MoveOutcome::jail_fine_due);
    g.mortgage(alice, pos(g, 3));
    CHECK(g.player(alice).cash == 70);
    REQUIRE(g.pay_jail_fine(alice));
    CHECK(g.player(alice).cash == 20);
    CHECK_FALSE(g.player(alice).jailed);
    CHECK(g.pending_landing()->space == pos(g, 13));
}

TEST_CASE("Other owners' group holdings do not block individual construction or mortgage", "[development][mortgage]") {
    SetupRules rules;
    rules.require_complete_group = false;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    build(g, alice, 3, 2);
    no_action(g, alice, {8, 9}, 20);
    g.mortgage(bob, pos(g, 6));
    CHECK(g.property(pos(g, 6)).mortgage_principal == 30);
    g.redeem(bob, pos(g, 6));
    build(g, bob, 6, 2);
    CHECK(level(g, 3) == 2U);
    CHECK(level(g, 6) == 2U);
    conserved(g);
}

TEST_CASE("Utility and railroad mortgage counts use the group bonus option", "[mortgage][rent]") {
    SetupRules rules;
    bool utility = false;
    SECTION("Railroad include") {}
    SECTION("Railroad exclude") { rules.group_bonus_includes_mortgages = false; }
    SECTION("Utility include") { utility = true; }
    SECTION("Utility exclude") { utility = true; rules.group_bonus_includes_mortgages = false; }
    auto spaces = make_us_board().spaces();
    if (utility) {
        std::swap(spaces[5], spaces[12]);
        std::swap(spaces[15], spaces[28]);
    }
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {2, 3}, 5);
    no_action(g, bob, {1, 19}, 20);
    buy(g, alice, {4, 6}, 15);
    no_action(g, bob, {1, 19}, 0);
    g.mortgage(alice, pos(g, 15));
    no_action(g, alice, {2, 3}, 20);
    land(g, bob, {2, 3}, 5);
    const auto expected = utility ? (rules.group_bonus_includes_mortgages ? 50 : 20)
                                  : (rules.group_bonus_includes_mortgages ? 50 : 25);
    REQUIRE(g.resolve_owned_landing(bob)->amount == expected);
    no_action(g, alice, {1, 19}, 0);
    land(g, bob, {4, 6}, 15);
    CHECK_FALSE(g.resolve_owned_landing(bob));
}

TEST_CASE("Gross income tax does not deduct a mortgage principal", "[mortgage][tax]") {
    SetupRules rules;
    rules.income_tax_mode = IncomeTaxMode::percentage;
    auto g = one_brown(rules, make_us_board());
    g.mortgage(alice, pos(g, 3));
    const auto cash = g.player(alice).cash;
    no_action(g, alice, {8, 9}, 20);
    no_action(g, bob, {1, 19}, 0);
    land(g, alice, {11, 13}, 4);
    CHECK(g.resolve_tax_landing(alice).amount == (cash + 200 + 60) / 10);
}

TEST_CASE("Declining all building auction bids leaves bank inventory unchanged", "[development][auction]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 1;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    g.start_building_auction(alice, {{alice, pos(g, 3)}, {bob, pos(g, 6)}});
    g.pass_building(alice);
    g.pass_building(bob);
    CHECK(g.bank().houses_available == 1U);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.current_player() == alice);
}

TEST_CASE("Two hotels redistributed across three streets choose maximum feasible retained units", "[redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 8;
    rules.hotel_limit = 2;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[3], spaces[8]);
    auto g = one_brown(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 6);
    no_action(g, bob, {1, 19}, 0);
    for (unsigned i = 0; i < 5; ++i) {
        build(g, alice, 3);
        build(g, alice, 6);
    }
    CHECK(g.bank().houses_available == 8U);
    CHECK(g.bank().hotels_available == 0U);
    land(g, alice, {1, 2}, 9);
    const auto preview = g.preview_purchase(alice);
    CHECK(preview.development.refund_due == 50);
    g.purchase_landing(alice, preview);
    // Connecticut receives a surplus first, then earlier board position on the rent tie.
    CHECK(level(g, 3) == 3U);
    CHECK(level(g, 6) == 2U);
    CHECK(level(g, 9) == 3U);
    CHECK(g.bank().houses_available == 0U);
    CHECK(g.bank().hotels_available == 2U);
    conserved(g);
}

TEST_CASE("Even hotel shortage liquidation can atomically clear both hotels in the group", "[development]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 8;
    rules.hotel_limit = 2;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {3, 5}, 8);
    buy(g, alice, {1, 2}, 6);
    buy(g, bob, {2, 4}, 14);
    for (unsigned i = 0; i < 5; ++i) {
        build(g, alice, 3);
        build(g, alice, 6);
    }
    no_action(g, alice, {5, 9}, 20);
    build(g, bob, 8, 4);
    build(g, bob, 14, 4);
    no_action(g, bob, {2, 4}, 20);
    REQUIRE(g.bank().houses_available == 0U);
    const auto plan = g.preview_sell(alice, pos(g, 3));
    CHECK(plan.changes.size() == 2U);
    CHECK(plan.refund_due == 250);
    g.sell(alice, pos(g, 3), plan);
    CHECK(level(g, 3) == 0U);
    CHECK(level(g, 6) == 0U);
    CHECK(g.bank().hotels_available == 2U);
    conserved(g);
}
