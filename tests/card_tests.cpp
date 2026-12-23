#include "property_game/game_state.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <stdexcept>
#include <utility>

using namespace property_game;
namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
constexpr auto c = static_cast<PlayerId>(3);
constexpr auto chance = DeckKind::chance;
constexpr auto chest = DeckKind::community_chest;
constexpr auto at(unsigned p) { return static_cast<SpaceId>(p); }
CardDefinition card(CardAction action, Money value = 0, Money hotel = 0,
                    std::optional<SpaceId> target = std::nullopt, std::uint64_t id = 1) {
    return {id, "Test event", action, value, hotel, target};
}
DeckSetup custom(std::vector<CardDefinition> cards, ShuffleMode shuffle = ShuffleMode::cycle) {
    return {CardEdition::custom, shuffle, std::move(cards)};
}
GameState make(SetupRules rules = {}, bool three = false, bool bob_first = false) {
    rules.dice_sides = 20;
    std::vector<PlayerSetup> people{{"A", ControllerKind::human, {}}, {"B", ControllerKind::human, {}}};
    if (three) people.push_back({"C", ControllerKind::human, {}});
    GameState g(make_us_board(), rules, people, 123);
    g.roll_for_order(a, bob_first ? DiceRoll{2, 1} : DiceRoll{3, 4});
    g.roll_for_order(b, bob_first ? DiceRoll{3, 4} : DiceRoll{1, 2});
    if (three) g.roll_for_order(c, DiceRoll{1, 1});
    return g;
}
void chance_land(GameState& g, PlayerId p) { g.roll_movement(p, DiceRoll{3, 4}); }
}
TEST_CASE("Deck editions are independent and historically relevant amounts differ", "[cards]") {
    SetupRules r;
    r.community_chest_deck.edition = CardEdition::revision_2008;
    auto g = make(r);
    CHECK(g.deck(chance).edition == CardEdition::original);
    CHECK(g.deck(chest).edition == CardEdition::revision_2008);
    for (const auto ed : {CardEdition::original, CardEdition::revision_2008, CardEdition::latest}) {
        for (const auto kind : {chance, chest}) {
            const auto cards = make_us_cards(kind, ed);
            REQUIRE(cards.size() == 16);
            CHECK(std::count_if(cards.begin(), cards.end(), [](const auto& x) {return x.action == CardAction::release_card;}) == 1);
        }
    }
    const auto old = make_us_cards(chest, CardEdition::original);
    const auto modern = make_us_cards(chest, CardEdition::latest);
    CHECK(old[3].amount == 45);
    CHECK(modern[3].amount == 50);
    CHECK(old[6].amount == 50);
    CHECK(modern[6].amount == 10);
    CHECK(old[10].amount == 150);
    CHECK(modern[10].amount == 50);
    CHECK(modern[2].description != old[2].description);
}
TEST_CASE("Initial shuffles are reproducible and independent of movement dice", "[cards]") {
    auto g = make();
    auto h = make();
    CHECK(g.deck(chance).order == h.deck(chance).order);
    CHECK(g.deck(chest).order == h.deck(chest).order);
    CHECK(g.deck(chance).order != g.deck(chest).order);
    CHECK(g.rng_state() == 123);
    auto different = make_deck(g.board(), chance, {}, 456);
    CHECK(different.order != g.deck(chance).order);
    auto sorted = g.deck(chance).order;
    std::sort(sorted.begin(), sorted.end());
    for (std::size_t i = 0; i < sorted.size(); ++i) CHECK(sorted[i] == i + 1);
}
TEST_CASE("Cycle draw returns the used card to the bottom without consuming movement RNG", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::collect_bank, 1, 0, {}, 1),
        card(CardAction::collect_bank, 2, 0, {}, 2), card(CardAction::collect_bank, 3, 0, {}, 3)});
    auto g = make(r);
    auto order = g.deck(chance).order;
    const auto rng = g.deck(chance).random.state();
    chance_land(g, a);
    const auto result = g.draw_card(a);
    REQUIRE(result.card);
    CHECK(result.card->id == order.front());
    std::rotate(order.begin(), order.begin() + 1, order.end());
    CHECK(g.deck(chance).order == order);
    CHECK(g.deck(chance).random.state() == rng);
    CHECK(g.rng_state() == 123);
    CHECK(g.completed_moves() == 1);
}
TEST_CASE("Reshuffle after ordinary draw uses only the originating deck RNG", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::collect_bank, 1, 0, {}, 1),
        card(CardAction::collect_bank, 2, 0, {}, 2), card(CardAction::collect_bank, 3, 0, {}, 3)},
        ShuffleMode::reshuffle_after_draw);
    auto g = make(r);
    const auto chest_order = g.deck(chest).order;
    const auto rng = g.deck(chance).random.state();
    chance_land(g, a);
    g.draw_card(a);
    CHECK(g.deck(chance).order.size() == 3);
    CHECK(g.deck(chance).random.state() != rng);
    CHECK(g.deck(chest).order == chest_order);
    CHECK(g.rng_state() == 123);
}
TEST_CASE("Card debts are pending, paid exactly once, and cards return only after resolution", "[cards]") {
    SetupRules r;
    r.starting_cash = 100;
    r.chance_deck = custom({card(CardAction::pay_bank, 150)});
    auto g = make(r);
    chance_land(g, a);
    g.draw_card(a);
    REQUIRE(g.pending_debt());
    CHECK(g.pending_debt()->cause == PaymentCause::card);
    CHECK(g.deck(chance).order.empty());
    CHECK(g.completed_moves() == 0);
    CHECK_THROWS_AS(g.pay_pending_debt(a), std::logic_error);
    auto preview = g.preview_bankruptcy(a);
    g.declare_bankruptcy(a, preview);
    CHECK(g.deck(chance).order == std::vector<std::uint64_t>{1});
    CHECK_FALSE(g.pending_card());
    CHECK(g.victory().winner == b);
    CHECK(g.completed_moves() == 1);
}
TEST_CASE("Card bank awards respect finite money supply", "[cards]") {
    SetupRules r;
    r.bank_budget = 3015;
    r.chance_deck = custom({card(CardAction::collect_bank, 100)});
    auto g = make(r);
    chance_land(g, a);
    const auto result = g.draw_card(a);
    CHECK(result.bank_paid == 15);
    CHECK(result.bank_shortfall == 85);
    CHECK(g.player(a).cash == 1515);
    CHECK(g.bank().cash_reserve == 0);
}
TEST_CASE("Forward movement pays configured salary and keeps consequential landing pending", "[cards]") {
    SetupRules r;
    r.go_salary = 321;
    r.chance_deck = custom({card(CardAction::forward, 0, 0, at(5))});
    auto g = make(r);
    chance_land(g, a);
    const auto result = g.draw_card(a);
    CHECK(result.bank_paid == 321);
    CHECK(g.player(a).completed_circuits == 1);
    CHECK(g.player(a).location == at(5));
    CHECK(g.completed_moves() == 0);
    g.purchase_landing(a);
    CHECK(g.completed_moves() == 1);
    CHECK(g.player(a).cash == 1621);
}
TEST_CASE("Backward card chains resolve destination tax or a second deck without a second move", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::backward, 5)});
    r.community_chest_deck = custom({card(CardAction::collect_bank, 50)});
    auto g = make(r);
    chance_land(g, a);
    g.draw_card(a);
    CHECK(g.player(a).location == at(2));
    CHECK(g.player(a).completed_circuits == 0);
    CHECK(g.card_chain_count() == 1);
    CHECK(g.draw_card(a).deck == chest);
    CHECK(g.player(a).cash == 1550);
    CHECK(g.completed_moves() == 1);
    CHECK(g.card_chain_count() == 0);
}
TEST_CASE("Rail card rent overrides ordinary rent and utility card always rolls fresh dice", "[cards]") {
    SetupRules r;
    SECTION("railroad") {
        r.chance_deck = custom({card(CardAction::next_railroad, 2)});
        auto g = make(r, false, true);
        g.roll_movement(b, DiceRoll{7, 8});
        g.purchase_landing(b);
        chance_land(g, a);
        g.draw_card(a);
        CHECK(g.player(a).location == at(15));
        REQUIRE(g.resolve_owned_landing(a)->amount == 50);
    }
    SECTION("utility") {
        r.chance_deck = custom({card(CardAction::next_utility, 10)});
        auto g = make(r, false, true);
        g.roll_movement(b, DiceRoll{5, 7});
        g.purchase_landing(b);
        chance_land(g, a);
        g.draw_card(a);
        CHECK(g.player(a).location == at(12));
        CHECK(g.resolve_owned_landing(a, DiceRoll{2, 3})->amount == 50);
        CHECK(g.rng_state() == 123);
    }
}
TEST_CASE("Held jail pass can be traded and used, returning to its actual originating deck", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::release_card)});
    auto g = make(r);
    chance_land(g, a);
    g.draw_card(a);
    const JailReleaseCard pass{chance, 1};
    REQUIRE(g.player(a).jail_cards == std::vector<JailReleaseCard>{pass});
    CHECK(g.deck(chance).order.empty());
    TradeTerms terms{};
    terms.proposer = b; terms.recipient = a; terms.requested.jail_cards = {pass}; terms.offered.cash = 10;
    auto preview = g.preview_trade(terms);
    g.propose_trade(terms, preview);
    g.accept_trade(a, g.pending_trade()->id, preview);
    CHECK(g.player(b).jail_cards == std::vector<JailReleaseCard>{pass});
    g.roll_movement(b, DiceRoll{14,16});
    g.roll_movement(a, DiceRoll{2, 1}); // visiting jail
    g.resolve_no_action_landing(a);
    REQUIRE(g.player(b).jailed);
    g.use_jail_card(b, pass);
    CHECK_FALSE(g.player(b).jailed);
    CHECK(g.player(b).jail_cards.empty());
    CHECK(g.deck(chance).order == std::vector<std::uint64_t>{1});
    CHECK(g.phase() == TurnPhase::awaiting_roll);
}
TEST_CASE("Collect-each card continues after an opponent goes bankrupt", "[cards]") {
    SetupRules r;
    r.starting_cash = 20;
    r.chance_deck = custom({card(CardAction::collect_each, 30)});
    auto g = make(r, true);
    chance_land(g, a);
    g.draw_card(a);
    CHECK(g.pending_debt()->payer == b);
    CHECK(g.financing_player() == b);
    g.declare_bankruptcy(b, g.preview_bankruptcy(b));
    REQUIRE(g.pending_debt());
    CHECK(g.pending_debt()->payer == c);
    CHECK(g.completed_moves() == 0);
    g.declare_bankruptcy(c, g.preview_bankruptcy(c));
    CHECK(g.player(a).cash == 60);
    CHECK(g.victory().winner == a);
    CHECK(g.completed_moves() == 1);
    CHECK(g.deck(chance).order.size() == 1);
}
TEST_CASE("Pay-each card stops when drawer is eliminated", "[cards]") {
    SetupRules r;
    r.starting_cash = 30;
    r.chance_deck = custom({card(CardAction::pay_each, 20)});
    auto g = make(r, true);
    chance_land(g, a);
    g.draw_card(a);
    CHECK(g.player(b).cash == 50);
    REQUIRE(g.pending_debt());
    CHECK(g.pending_debt()->recipient == c);
    g.declare_bankruptcy(a, g.preview_bankruptcy(a));
    CHECK(g.player(c).cash == 40);
    CHECK(g.current_player() == b);
    CHECK(g.completed_moves() == 1);
}
TEST_CASE("Custom choice draws Chance without fabricating another movement", "[cards]") {
    SetupRules r;
    r.community_chest_deck = custom({card(CardAction::pay_or_chance, 10)});
    r.chance_deck = custom({card(CardAction::collect_percent_cash, 10)});
    auto g = make(r);
    g.roll_movement(a, DiceRoll{1,1});
    g.draw_card(a);
    REQUIRE(g.phase() == TurnPhase::awaiting_card_choice);
    g.choose_card_action(a, CardChoice::draw_chance);
    CHECK(g.player(a).cash == 1650);
    CHECK(g.current_player() == a);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.completed_moves() == 1);
}
TEST_CASE("Self-referencing custom movement card has bounded resolution", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::forward, 0, 0, at(7))});
    auto g = make(r);
    chance_land(g, a);
    for (int i = 0; i < 64; ++i) CHECK(g.draw_card(a).status == CardDrawStatus::drawn);
    CHECK(g.draw_card(a).status == CardDrawStatus::chain_limit);
    CHECK(g.completed_moves() == 1);
    CHECK(g.current_player() == b);
}
TEST_CASE("Invalid custom card configuration and unrelated actions fail atomically", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::collect_bank, 5), card(CardAction::pay_bank, 5)});
    CHECK_THROWS_AS(make(r), std::invalid_argument);
    r.chance_deck = custom({card(CardAction::backward, 40)});
    CHECK_THROWS_AS(make(r), std::invalid_argument);
    auto g = make();
    auto order = g.deck(chance).order;
    CHECK_THROWS_AS(g.draw_card(a), std::logic_error);
    CHECK(g.deck(chance).order == order);
}
TEST_CASE("Bankruptcy returns held jail cards to their original deck", "[cards]") {
    SetupRules r;
    r.starting_cash = 10;
    r.chance_deck = custom({card(CardAction::release_card)});
    r.income_tax_mode = IncomeTaxMode::flat;
    r.income_flat = 500;
    auto g = make(r);
    chance_land(g, a);
    g.draw_card(a);
    g.roll_movement(b, DiceRoll{9,11});
    g.resolve_no_action_landing(b);
    g.roll_movement(a, DiceRoll{18,19}); // from 7 to 4, salary
    (void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    g.declare_bankruptcy(a, g.preview_bankruptcy(a));
    CHECK(g.player(a).jail_cards.empty());
    CHECK(g.deck(chance).order == std::vector<std::uint64_t>{1});
    CHECK(g.returned_jail_cards() == std::vector<JailReleaseCard>{{chance, 1}});
}
TEST_CASE("Direct jail card cancels doubles, grants no salary and counts a single move", "[cards]") {
    SetupRules r;
    r.community_chest_deck = custom({card(CardAction::jail)});
    auto g = make(r);
    g.roll_movement(a, DiceRoll{1,1});
    g.draw_card(a);
    CHECK(g.player(a).jailed);
    CHECK(g.player(a).location == at(10));
    CHECK(g.player(a).cash == 1500);
    CHECK(g.current_player() == b);
    CHECK(g.consecutive_doubles() == 0);
    CHECK(g.completed_moves() == 1);
}
TEST_CASE("Repair card counts physical houses, not development prerequisite units", "[cards]") {
    SetupRules r;
    r.require_complete_group = false;
    r.require_even_building = false;
    r.chance_deck = custom({card(CardAction::repairs, 25, 100)});
    auto g = make(r);
    g.roll_movement(a, DiceRoll{1,2});
    g.purchase_landing(a);
    g.roll_movement(b, DiceRoll{9,11});
    g.resolve_no_action_landing(b);
    for (int i = 0; i < 5; ++i) g.build(a, at(3), g.preview_build(a, at(3)));
    REQUIRE(g.property(at(3)).development_costs.size() == 5);
    auto cash = g.player(a).cash;
    g.roll_movement(a, DiceRoll{1,3});
    g.draw_card(a);
    CHECK(g.player(a).cash == cash - 100);
    CHECK(g.last_debt_settlement()->obligation.amount == 100);
}
TEST_CASE("Mortgaged destination suppresses card utility rent and does not roll dice", "[cards]") {
    SetupRules r;
    r.chance_deck = custom({card(CardAction::next_utility, 10)});
    auto g = make(r, false, true);
    g.roll_movement(b, DiceRoll{6,6});
    g.purchase_landing(b);
    g.mortgage(b, at(12));
    g.roll_movement(b, DiceRoll{3,5});
    g.resolve_no_action_landing(b);
    chance_land(g,a);
    g.draw_card(a);
    CHECK_THROWS_AS(g.resolve_owned_landing(a, DiceRoll{1,2}), std::logic_error);
    CHECK_FALSE(g.resolve_owned_landing(a));
    CHECK(g.rng_state() == 123);
    CHECK(g.player(a).cash == 1500);
}
TEST_CASE("Normal setup seed is exposed and can reproduce independently shuffled decks", "[cards]") {
    const std::vector<PlayerSetup> people{{"A", ControllerKind::human, {}}, {"B", ControllerKind::human, {}}};
    GameState g(make_us_board(), {}, people);
    GameState replay(make_us_board(), {}, people, g.initial_seed());
    CHECK(replay.deck(chance).order == g.deck(chance).order);
    CHECK(replay.deck(chest).order == g.deck(chest).order);
    CHECK(replay.rng_state() == g.rng_state());
}
TEST_CASE("Mortgage finances a card payment without drawing or paying twice", "[cards]") {
    SetupRules r;
    r.starting_cash = 210;
    r.chance_deck = custom({card(CardAction::pay_bank, 100)});
    auto g = make(r);
    g.roll_movement(a, DiceRoll{2,3});
    g.purchase_landing(a);
    g.roll_movement(b, DiceRoll{9,11});
    g.resolve_no_action_landing(b);
    g.roll_movement(a, DiceRoll{1,1});
    g.draw_card(a);
    REQUIRE(g.pending_debt());
    const auto id = g.pending_debt()->id;
    g.mortgage(a, at(5));
    g.pay_pending_debt(a);
    CHECK(g.player(a).cash == 10);
    REQUIRE(g.last_debt_settlement());
    CHECK(g.last_debt_settlement()->obligation.id == id);
    CHECK(g.current_player() == a);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.deck(chance).order == std::vector<std::uint64_t>{1});
    CHECK_THROWS_AS(g.pay_pending_debt(a), std::logic_error);
}
