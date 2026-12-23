#include "property_game/game_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
    g.roll_for_order(alice, DiceRoll{5, 5});
    g.roll_for_order(bob, DiceRoll{1, 2});
    if (three) {
        g.roll_for_order(charlie, DiceRoll{2, 2});
    }
    return g;
}
SpaceId at(const GameState& g, std::size_t pos) { return g.board().at_position(pos).id; }
void land(GameState& g, PlayerId id, DiceRoll roll, std::size_t pos) {
    REQUIRE(g.roll_movement(id, roll).outcome == MoveOutcome::landed);
    REQUIRE(g.pending_landing()->space == at(g, pos));
}
void buy(GameState& g, PlayerId id, DiceRoll roll, std::size_t pos) {
    land(g, id, roll, pos);
    g.purchase_landing(id, g.preview_purchase(id));
}
void pass(GameState& g, PlayerId id, DiceRoll roll, std::size_t pos) {
    land(g, id, roll, pos);
    g.resolve_no_action_landing(id);
}
void build(GameState& g, PlayerId id, std::size_t pos, unsigned n) {
    for (unsigned i = 0; i < n; ++i) {
        g.build(id, at(g, pos), g.preview_build(id, at(g, pos)));
    }
}
void bankrupt(GameState& g, PlayerId id) {
    const auto p = g.preview_bankruptcy(id);
    g.declare_bankruptcy(id, p);
}
std::size_t level(const GameState& g, std::size_t pos) {
    return g.property(at(g, pos)).development_costs.size();
}
void conserve(const GameState& g) {
    if (g.rules().bank_budget) {
        Money sum = *g.bank().cash_reserve + g.bank().parking_escrow;
        for (const auto& p : g.players()) {
            sum += p.cash;
        }
        CHECK(sum == *g.rules().bank_budget);
    }
    std::uint32_t houses = 0;
    std::uint32_t hotels = 0;
    for (const auto& s : g.board().spaces()) {
        if (s.kind == SpaceKind::street) {
            const auto n = static_cast<std::uint32_t>(g.property(s.id).development_costs.size());
            if (n == g.rules().houses_before_hotel + 1U) {
                ++hotels;
            } else {
                houses += n;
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
BoardDefinition tax_at_six() {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[6]);
    return {"test", 1, "$", spaces};
}
SetupRules high_tax() {
    SetupRules rules;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 10000;
    return rules;
}
}

TEST_CASE("Unfunded compulsory jail fine is a normal identified debt and resumes the same roll", "[debt][jail]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.jail_attempt_limit = 1;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    REQUIRE(g.roll_movement(alice, DiceRoll{13, 14}).outcome == MoveOutcome::sent_to_jail);
    pass(g, bob, {1, 19}, 0);
    REQUIRE(g.roll_movement(alice, DiceRoll{1, 2}).outcome == MoveOutcome::jail_fine_due);
    REQUIRE(g.pending_debt());
    const auto debt = *g.pending_debt();
    CHECK(debt.cause == PaymentCause::jail_fine);
    CHECK(g.financing_player() == alice);
    CHECK_THROWS_AS(g.preview_bankruptcy(alice), std::logic_error);
    g.mortgage(alice, at(g, 3));
    const auto before = g.completed_moves();
    g.pay_pending_debt(alice);
    CHECK_FALSE(g.pending_debt());
    CHECK_FALSE(g.pending_jail_fine());
    CHECK(g.pending_landing()->space == at(g, 13));
    CHECK(g.last_debt_settlement()->obligation == debt);
    CHECK(g.last_debt_settlement()->paid == 50);
    CHECK(g.completed_moves() == before);
    CHECK_THROWS_AS(g.pay_pending_debt(alice), std::logic_error);
}

TEST_CASE("Bankruptcy clears mortgaged titles and serializes bank auctions before next turn", "[debt][bankruptcy]") {
    auto rules = high_tax();
    rules.auctions_enabled = false; // bankruptcy auctions have their own independent switch
    rules.bank_budget = 6000;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[11]);
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces}, true);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    pass(g, charlie, {1, 19}, 20);
    buy(g, alice, {1, 2}, 6);
    pass(g, bob, {1, 19}, 0);
    pass(g, charlie, {1, 19}, 0);
    g.mortgage(alice, at(g, 3));
    land(g, alice, {2, 3}, 11);
    const auto debt = g.resolve_tax_landing(alice);
    const auto before = g.completed_moves();
    const auto p = g.preview_bankruptcy(alice);
    CHECK(g.player(alice).active);
    CHECK(g.property(at(g, 3)).mortgage_principal == 30);
    auto stale = p;
    ++stale.written_off;
    CHECK_THROWS_AS(g.declare_bankruptcy(alice, stale), std::logic_error);
    g.declare_bankruptcy(alice, p);
    CHECK_FALSE(g.player(alice).active);
    CHECK(g.player(alice).cash == 0);
    CHECK_FALSE(g.property(at(g, 3)).owner);
    CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
    CHECK(g.last_debt_settlement()->obligation == debt);
    CHECK(g.last_debt_settlement()->written_off == p.written_off);
    CHECK(g.completed_moves() == before);
    REQUIRE(g.auction());
    CHECK(g.auction()->space == at(g, 3));
    CHECK(g.auction()->next_bidder == bob);
    CHECK_THROWS_AS(g.bid(alice, 10), std::logic_error);
    g.bid(bob, 10);
    g.pass_auction(charlie);
    CHECK(g.property(at(g, 3)).owner == bob);
    REQUIRE(g.auction());
    CHECK(g.auction()->space == at(g, 6));
    g.pass_auction(bob);
    g.pass_auction(charlie);
    CHECK_FALSE(g.auction());
    CHECK_FALSE(g.bankruptcy_context());
    CHECK_FALSE(g.property(at(g, 6)).owner);
    CHECK(g.current_player() == bob);
    CHECK(g.completed_moves() == before + 1);
    CHECK(g.victory().kind == VictoryKind::none);
    conserve(g);
}

TEST_CASE("Victory waits for final bankruptcy auction even with a single survivor", "[bankruptcy][victory]") {
    auto rules = high_tax();
    auto g = start(rules, tax_at_six());
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    (void)g.resolve_tax_landing(alice);
    bankrupt(g, alice);
    REQUIRE(g.auction());
    CHECK(g.victory().kind == VictoryKind::none);
    g.bid(bob, 1);
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK(g.phase() == TurnPhase::finished);
    CHECK(g.victory().kind == VictoryKind::winner);
    CHECK(g.victory().winner == bob);
    CHECK_FALSE(g.current_player());
    CHECK_THROWS_AS(g.roll_movement(bob, DiceRoll{1, 2}), std::logic_error);
}

TEST_CASE("Disabled bankruptcy auctions preserve returned deeds and optional solo play ends in a draw", "[bankruptcy][victory]") {
    auto rules = high_tax();
    rules.bankruptcy_auctions_enabled = false;
    rules.continue_with_sole_survivor = true;
    auto g = start(rules, tax_at_six());
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    (void)g.resolve_tax_landing(alice);
    bankrupt(g, alice);
    CHECK_FALSE(g.auction());
    CHECK_FALSE(g.property(at(g, 3)).owner);
    CHECK(g.victory().winner == bob);
    CHECK(g.current_player() == bob);
    land(g, bob, {12, 14}, 6);
    (void)g.resolve_tax_landing(bob);
    bankrupt(g, bob);
    CHECK(g.victory().kind == VictoryKind::draw);
    CHECK_FALSE(g.victory().winner);
    CHECK(g.phase() == TurnPhase::finished);
}

TEST_CASE("Bankruptcy refuses a debt that available mortgage advances or building resales can cover", "[debt][bankruptcy]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 60;
    auto g = start(rules, tax_at_six());
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    (void)g.resolve_tax_landing(alice);
    CHECK_THROWS_AS(g.preview_bankruptcy(alice), std::logic_error);
    CHECK(g.player(alice).active);
    g.mortgage(alice, at(g, 3));
    g.pay_pending_debt(alice);
    CHECK(g.player(alice).cash == 10);
}

TEST_CASE("Forced entire-estate liquidation caps the refund and returns physical inventory", "[debt][bankruptcy]") {
    auto rules = high_tax();
    rules.require_complete_group = false;
    rules.bankruptcy_auctions_enabled = false;
    rules.bank_budget = 3000;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    build(g, alice, 3, 1);
    pass(g, alice, {8, 9}, 20);
    pass(g, bob, {1, 19}, 0);
    REQUIRE(g.bank().cash_reserve == 0);
    land(g, alice, {11, 13}, 4);
    (void)g.resolve_tax_landing(alice);
    const auto p = g.preview_bankruptcy(alice);
    CHECK(p.liquidation.refund_due == 25);
    CHECK(p.liquidation.refund_paid == 0);
    CHECK(level(g, 3) == 1U);
    g.declare_bankruptcy(alice, p);
    CHECK(level(g, 3) == 0U);
    CHECK(g.bank().houses_available == 32U);
    CHECK(g.player(alice).cash == 0);
    conserve(g);
}

TEST_CASE("Player creditor receives cash and bare deeds, and redistribution preserves existing cost basis", "[debt][bankruptcy][redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 4;
    rules.hotel_limit = 1;
    rules.bank_budget = 4000;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    std::get<StreetRents>(spaces[6].deed->rents).by_level[5] = 10000;
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    g.mortgage(alice, at(g, 3));
    pass(g, alice, {8, 9}, 20);
    build(g, bob, 6, 5);
    pass(g, bob, {6, 8}, 20);
    land(g, alice, {12, 14}, 6);
    const auto debt = g.resolve_owned_landing(alice).value();
    const auto before = g.player(bob).cash;
    const auto p = g.preview_bankruptcy(alice);
    CHECK(p.redistribution_refund_due == 25);
    CHECK(p.redistribution_refund_paid == 25);
    g.declare_bankruptcy(alice, p);
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK(g.property(at(g, 3)).mortgage_principal == 30);
    CHECK(level(g, 3) == 2U);
    CHECK(level(g, 6) == 2U);
    CHECK(g.player(bob).cash == before + p.cash_to_creditor + 25);
    CHECK(g.last_debt_settlement()->obligation == debt);
    CHECK(g.phase() == TurnPhase::awaiting_bankruptcy_mortgages);
    CHECK(g.victory().kind == VictoryKind::none);
    CHECK_THROWS_AS(g.choose_bankruptcy_mortgages(bob, {}), std::logic_error);
    g.choose_bankruptcy_mortgages(bob, {{at(g, 3), MortgageTransferChoice::retain}});
    CHECK(g.player(bob).cash == before + p.cash_to_creditor + 25 - 3);
    CHECK(g.last_debt_settlement()->obligation.cause == PaymentCause::mortgage_transfer);
    CHECK(g.last_debt_settlement()->obligation.id > debt.id);
    CHECK(g.redemption_cost(at(g, 3)) == 33);
    CHECK(g.phase() == TurnPhase::finished);
    conserve(g);
}

TEST_CASE("Unfunded inherited mortgage redemption opens independent creditor debt then resumes original turn", "[bankruptcy][mortgage]") {
    SetupRules rules;
    rules.starting_cash = 1000;
    rules.mortgage_transfer_mode = MortgageTransferMode::immediate_redemption;
    rules.bankruptcy_auctions_enabled = false;
    auto spaces = make_us_board().spaces();
    spaces[3].deed->price = 1000;
    spaces[3].deed->mortgage_value = 500;
    spaces[5].deed->price = 1000;
    spaces[5].deed->mortgage_value = 500;
    std::get<RailroadRents>(spaces[5].deed->rents).by_count[0] = 10000;
    bool cascade = false;
    SECTION("Recipient can finance") {}
    SECTION("Recipient cannot finance") { cascade = true; spaces[5].deed->mortgage_value = 0; }
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 3}, 5);
    g.mortgage(alice, at(g, 3));
    land(g, alice, {1, 1}, 5);
    const auto original = g.resolve_owned_landing(alice).value();
    const auto before = g.completed_moves();
    bankrupt(g, alice);
    REQUIRE(g.pending_debt());
    const auto fee = *g.pending_debt();
    CHECK(fee.id > original.id);
    CHECK(fee.cause == PaymentCause::mortgage_transfer);
    CHECK(fee.payer == bob);
    CHECK(fee.amount == 550);
    CHECK(g.player(bob).cash == 500);
    CHECK(g.financing_player() == bob);
    CHECK(g.current_player() == alice); // original interrupted turn
    CHECK(g.completed_moves() == before);
    if (cascade) {
        bankrupt(g, bob);
        CHECK_FALSE(g.player(bob).active);
        CHECK_FALSE(g.property(at(g, 3)).owner);
        CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
        CHECK(g.victory().kind == VictoryKind::draw);
    } else {
        CHECK_THROWS_AS(g.preview_bankruptcy(bob), std::logic_error);
        g.mortgage(bob, at(g, 5));
        g.pay_pending_debt(bob);
        CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
        CHECK(g.player(bob).cash == 450);
        CHECK(g.victory().winner == bob);
    }
    CHECK(g.completed_moves() == before + 1);
    CHECK(g.phase() == TurnPhase::finished);
    CHECK_FALSE(g.pending_debt());
    CHECK_FALSE(g.bankruptcy_context());
    CHECK_THROWS_AS(g.pay_pending_debt(bob), std::logic_error);
}

TEST_CASE("Modern mortgage inheritance defers the fee and retains the original redemption amount", "[bankruptcy][mortgage]") {
    SetupRules rules;
    rules.mortgage_transfer_mode = MortgageTransferMode::defer;
    auto spaces = make_us_board().spaces();
    std::get<RailroadRents>(spaces[5].deed->rents).by_count[0] = 10000;
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 3}, 5);
    g.mortgage(alice, at(g, 3));
    land(g, alice, {1, 1}, 5);
    const auto debt = g.resolve_owned_landing(alice).value();
    bankrupt(g, alice);
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK(g.redemption_cost(at(g, 3)) == 33);
    CHECK(g.last_debt_settlement()->obligation == debt);
    CHECK_FALSE(g.pending_debt());
    CHECK(g.victory().winner == bob);
}

TEST_CASE("Financing an optional purchase allows a mortgage before cash commitment", "[debt][purchase]") {
    SetupRules rules;
    rules.starting_cash = 100;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    CHECK_FALSE(g.can_purchase_landing(alice));
    CHECK(g.financing_player() == alice);
    g.mortgage(alice, at(g, 3));
    CHECK(g.can_purchase_landing(alice));
    g.purchase_landing(alice, g.preview_purchase(alice));
    CHECK(g.player(alice).cash == 10);
    CHECK(g.property(at(g, 6)).owner == alice);
}

TEST_CASE("Auction challenger may raise cash without invalidating leader's accepted acquisition", "[debt][auction]") {
    SetupRules rules;
    rules.starting_cash = 100;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    g.decline_landing(alice);
    g.bid(alice, 30);
    g.bid(bob, 50);
    CHECK(g.financing_player() == alice);
    CHECK_THROWS_AS(g.bid(alice, 51), std::logic_error);
    g.mortgage(alice, at(g, 3));
    g.bid(alice, 60);
    g.pass_auction(bob);
    CHECK(g.property(at(g, 6)).owner == alice);
    CHECK(g.player(alice).cash == 10);
}

TEST_CASE("Finite bank mixed sale and mortgage financing is not mistaken for bankruptcy", "[debt][bankruptcy]") {
    SetupRules rules;
    rules.starting_cash = 300;
    rules.bank_budget = 600;
    rules.go_salary = 180;
    rules.require_complete_group = false;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 100;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[9]);
    spaces[3].deed->price = 100;
    spaces[3].deed->mortgage_value = 80;
    std::get<StreetRents>(spaces[3].deed->rents).house_cost = 20;
    spaces[6].deed->price = 100;
    spaces[6].deed->mortgage_value = 0;
    std::get<StreetRents>(spaces[6].deed->rents).house_cost = 60;
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    buy(g, alice, {1, 2}, 6);
    pass(g, bob, {1, 19}, 0);
    build(g, alice, 3, 1);
    build(g, alice, 6, 1);
    REQUIRE(g.bank().cash_reserve == 100);
    REQUIRE(g.player(alice).cash == 20);
    land(g, alice, {1, 2}, 9);
    (void)g.resolve_tax_landing(alice);
    // Selling everything would leave the bank with only 60, unable to
    // advance the 80 mortgage. Selling just the relevant house works.
    CHECK_THROWS_AS(g.preview_bankruptcy(alice), std::logic_error);
    CHECK(level(g, 3) == 1U);
    CHECK(level(g, 6) == 1U);
    g.sell(alice, at(g, 3), g.preview_sell(alice, at(g, 3)));
    g.mortgage(alice, at(g, 3));
    g.pay_pending_debt(alice);
    CHECK(g.player(alice).cash == 10);
    CHECK(g.player(alice).active);
    CHECK(level(g, 6) == 1U);
    conserve(g);
}

TEST_CASE("Emergency complete liquidation is a confirmed funding option without advancing debt", "[debt]") {
    auto rules = high_tax();
    rules.require_complete_group = false;
    auto g = start(rules, tax_at_six());
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    build(g, alice, 3, 3);
    land(g, alice, {1, 2}, 6);
    const auto debt = g.resolve_tax_landing(alice);
    const auto before = g.player(alice).cash;
    const auto p = g.preview_liquidate_all(alice);
    CHECK(p.refund_due == 75);
    CHECK(p.refund_paid == 75);
    g.liquidate_all(alice, p);
    CHECK(g.pending_debt() == debt);
    CHECK(g.player(alice).cash == before + 75);
    CHECK(level(g, 3) == 0U);
    CHECK_THROWS_AS(g.liquidate_all(alice, p), std::logic_error);
}

TEST_CASE("Trade may fund a pending unowned deed purchase without resolving the landing", "[debt][trade]") {
    SetupRules rules;
    rules.starting_cash = 100;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    CHECK_FALSE(g.can_purchase_landing(alice));
    const TradeTerms terms{alice, bob, {0, {at(g, 3)}, {}}, {60, {}, {}}, {}};
    const auto preview = g.preview_trade(terms);
    g.propose_trade(terms, preview);
    g.accept_trade(bob, g.pending_trade()->id, preview);
    CHECK(g.phase() == TurnPhase::awaiting_landing);
    CHECK(g.pending_landing()->space == at(g, 6));
    CHECK(g.can_purchase_landing(alice));
    g.purchase_landing(alice, g.preview_purchase(alice));
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK(g.property(at(g, 6)).owner == alice);
    CHECK(g.player(alice).cash == 0);
}
