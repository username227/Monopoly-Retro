#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"
#include "property_game/ai_controller.hpp"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <utility>

using namespace property_game;

namespace {
constexpr auto alice = static_cast<PlayerId>(1);
constexpr auto bob = static_cast<PlayerId>(2);
GameState start(SetupRules rules = {}, BoardDefinition board = make_us_board()) {
    rules.dice_sides = 20;
    GameState g{std::move(board), rules, {{"Alice", ControllerKind::human, std::nullopt},
                                         {"Bob", ControllerKind::human, std::nullopt}}, 42};
    g.roll_for_order(alice, DiceRoll{5, 5});
    g.roll_for_order(bob, DiceRoll{1, 2});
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
        const auto plan = g.preview_build(id, at(g, pos));
        g.build(id, at(g, pos), plan);
    }
}
TradeTerms deal(TradeBundle a, TradeBundle b) {
    return {alice, bob, std::move(a), std::move(b), {}};
}
TradeBundle bundle(Money cash, std::vector<SpaceId> deeds = {}) {
    return {cash, std::move(deeds), {}};
}
void accept(GameState& g, const TradeTerms& terms) {
    const auto preview = g.preview_trade(terms);
    g.propose_trade(terms, preview);
    REQUIRE(g.pending_trade());
    g.accept_trade(terms.recipient, g.pending_trade()->id, preview);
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
            if (n == g.rules().houses_before_hotel + 1) {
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
BoardDefinition adjacent_brown() {
    auto spaces = make_us_board().spaces();
    std::swap(spaces[1], spaces[6]);
    return {"test", 1, "$", spaces};
}
// Alice has three deeds, Bob one, no improvements.
GameState portfolio(SetupRules rules = {}) {
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 3}, 5);
    buy(g, alice, {1, 2}, 6);
    pass(g, bob, {7, 8}, 20);
    buy(g, alice, {2, 3}, 11);
    pass(g, bob, {1, 19}, 0);
    return g;
}
}

TEST_CASE("Three properties for one plus cash settle as one atomic exchange", "[trade]") {
    SetupRules rules;
    rules.bank_budget = 5000;
    auto g = portfolio(rules);
    const auto terms = deal(bundle(50, {at(g, 3), at(g, 6), at(g, 11)}),
                            bundle(100, {at(g, 5)}));
    const auto before = g.players();
    const auto moves = g.completed_moves();
    const auto bank = g.bank().cash_reserve;
    const auto preview = g.preview_trade(terms);
    CHECK(preview.accounts[0].cash_after == before[0].cash + 50);
    CHECK(preview.accounts[1].cash_after == before[1].cash - 50);
    CHECK(g.property(at(g, 3)).owner == alice);
    g.propose_trade(terms, preview);
    REQUIRE(g.pending_trade());
    CHECK(g.phase() == TurnPhase::awaiting_trade);
    CHECK(g.player(alice).cash == before[0].cash);
    CHECK_THROWS_AS(g.roll_movement(alice, DiceRoll{1, 2}), std::logic_error);
    CHECK_THROWS_AS(g.mortgage(alice, at(g, 3)), std::logic_error);
    CHECK_THROWS_AS(g.accept_trade(alice, g.pending_trade()->id, preview), std::logic_error);
    g.accept_trade(bob, g.pending_trade()->id, preview);
    for (const auto pos : {3U, 6U, 11U}) {
        CHECK(g.property(at(g, pos)).owner == bob);
    }
    CHECK(g.property(at(g, 5)).owner == alice);
    CHECK(g.player(alice).cash == before[0].cash + 50);
    CHECK(g.player(bob).cash == before[1].cash - 50);
    CHECK(g.bank().cash_reserve == bank);
    CHECK(g.current_player() == alice);
    CHECK(g.completed_moves() == moves);
    CHECK_FALSE(g.pending_trade());
    conserve(g);
}

TEST_CASE("Counteroffers replace prior offer IDs, rejection and withdrawal move no assets", "[trade]") {
    auto g = portfolio();
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(100));
    const auto original = g.preview_trade(terms);
    g.propose_trade(terms, original);
    const auto old_id = g.pending_trade()->id;
    const TradeTerms counter{bob, alice, bundle(75), bundle(0, {at(g, 3)}), {}};
    const auto updated = g.preview_trade(counter);
    g.counter_trade(bob, old_id, counter, updated);
    REQUIRE(g.pending_trade());
    const auto new_id = g.pending_trade()->id;
    CHECK(new_id != old_id);
    CHECK(g.pending_trade()->round == 2U);
    CHECK_THROWS_AS(g.accept_trade(bob, old_id, original), std::logic_error);
    CHECK_THROWS_AS(g.reject_trade(bob, new_id), std::logic_error);
    SECTION("Reject") { g.reject_trade(alice, new_id); }
    SECTION("Withdraw") { g.withdraw_trade(bob, new_id); }
    CHECK(g.property(at(g, 3)).owner == alice);
    CHECK(g.player(alice).cash == original.accounts[0].cash_before);
    CHECK_FALSE(g.pending_trade());
    CHECK(g.phase() == TurnPhase::awaiting_roll);
}

TEST_CASE("Accepted counteroffer uses its complete new bundle", "[trade]") {
    auto g = portfolio();
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(100));
    auto p = g.preview_trade(terms);
    g.propose_trade(terms, p);
    TradeTerms counter{bob, alice, bundle(10, {at(g, 5)}), bundle(0, {at(g, 3), at(g, 6)}), {}};
    p = g.preview_trade(counter);
    g.counter_trade(bob, g.pending_trade()->id, counter, p);
    g.accept_trade(alice, g.pending_trade()->id, p);
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK(g.property(at(g, 6)).owner == bob);
    CHECK(g.property(at(g, 5)).owner == alice);
    CHECK(g.player(alice).cash == p.accounts[1].cash_after);
}

TEST_CASE("A stale confirmed preview cannot be submitted after balances or terms change", "[trade]") {
    auto g = portfolio();
    auto terms = deal(bundle(0, {at(g, 3)}), bundle(100));
    const auto stale = g.preview_trade(terms);
    g.mortgage(alice, at(g, 6));
    CHECK_THROWS_AS(g.propose_trade(terms, stale), std::logic_error);
    CHECK_FALSE(g.pending_trade());
    const auto preview = g.preview_trade(terms);
    g.propose_trade(terms, preview);
    auto edited = preview;
    ++edited.accounts[0].cash_after;
    CHECK_THROWS_AS(g.accept_trade(bob, g.pending_trade()->id, edited), std::logic_error);
    CHECK(g.pending_trade());
    g.withdraw_trade(alice, g.pending_trade()->id);
    CHECK(g.property(at(g, 3)).owner == alice);
}

TEST_CASE("Invalid bundles are rejected before any asset movement", "[trade]") {
    auto g = portfolio();
    auto terms = deal(bundle(0, {at(g, 3)}), bundle(100));
    SECTION("Duplicate") { terms.offered.deeds.push_back(at(g, 3)); }
    SECTION("Not owned") { terms.offered.deeds.push_back(at(g, 5)); }
    SECTION("Bank deed") { terms.offered.deeds.push_back(at(g, 39)); }
    SECTION("Negative cash") { terms.offered.cash = -1; }
    SECTION("Unfunded") { terms.requested.cash = 10000; }
    SECTION("Self trade") { terms.recipient = alice; }
    SECTION("Unheld jail-release card") { terms.requested.jail_cards.push_back({DeckKind::chance, 1}); }
    SECTION("Irrelevant mortgage choice") { terms.mortgage_choices.push_back({at(g, 3), MortgageTransferChoice::retain}); }
    const auto cash = g.player(alice).cash;
    CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
    CHECK(g.player(alice).cash == cash);
    CHECK(g.property(at(g, 3)).owner == alice);
    CHECK_FALSE(g.pending_trade());
}

TEST_CASE("Mortgage transfer modes charge correct fees once and preserve locked redemption costs", "[trade][mortgage]") {
    SetupRules rules;
    rules.bank_budget = 5000;
    auto choice = MortgageTransferChoice::retain;
    bool redeemed = false;
    Money fee = 3;
    SECTION("Historical retention") {}
    SECTION("Historical immediate redemption") { choice = MortgageTransferChoice::redeem; redeemed = true; fee = 33; }
    SECTION("Forced redemption") { rules.mortgage_transfer_mode = MortgageTransferMode::immediate_redemption; redeemed = true; fee = 33; }
    SECTION("Modern defer") { rules.mortgage_transfer_mode = MortgageTransferMode::defer; fee = 0; }
    auto g = portfolio(rules);
    g.mortgage(alice, at(g, 3));
    auto terms = deal(bundle(0, {at(g, 3)}), bundle(70));
    if (rules.mortgage_transfer_mode == MortgageTransferMode::historical_choice) {
        CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
        terms.mortgage_choices.push_back({at(g, 3), choice});
    }
    const auto before = g.player(bob).cash;
    const auto reserve = *g.bank().cash_reserve;
    const auto preview = g.preview_trade(terms);
    REQUIRE(preview.mortgages.size() == 1U);
    CHECK(preview.mortgages.front().payable_now == fee);
    CHECK(preview.mortgages.front().redeemed == redeemed);
    accept(g, terms);
    CHECK(g.player(bob).cash == before - 70 - fee);
    CHECK(g.bank().cash_reserve == reserve + fee);
    CHECK(g.property(at(g, 3)).mortgage_principal.has_value() != redeemed);
    if (!redeemed) {
        CHECK(g.redemption_cost(at(g, 3)) == 33);
        pass(g, alice, {4, 5}, 20);
        g.redeem(bob, at(g, 3));
        CHECK(g.player(bob).cash == before - 70 - fee - 33);
        CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
    }
    conserve(g);
}

TEST_CASE("Trade fees may be financed by cash received in the same deal", "[trade][mortgage]") {
    SetupRules rules;
    rules.starting_cash = 200;
    rules.mortgage_transfer_mode = MortgageTransferMode::immediate_redemption;
    rules.bank_budget = 600;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 3}, 5); // Bob has no cash
    g.mortgage(alice, at(g, 3));
    CHECK_THROWS_AS(g.preview_trade(deal(bundle(0, {at(g, 3)}), bundle(0))), std::logic_error);
    accept(g, deal(bundle(33, {at(g, 3)}), bundle(0)));
    CHECK(g.player(bob).cash == 0);
    CHECK(g.property(at(g, 3)).owner == bob);
    CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
    conserve(g);
}

TEST_CASE("A seller cannot transfer a street while any seller-owned group street is developed", "[trade]") {
    SetupRules rules;
    rules.require_complete_group = false;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    buy(g, alice, {1, 2}, 6);
    pass(g, bob, {1, 19}, 0);
    build(g, alice, 3, 1);
    const auto terms = deal(bundle(0, {at(g, 6)}), bundle(100));
    CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
    CHECK(level(g, 3) == 1U);
    g.sell(alice, at(g, 3), g.preview_sell(alice, at(g, 3)));
    accept(g, terms);
    CHECK(g.property(at(g, 6)).owner == bob);
}

TEST_CASE("Trade can redistribute onto a mortgaged acquired street but rent is suppressed until redeemed", "[trade][redistribution][mortgage]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.bank_budget = 4000;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    build(g, alice, 3, 3);
    pass(g, alice, {8, 9}, 20);
    g.mortgage(bob, at(g, 6));
    pass(g, bob, {6, 8}, 20);
    auto terms = deal(bundle(70), bundle(0, {at(g, 6)}));
    terms.mortgage_choices.push_back({at(g, 6), MortgageTransferChoice::retain});
    const auto p = g.preview_trade(terms);
    REQUIRE(p.development.size() == 2U);
    CHECK(level(g, 6) == 0U);
    accept(g, terms);
    CHECK(level(g, 3) == 2U);
    CHECK(level(g, 6) == 1U);
    CHECK(g.property(at(g, 6)).mortgage_principal == 30);
    CHECK_THROWS_AS(g.preview_build(alice, at(g, 6)), std::logic_error);
    pass(g, alice, {1, 19}, 0);
    land(g, bob, {12, 14}, 6);
    CHECK_FALSE(g.resolve_owned_landing(bob));
    g.redeem(alice, at(g, 6));
    CHECK(level(g, 6) == 1U);
    pass(g, alice, {4, 6}, 10);
    land(g, bob, {20, 20}, 6);
    REQUIRE(g.resolve_owned_landing(bob));
    CHECK(g.player(alice).cash == p.accounts[0].cash_after + 200 - 33 + 10);
    conserve(g);
}

TEST_CASE("Two affected groups compete for shared houses using globally optimal retained units and rent", "[trade][redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 4;
    rules.hotel_limit = 2;
    rules.bank_budget = 4000;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    buy(g, alice, {3, 5}, 11);
    buy(g, bob, {3, 4}, 13);
    build(g, alice, 3, 5);
    build(g, alice, 11, 5);
    REQUIRE(g.bank().houses_available == 4U);
    REQUIRE(g.bank().hotels_available == 0U);
    const auto terms = deal(bundle(100), bundle(0, {at(g, 6), at(g, 13)}));
    const auto p = g.preview_trade(terms);
    CHECK(p.accounts[0].development_refund == 175);
    CHECK(p.houses_after == 0U);
    CHECK(p.hotels_after == 2U);
    CHECK(level(g, 3) == 5U);
    CHECK(level(g, 11) == 5U);
    accept(g, terms);
    CHECK(level(g, 3) == 0U);
    CHECK(level(g, 6) == 0U);
    CHECK(level(g, 11) == 2U);
    CHECK(level(g, 13) == 2U);
    conserve(g);
}

TEST_CASE("Even-building disabled preserves existing developments on buyer's streets", "[trade][redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.require_even_building = false;
    auto g = start(rules, adjacent_brown());
    buy(g, alice, {1, 2}, 3);
    buy(g, bob, {2, 4}, 6);
    build(g, alice, 3, 5);
    const auto terms = deal(bundle(100), bundle(0, {at(g, 6)}));
    CHECK(g.preview_trade(terms).development.empty());
    accept(g, terms);
    CHECK(level(g, 3) == 5U);
    CHECK(level(g, 6) == 0U);
    conserve(g);
}

TEST_CASE("Trade can finance a pending tax debt, then restore exactly the interrupted phase", "[trade][debt]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.income_tax_mode = IncomeTaxMode::flat;
    rules.income_flat = 60;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[4], spaces[6]);
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    land(g, alice, {1, 2}, 6);
    const auto obligation = g.resolve_tax_landing(alice);
    REQUIRE(g.pending_debt());
    CHECK_THROWS_AS(g.preview_trade(deal(bundle(0, {at(g, 3)}), bundle(0))), std::logic_error);
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(30));
    accept(g, terms);
    CHECK(g.phase() == TurnPhase::awaiting_debt);
    CHECK(g.pending_debt() == obligation);
    CHECK(g.player(alice).cash == 70);
    g.pay_pending_debt(alice);
    CHECK(g.player(alice).cash == 10);
    CHECK(g.current_player() == bob);
}

TEST_CASE("Historical mortgage choices may differ for multiple deeds in one bundle", "[trade][mortgage]") {
    SetupRules rules;
    rules.bank_budget = 5000;
    auto g = portfolio(rules);
    g.mortgage(alice, at(g, 3));
    g.mortgage(alice, at(g, 6));
    auto terms = deal(bundle(0, {at(g, 3), at(g, 6)}), bundle(50, {at(g, 5)}));
    terms.mortgage_choices = {{at(g, 3), MortgageTransferChoice::redeem},
                              {at(g, 6), MortgageTransferChoice::retain}};
    const auto p = g.preview_trade(terms);
    REQUIRE(p.mortgages.size() == 2U);
    CHECK(p.accounts[1].mortgage_fees == 38); // 33 immediate plus 5 transfer fee
    accept(g, terms);
    CHECK_FALSE(g.property(at(g, 3)).mortgage_principal);
    CHECK(g.property(at(g, 6)).mortgage_principal == 50);
    CHECK(g.redemption_cost(at(g, 6)) == 55);
    conserve(g);
}

TEST_CASE("Independent jail trade permission is checked for both participants", "[trade][jail]") {
    SetupRules rules;
    SECTION("Allowed") {}
    SECTION("Blocked") { rules.jailed_can_trade = false; }
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    REQUIRE(g.roll_movement(bob, DiceRoll{14, 16}).outcome == MoveOutcome::sent_to_jail);
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(70));
    if (rules.jailed_can_trade) {
        accept(g, terms);
        CHECK(g.property(at(g, 3)).owner == bob);
        CHECK(g.player(bob).jailed);
    } else {
        CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
        CHECK(g.property(at(g, 3)).owner == alice);
    }
}

TEST_CASE("A jailed debtor may trade to fund a compulsory fine despite ordinary jail trade restriction", "[trade][debt][jail]") {
    SetupRules rules;
    rules.starting_cash = 100;
    rules.jail_attempt_limit = 1;
    rules.jailed_can_trade = false;
    auto g = start(rules);
    buy(g, alice, {1, 2}, 3);
    pass(g, bob, {1, 19}, 20);
    REQUIRE(g.roll_movement(alice, DiceRoll{13, 14}).outcome == MoveOutcome::sent_to_jail);
    pass(g, bob, {1, 19}, 0);
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(30));
    CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
    REQUIRE(g.roll_movement(alice, DiceRoll{1, 2}).outcome == MoveOutcome::jail_fine_due);
    accept(g, terms);
    CHECK(g.phase() == TurnPhase::awaiting_jail_fine);
    CHECK(g.player(alice).cash == 70);
    REQUIRE(g.pay_jail_fine(alice));
    CHECK(g.player(alice).cash == 20);
    CHECK_FALSE(g.player(alice).jailed);
}

TEST_CASE("First-circuit acquisition rule applies to deeds received via trade", "[trade]") {
    SetupRules rules;
    rules.first_circuit_required = true;
    auto g = start(rules);
    pass(g, alice, {1, 19}, 20);
    pass(g, bob, {1, 19}, 20);
    buy(g, alice, {11, 12}, 3);
    // Alice has completed a circuit, Bob has not. While Alice next gets a turn,
    // Bob lands on a deed before passing GO, declines without acquiring it.
    land(g, bob, {1, 2}, 23);
    g.decline_landing(bob);
    REQUIRE(g.auction());
    REQUIRE(g.auction()->next_bidder == alice);
    g.pass_auction(alice);
    const auto terms = deal(bundle(0, {at(g, 3)}), bundle(100));
    CHECK_THROWS_AS(g.preview_trade(terms), std::logic_error);
    CHECK(g.property(at(g, 3)).owner == alice);
}

TEST_CASE("Negotiation round limit preserves the current offer and allows rejection", "[trade]") {
    auto g = portfolio();
    auto terms = deal(bundle(0, {at(g, 3)}), bundle(70));
    g.propose_trade(terms, g.preview_trade(terms));
    for (unsigned i = 1; i < 32; ++i) {
        const auto prior = g.pending_trade()->id;
        std::swap(terms.proposer, terms.recipient);
        std::swap(terms.offered, terms.requested);
        g.counter_trade(terms.proposer, prior, terms, g.preview_trade(terms));
    }
    REQUIRE(g.pending_trade()->round == 32U);
    const auto prior = g.pending_trade()->id;
    std::swap(terms.proposer, terms.recipient);
    std::swap(terms.offered, terms.requested);
    CHECK_THROWS_AS(g.counter_trade(terms.proposer, prior, terms, g.preview_trade(terms)), std::logic_error);
    CHECK(g.pending_trade()->id == prior);
    g.reject_trade(terms.proposer, prior);
    CHECK_FALSE(g.pending_trade());
    CHECK(g.property(at(g, 3)).owner == alice);
}

TEST_CASE("Two deeds from the same group are acquired simultaneously independent of bundle order", "[trade][redistribution]") {
    SetupRules rules;
    rules.require_complete_group = false;
    rules.house_limit = 5;
    auto spaces = make_us_board().spaces();
    std::swap(spaces[9], spaces[13]);
    auto g = start(rules, BoardDefinition{"test", 1, "$", spaces});
    buy(g, alice, {2, 4}, 6);
    buy(g, bob, {3, 5}, 8);
    buy(g, alice, {4, 5}, 15);
    buy(g, bob, {2, 3}, 13);
    build(g, alice, 6, 5);
    auto terms = deal(bundle(50, {at(g, 15)}), bundle(0, {at(g, 8), at(g, 13)}));
    const auto p = g.preview_trade(terms);
    std::swap(terms.requested.deeds[0], terms.requested.deeds[1]);
    const auto reversed = g.preview_trade(terms);
    CHECK(reversed.development == p.development);
    CHECK(reversed.accounts == p.accounts);
    CHECK(reversed.houses_after == p.houses_after);
    accept(g, terms);
    CHECK(level(g, 6) == 2U);
    CHECK(level(g, 8) == 1U);
    CHECK(level(g, 13) == 2U);
    CHECK(g.property(at(g, 15)).owner == bob);
    CHECK(g.property(at(g, 8)).owner == alice);
    CHECK(g.property(at(g, 13)).owner == alice);
    conserve(g);
}

// Explicit host scheduling exposes the independent, persisted timing rules.
TEST_CASE("Transaction windows permit post-move construction and unrelated between-turn trades","[transaction_timing]") {
    const auto carol = static_cast<PlayerId>(3);
    SetupRules r; r.require_complete_group=false; r.require_even_building=false;
    GameState g(make_us_board(),r,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}},{"Carol",ControllerKind::human,{}}},42);
    REQUIRE(g.rules().construction_timing==TransactionTiming::between_and_own_turn);
    REQUIRE(g.rules().trade_timing==TransactionTiming::between_and_own_turn);
    g.enable_transaction_windows();
    g.roll_for_order(alice,DiceRoll{6,5});
    g.roll_for_order(bob,DiceRoll{2,3});
    g.roll_for_order(carol,DiceRoll{1,2});
    const auto space=at(g,3);
    g.roll_movement(alice,DiceRoll{1,2});
    CHECK_THROWS(g.preview_build(alice,space));
    CHECK_THROWS(g.preview_trade(TradeTerms{bob,carol,{1,{},{}},{},{}}));
    g.purchase_landing(alice,g.preview_purchase(alice));
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
    REQUIRE(g.current_player()==alice);
    CHECK_THROWS(g.roll_movement(alice,DiceRoll{1,2}));
    g.build(alice,space,g.preview_build(alice,space));
    const TradeTerms unrelated{bob,carol,{1,{},{}},{},{}};
    CHECK_THROWS(g.preview_trade(unrelated));
    const TradeTerms incoming{bob,alice,{1,{},{}},{},{}};
    accept(g,incoming);
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
    CHECK_THROWS(g.continue_turn(bob));
    g=deserialize_game(serialize_game(g));
    g.continue_turn(alice);
    REQUIRE(g.phase()==TurnPhase::between_turns);
    REQUIRE(g.current_player()==bob);
    g.build(alice,space,g.preview_build(alice,space));
    const TradeTerms unrelated_to_next{alice,carol,{3,{},{}},{},{}};
    const auto preview=g.preview_trade(unrelated_to_next);
    g.propose_trade(unrelated_to_next,preview);
    g=deserialize_game(serialize_game(g));
    CHECK_THROWS(g.continue_turn(bob));
    g.accept_trade(carol,g.pending_trade()->id,preview);
    REQUIRE(g.phase()==TurnPhase::between_turns);
    g.continue_turn(bob);
    REQUIRE(g.phase()==TurnPhase::awaiting_roll);
    CHECK_THROWS(g.preview_build(alice,space));
    g.roll_movement(bob,DiceRoll{1,2});
    CHECK_THROWS(g.preview_build(alice,space));
    CHECK_THROWS(g.preview_trade(incoming));
    const auto rent=g.quote_ordinary_rent(space,3);
    const auto owed=g.resolve_owned_landing(bob);
    REQUIRE(owed);
    CHECK(owed->amount==rent);
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
}

TEST_CASE("Construction and trading timing rules are independent","[transaction_timing]") {
    SetupRules r; r.require_complete_group=false; r.require_even_building=false;
    r.construction_timing=TransactionTiming::own_turn;
    r.trade_timing=TransactionTiming::before_roll;
    GameState g(make_us_board(),r,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    g.enable_transaction_windows();
    g.roll_for_order(alice,DiceRoll{6,5});
    g.roll_for_order(bob,DiceRoll{1,2});
    const auto space=at(g,3);
    g.roll_movement(alice,DiceRoll{1,2});
    g.purchase_landing(alice,g.preview_purchase(alice));
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
    g.build(alice,space,g.preview_build(alice,space));
    CHECK_THROWS(g.preview_trade(deal({1,{},{}},{})));
    g.continue_turn(alice);
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    CHECK(g.current_player()==bob);
    CHECK_THROWS(g.preview_sell(alice,space));
    accept(g,TradeTerms{bob,alice,{1,{},{}},{},{}});
    auto desired=g.rules();
    desired.trade_timing=TransactionTiming::between_and_own_turn;
    g.apply_rule_changes(desired,g.preview_rule_changes(desired));
    g.roll_movement(bob,DiceRoll{4,6});
    g.resolve_no_action_landing(bob);
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
    g.continue_turn(bob);
    REQUIRE(g.phase()==TurnPhase::between_turns);
    CHECK_THROWS(g.preview_build(alice,space));
    accept(g,deal({1,{},{}},{}));
    g.continue_turn(alice);
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    CHECK_NOTHROW(g.preview_build(alice,space));
}

TEST_CASE("Legacy timing skips windows and the AI advances permissive windows","[transaction_timing]") {
    SetupRules r; r.construction_timing=TransactionTiming::before_roll; r.trade_timing=TransactionTiming::before_roll;
    GameState legacy(make_us_board(),r,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    legacy.enable_transaction_windows();
    legacy.roll_for_order(alice,DiceRoll{6,5});
    legacy.roll_for_order(bob,DiceRoll{1,2});
    buy(legacy,alice,{1,2},3);
    CHECK(legacy.phase()==TurnPhase::awaiting_roll);
    CHECK(legacy.current_player()==bob);
    GameState g(make_us_board(),{},{{"Alice",ControllerKind::predefined_ai,"normal"},
                                    {"Bob",ControllerKind::predefined_ai,"normal"}},42);
    g.enable_transaction_windows();
    g.roll_for_order(alice,DiceRoll{6,5});
    g.roll_for_order(bob,DiceRoll{1,2});
    buy(g,alice,{1,2},3);
    REQUIRE(g.phase()==TurnPhase::awaiting_turn_end);
    for (unsigned i=0; i<100 && g.phase()!=TurnPhase::between_turns; ++i) REQUIRE(step_ai(g));
    REQUIRE(g.phase()==TurnPhase::between_turns);
    for (unsigned i=0; i<100 && g.phase()!=TurnPhase::awaiting_roll; ++i) REQUIRE(step_ai(g));
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    CHECK(g.current_player()==bob);
}

TEST_CASE("Building auction restores the originating between-turn boundary","[transaction_timing]") {
    SetupRules r; r.require_complete_group=false; r.require_even_building=false; r.house_limit=1;
    GameState g(make_us_board(),r,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    g.enable_transaction_windows();
    g.roll_for_order(alice,DiceRoll{6,5});
    g.roll_for_order(bob,DiceRoll{1,2});
    buy(g,alice,{1,2},3);
    g.continue_turn(alice); g.continue_turn(bob);
    buy(g,bob,{2,4},6);
    g.continue_turn(bob);
    REQUIRE(g.phase()==TurnPhase::between_turns);
    g.start_building_auction(bob,{{alice,at(g,3)},{bob,at(g,6)}});
    REQUIRE(g.phase()==TurnPhase::awaiting_building_auction);
    g=deserialize_game(serialize_game(g));
    const auto bid=*g.minimum_building_bid();
    g.bid_building(bob,bid,g.preview_building_bid(bob,bid));
    g.pass_building(alice);
    REQUIRE(g.phase()==TurnPhase::between_turns);
    CHECK(g.property(at(g,6)).development_costs.size()==1U);
    g.continue_turn(alice);
    CHECK(g.phase()==TurnPhase::awaiting_roll);
}
