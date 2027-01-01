#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a = static_cast<PlayerId>(1);
constexpr auto b = static_cast<PlayerId>(2);
constexpr auto c = static_cast<PlayerId>(3);
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }

GameState start(SetupRules r = {}, bool three = false) {
    r.dice_sides = 20;
    std::vector<PlayerSetup> p{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}};
    if (three) p.push_back({"C",ControllerKind::human,{}});
    GameState g(make_us_board(),r,std::move(p),42);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    if (three) g.roll_for_order(c,DiceRoll{2,3});
    return g;
}
SetupRules enabled() { SetupRules r; r.advanced_controls_enabled = true; return r; }
void parking_move(GameState& g) {
    const auto p = g.current_player().value();
    g.roll_movement(p,DiceRoll{9,11});
    g.resolve_no_action_landing(p);
}
void buy(GameState& g, PlayerId p, unsigned square) {
    const auto pos = (square + 40 - 3) % 40;
    g.advanced_relocate(p,at(pos));
    g.roll_movement(p,DiceRoll{1,2});
    g.purchase_landing(p,g.preview_purchase(p));
}
}

TEST_CASE("Advanced access is disabled by default, including at safe boundaries", "[advanced]") {
    auto g = start();
    CHECK_FALSE(g.advanced_controls_enabled());
    CHECK_THROWS(g.advanced_set_cash(a,5000));
    CHECK_THROWS(g.advanced_relocate(a,at(5)));
    CHECK_THROWS(g.advanced_set_controller(a,ControllerKind::random_ai));
    CHECK_THROWS(g.advanced_set_next_throw(a,DiceRoll{1,2}));
    CHECK_THROWS(g.advanced_set_player_settings(a,{}));
    CHECK_THROWS(g.advanced_eliminate(a,true));
    CHECK_THROWS(g.advanced_set_keep_going(true));
    CHECK_THROWS(g.advanced_set_diagnostic_log(true));
    CHECK_THROWS(g.advanced_set_stalemate(StalemateKind::property_and_cash,true));
    CHECK_THROWS(g.advanced_request_first_stalemate());
    CHECK(g.audit_history().empty());
    CHECK(g.player(a).cash == 1500);
}
TEST_CASE("Advanced edits are append-only, atomic and finite budget adjustment is explicit", "[advanced]") {
    auto r = enabled(); r.bank_budget = 3500;
    auto g = start(r);
    g.advanced_set_cash(b,2500);
    CHECK(g.player(b).cash == 2500);
    CHECK(g.bank().cash_reserve == 500);
    CHECK(g.rules().bank_budget == 4500);
    REQUIRE(g.audit_history().size() == 2);
    CHECK(g.audit_history()[0].field == "bank_budget");
    CHECK(g.audit_history()[1].affected_player == b);
    CHECK(g.audit_history()[1].before == "1500");
    CHECK(g.audit_history()[1].after == "2500");
    CHECK(g.audit_history()[1].sequence == 2);
    CHECK(g.audit_history()[1].completed_moves == 0);
    const auto old = g.audit_history();
    CHECK_THROWS(g.advanced_set_cash(b,-1));
    CHECK_THROWS(g.advanced_set_cash(b,std::numeric_limits<Money>::max()));
    g.advanced_set_cash(b,2500);
    CHECK(g.audit_history() == old);
    g.roll_movement(a,DiceRoll{1,2});
    CHECK_THROWS(g.advanced_set_cash(a,100));
    CHECK_THROWS(g.advanced_relocate(b,at(0)));
    CHECK_THROWS(g.advanced_eliminate(b,true));
    CHECK(g.audit_history() == old);
    g.purchase_landing(a);
    CHECK(g.player(a).cash == 1440);
    CHECK(g.audit_history() == old);
}
TEST_CASE("Settings edits record each changed field, controller and relocation do not move dice or award salary", "[advanced]") {
    auto g = start(enabled());
    const auto rng = g.rng_state();
    auto settings = g.player(a).advanced;
    settings.luck_direction = LuckDirection::lucky;
    settings.luck_probability = 50;
    settings.luck_activations_remaining = 10;
    settings.never_sell = true;
    settings.observant = 80;
    settings.cheat_probability = 5;
    settings.colour = 0x123456;
    settings.stupid = true;
    settings.unmortgage = false;
    g.advanced_set_player_settings(a,settings);
    CHECK(g.player(a).advanced == settings);
    REQUIRE(g.audit_history().size() == 9);
    g.advanced_set_controller(a,ControllerKind::predefined_ai,"test");
    g.advanced_set_controller(a,ControllerKind::human);
    g.advanced_relocate(a,at(10));
    CHECK_FALSE(g.player(a).jailed);
    CHECK(g.player(a).cash == 1500);
    CHECK(g.square_statistics(at(10)).arrivals == 0);
    CHECK(g.rng_state() == rng);
    const auto old = g.audit_history();
    settings.luck_probability = 101;
    CHECK_THROWS(g.advanced_set_player_settings(a,settings));
    CHECK_THROWS(g.advanced_set_controller(a,ControllerKind::human,"invalid"));
    CHECK_THROWS(g.advanced_relocate(a,at(100)));
    CHECK(g.audit_history() == old);
}
TEST_CASE("Queued dice are per-player, consumed exactly once and obey doubles and jail rules", "[advanced]") {
    auto g = start(enabled());
    CHECK_THROWS(g.advanced_set_next_throw(a,DiceRoll{21,1}));
    g.advanced_set_next_throw(b,DiceRoll{14,16});
    g.advanced_set_next_throw(a,DiceRoll{9,11});
    const auto rng = g.rng_state();
    CHECK_THROWS(g.roll_movement(a,DiceRoll{1,2}));
    CHECK(g.roll_movement(a).dice == DiceRoll{9,11});
    CHECK_FALSE(g.player(a).next_throw);
    g.resolve_no_action_landing(a);
    CHECK(g.roll_movement(b).outcome == MoveOutcome::sent_to_jail);
    CHECK(g.player(b).jailed);
    CHECK_FALSE(g.player(b).next_throw);
    CHECK(g.rng_state() == rng);
    g.advanced_set_next_throw(b,DiceRoll{1,1});
    parking_move(g);
    CHECK(g.roll_movement(b).dice == DiceRoll{1,1});
    CHECK_FALSE(g.player(b).jailed);
    CHECK_FALSE(g.pending_landing()->extra_roll);
}
TEST_CASE("Elimination returns deeds, inventory and mortgage, but does not count a move", "[advanced]") {
    auto r = enabled(); r.require_complete_group = false; r.bankruptcy_auctions_enabled = false;
    auto g = start(r,true);
    buy(g,a,3);
    buy(g,b,5);
    parking_move(g);
    g.build(a,at(3),g.preview_build(a,at(3)));
    // Cannot mortgage developed street; use second player's railroad.
    CHECK_THROWS(g.mortgage(a,at(3)));
    const auto moves = g.completed_moves();
    CHECK_THROWS(g.advanced_eliminate(a,false));
    g.advanced_eliminate(a,true);
    CHECK_FALSE(g.player(a).active);
    CHECK(g.player(a).cash == 0);
    CHECK_FALSE(g.property(at(3)).owner);
    CHECK(g.property(at(3)).development_costs.empty());
    CHECK(g.bank().houses_available == 32U);
    CHECK(g.square_statistics(at(3)).ownership_periods[0].ended_at_move == moves);
    CHECK(g.completed_moves() == moves);
    CHECK(g.current_player() == b);
    g.mortgage(b,at(5));
    g.advanced_eliminate(b,true);
    CHECK_FALSE(g.property(at(5)).mortgage_principal);
    CHECK(g.square_statistics(at(5)).lifetime.mortgage_principal_written_off == 100);
    CHECK(g.victory().winner == c);
    CHECK(g.phase() == TurnPhase::finished);
    g.advanced_set_keep_going(true);
    CHECK(g.current_player() == c);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    g.advanced_set_keep_going(false);
    CHECK(g.phase() == TurnPhase::finished);
}
TEST_CASE("Elimination auctions do not consume a move or discard the current player's turn", "[advanced]") {
    auto g = start(enabled(),true);
    buy(g,a,5);
    const auto moves = g.completed_moves();
    CHECK(g.current_player() == b);
    g.advanced_eliminate(a,true);
    REQUIRE(g.phase() == TurnPhase::awaiting_auction);
    while (g.auction()) g.pass_auction(g.auction()->next_bidder);
    CHECK(g.phase() == TurnPhase::awaiting_roll);
    CHECK(g.current_player() == b);
    CHECK(g.completed_moves() == moves);
    CHECK_FALSE(g.property(at(5)).owner);
}
TEST_CASE("First stalemate checks at 150 then 75 moves, with cancellation and independent opt-out", "[advanced]") {
    auto r = enabled(); r.first_stalemate_enabled = true;
    auto g = start(r);
    for (unsigned i=0;i<149;++i) parking_move(g);
    CHECK_FALSE(g.pending_stalemate());
    parking_move(g);
    REQUIRE(g.pending_stalemate());
    CHECK(g.pending_stalemate()->kind == StalemateKind::property_and_cash);
    CHECK(g.pending_stalemate()->warning_seconds == 10);
    CHECK_FALSE(g.pending_stalemate()->manual);
    const auto id = g.pending_stalemate()->id;
    const auto cash = g.player(a).cash;
    CHECK_THROWS(g.roll_movement(*g.current_player()));
    CHECK_THROWS(g.decide_stalemate(id+1,true));
    g.decide_stalemate(id,false);
    CHECK(g.player(a).cash == cash);
    CHECK_THROWS(g.decide_stalemate(id,true));
    for (unsigned i=0;i<74;++i) parking_move(g);
    CHECK_FALSE(g.pending_stalemate());
    parking_move(g);
    REQUIRE(g.pending_stalemate());
    g.decide_stalemate(g.pending_stalemate()->id,true);
    CHECK(g.player(a).cash < cash);
    g.advanced_set_stalemate(StalemateKind::property_and_cash,false);
    CHECK(g.stalemate_counters().first_moves == 0);
    for (unsigned i=0;i<150;++i) parking_move(g);
    CHECK_FALSE(g.pending_stalemate());
    g.advanced_set_stalemate(StalemateKind::property_and_cash,true);
    CHECK(g.stalemate_counters().first_moves == 0);
    CHECK_FALSE(g.stalemate_counters().first_initial_check_done);
}
TEST_CASE("Manual first intervention bypasses timing and complete-group check, cleans all invalid development", "[advanced]") {
    auto r = enabled(); r.bank_budget = 6000;
    auto g = start(r);
    buy(g,a,37);
    parking_move(g);
    buy(g,a,39);
    parking_move(g);
    g.build(a,at(37),g.preview_build(a,at(37)));
    g.build(a,at(39),g.preview_build(a,at(39)));
    const auto before = g.player(a).cash;
    const auto other = g.player(b).cash;
    const auto rng = g.rng_state();
    const auto copy = g;
    g.advanced_request_first_stalemate();
    REQUIRE(g.pending_stalemate()->manual);
    g.decide_stalemate(g.pending_stalemate()->id,true);
    CHECK(g.player(a).cash == before - (before*90/100) + 200);
    CHECK(g.player(b).cash == other - other*90/100);
    CHECK(g.bank().houses_available == 32U);
    CHECK(g.property(at(37)).development_costs.empty());
    CHECK(g.property(at(39)).development_costs.empty());
    CHECK(g.property(at(37)).owner.has_value() != g.property(at(39)).owner.has_value());
    CHECK(g.player(a).cash + g.player(b).cash + *g.bank().cash_reserve == *g.rules().bank_budget);
    CHECK(g.rng_state() == rng);
    auto replay = copy;
    replay.advanced_request_first_stalemate();
    replay.decide_stalemate(replay.pending_stalemate()->id,true);
    CHECK(replay.audit_history() == g.audit_history());
}
TEST_CASE("Automatic interventions work with advanced mode locked and never unlock it", "[advanced]") {
    SetupRules r; r.first_stalemate_enabled = true;
    auto g = start(r);
    for (unsigned i=0;i<150;++i) parking_move(g);
    REQUIRE(g.pending_stalemate());
    g.decide_stalemate(g.pending_stalemate()->id,true);
    CHECK_FALSE(g.advanced_controls_enabled());
    CHECK_THROWS(g.advanced_set_cash(a,123));
    CHECK(g.audit_history().front().kind == AuditKind::automatic_intervention);
}
TEST_CASE("Second intervention resets cash and returns improvements without resale while preserving mortgages", "[advanced]") {
    auto r = enabled(); r.second_stalemate_enabled = true; r.starting_cash = 20000;
    r.require_complete_group = false;
    auto g = start(r);
    buy(g,a,3);
    buy(g,b,5);
    g.build(a,at(3),g.preview_build(a,at(3)));
    g.advanced_relocate(a,at(0));
    parking_move(g);
    g.mortgage(b,at(5));
    g.advanced_relocate(b,at(0));
    while (g.completed_moves()<10000) parking_move(g);
    REQUIRE(g.pending_stalemate());
    CHECK(g.pending_stalemate()->kind == StalemateKind::cash_and_buildings);
    g.decide_stalemate(g.pending_stalemate()->id,true);
    CHECK(g.player(a).cash == 200);
    CHECK(g.player(b).cash == 200);
    CHECK(g.property(at(3)).owner == a);
    CHECK(g.property(at(5)).owner == b);
    CHECK(g.property(at(5)).mortgage_principal == 100);
    CHECK(g.bank().houses_available == 32U);
    CHECK(g.square_statistics(at(3)).lifetime.building_resale == 0);
    CHECK(g.square_statistics(at(3)).lifetime.forced_basis_removed == 50);
    CHECK(g.stalemate_counters().second_moves == 0);
}
TEST_CASE("Coincident checks evaluate second after first, and unqualified second resets its counter", "[advanced]") {
    auto r = enabled(); r.second_stalemate_enabled = true; r.go_salary = 1;
    auto g = start(r);
    while(g.completed_moves()<9850) parking_move(g);
    g.advanced_set_stalemate(StalemateKind::property_and_cash,true);
    while(g.completed_moves()<9999) parking_move(g);
    g.advanced_set_cash(a,50); g.advanced_set_cash(b,50);
    parking_move(g);
    REQUIRE(g.pending_stalemate());
    CHECK(g.pending_stalemate()->kind == StalemateKind::property_and_cash);
    CHECK(g.stalemate_counters().second_due);
    g.decide_stalemate(g.pending_stalemate()->id,true);
    CHECK_FALSE(g.pending_stalemate());
    CHECK_FALSE(g.stalemate_counters().second_due);
    CHECK(g.stalemate_counters().second_moves == 0);
}
TEST_CASE("Optional diagnostic file failure is nonfatal and cannot clear embedded audit", "[advanced]") {
    auto g = start(enabled());
    g.advanced_set_diagnostic_log(true);
    g.advanced_set_cash(a,37);
    g.advanced_set_diagnostic_log(false);
    const auto path = std::filesystem::temp_directory_path() / "property-game-checkpoint-210-test.log";
    std::filesystem::remove(path);
    const auto failure = g.append_diagnostics(path / "missing.log",0);
    CHECK(failure.error.has_value());
    CHECK(failure.next_cursor == 0);
    const auto ok = g.append_diagnostics(path,0);
    CHECK_FALSE(ok.error);
    CHECK(ok.next_cursor == g.diagnostic_events().size());
    CHECK(std::filesystem::exists(path));
    std::filesystem::remove(path);
    CHECK(g.audit_history().size() == 3);
    CHECK(g.audit_history()[1].after == "37");
}

TEST_CASE("Only a non-brown complete street group suppresses first automatic intervention", "[advanced]") {
    auto r = enabled(); r.first_stalemate_enabled = true;
    auto dark = start(r);
    buy(dark,a,37);
    parking_move(dark);
    buy(dark,a,39);
    parking_move(dark);
    dark.advanced_relocate(a,at(0));
    dark.advanced_relocate(b,at(0));
    while(dark.completed_moves()<150) parking_move(dark);
    CHECK_FALSE(dark.pending_stalemate());
    CHECK(dark.stalemate_counters().first_initial_check_done);
    auto brown = start(r);
    buy(brown,a,1);
    parking_move(brown);
    buy(brown,a,3);
    parking_move(brown);
    brown.advanced_relocate(a,at(0));
    brown.advanced_relocate(b,at(0));
    while(brown.completed_moves()<150) parking_move(brown);
    REQUIRE(brown.pending_stalemate());
    CHECK(brown.pending_stalemate()->kind == StalemateKind::property_and_cash);
}
TEST_CASE("Stalemate waits for mandatory rent resolution and preserves original dice", "[advanced]") {
    auto r = enabled(); r.first_stalemate_enabled = true; r.continue_with_sole_survivor = true;
    auto g = start(r);
    buy(g,a,3);
    // B parks, then both players repeatedly land on neutral spaces.
    parking_move(g);
    g.advanced_relocate(a,at(0));
    while(g.completed_moves()<149) parking_move(g);
    REQUIRE(g.current_player() == b);
    g.advanced_relocate(b,at(0));
    g.advanced_set_cash(b,0);
    g.roll_movement(b,DiceRoll{1,2});
    REQUIRE(g.resolve_owned_landing(b));
    REQUIRE(g.pending_debt());
    CHECK(g.phase() == TurnPhase::awaiting_debt);
    CHECK_FALSE(g.pending_stalemate());
    CHECK(g.completed_moves() == 149);
    CHECK_THROWS(g.advanced_request_first_stalemate());
    g.declare_bankruptcy(b,g.preview_bankruptcy(b));
    CHECK(g.phase() == TurnPhase::awaiting_stalemate_confirmation);
    REQUIRE(g.pending_stalemate()); // only after the debt finishes
    CHECK(g.completed_moves() == 150);
}
TEST_CASE("Second unqualified check resets its independent schedule", "[advanced]") {
    auto r = enabled(); r.second_stalemate_enabled = true;
    r.go_salary = 200;
    r.bank_budget = 3000; // no reserve, no passing salary can overflow
    auto g = start(r);
    while(g.completed_moves()<10000) parking_move(g);
    CHECK_FALSE(g.pending_stalemate());
    CHECK(g.stalemate_counters().second_moves == 0);
    CHECK(g.player(a).cash == 1500);
    CHECK(g.player(b).cash == 1500);
}

TEST_CASE("Forced three doubles still send player directly to jail", "[advanced]") {
    auto g = start(enabled());
    for (unsigned i=0;i<2;++i) {
        g.advanced_set_next_throw(a,DiceRoll{10,10});
        CHECK(g.roll_movement(a).outcome == MoveOutcome::landed);
        g.resolve_no_action_landing(a);
        CHECK(g.current_player() == a);
    }
    g.advanced_set_next_throw(a,DiceRoll{10,10});
    CHECK(g.roll_movement(a).outcome == MoveOutcome::sent_to_jail);
    CHECK(g.player(a).jailed);
    CHECK(g.player(a).location == at(10));
    CHECK(g.current_player() == b);
    CHECK(g.consecutive_doubles() == 0);
    CHECK(g.square_statistics(at(20)).arrivals == 1);
}
TEST_CASE("Supplementary utility dice do not consume another player's queued movement throw", "[advanced]") {
    auto r = enabled(); r.utility_roll_mode = UtilityRollMode::fresh;
    auto g = start(r);
    buy(g,a,12);
    g.advanced_set_next_throw(a,DiceRoll{9,11});
    g.roll_movement(b,DiceRoll{5,7});
    const auto rng = g.rng_state();
    DiceGenerator ref(rng);
    const auto expected = ref.roll(20);
    const auto debt = g.resolve_owned_landing(b);
    REQUIRE(debt);
    CHECK(debt->amount == static_cast<Money>(expected.total()) * 4);
    CHECK(g.rng_state() == ref.state());
    CHECK(g.player(a).next_throw == DiceRoll{9,11});
}
TEST_CASE("Elimination returns held release cards to their originating decks", "[advanced]") {
    auto r = enabled();
    r.chance_deck = {CardEdition::custom,ShuffleMode::cycle,
                     {{1,"Test release pass",CardAction::release_card,0,0,{}}}};
    auto g = start(r);
    g.roll_movement(a,DiceRoll{3,4});
    g.draw_card(a);
    REQUIRE(g.player(a).jail_cards.size() == 1);
    CHECK(g.deck(DeckKind::chance).order.empty());
    g.advanced_eliminate(a,true);
    CHECK(g.player(a).jail_cards.empty());
    CHECK(g.deck(DeckKind::chance).order == std::vector<std::uint64_t>{1});
    CHECK(g.returned_jail_cards() == std::vector<JailReleaseCard>{{DeckKind::chance,1}});
}

TEST_CASE("Authorized initial overrides preserve bank totals, order and save state", "[advanced][save]") {
    SetupRules rules;rules.advanced_controls_enabled=true;rules.bank_budget=3500;
    GameState g(make_us_board(),rules,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},42);
    g.advanced_set_cash(a,1000);
    g.advanced_set_cash(b,2200);
    CHECK(g.bank().cash_reserve==300);
    CHECK(g.rules().bank_budget==3500);
    g.advanced_relocate(a,at(5));
    g.advanced_set_luck(a,-45);
    g.advanced_set_next_throw(a,DiceRoll{2,3});
    auto policy=g.player(b).advanced;policy.never_sell=true;
    g.advanced_set_player_settings(b,policy);
    const auto saved=serialize_game(g);
    CHECK(serialize_game(deserialize_game(saved))==saved);
    CHECK_THROWS(g.advanced_set_cash(a,2000));
    CHECK(serialize_game(g)==saved);
    g.roll_for_order(a,DiceRoll{6,6});
    CHECK_THROWS(g.advanced_set_luck(b,50));
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
    g.roll_for_order(b,DiceRoll{1,2});
    CHECK(g.current_player()==a);
    CHECK(g.player(a).next_throw==DiceRoll{2,3});
    CHECK(g.player(a).location==at(5));
    CHECK(signed_luck(g.player(a).advanced)==-45);
    CHECK(g.player(b).advanced.never_sell);
}

TEST_CASE("Optional diagnostic capture is bounded without losing any audit records","[advanced][save]") {
    auto g=start(enabled());
    g.advanced_set_diagnostic_log(true);
    for(std::size_t i=0;i<diagnostic_capture_limit+10;++i)
        g.advanced_set_cash(a,(i%2==0)?100:101);
    REQUIRE(g.diagnostic_events().size()==diagnostic_capture_limit);
    CHECK(g.diagnostic_events().back().message==diagnostic_limit_notice);
    CHECK(g.audit_history().size()==diagnostic_capture_limit+11);
    const auto bytes=serialize_game(g);
    const auto restored=deserialize_game(bytes);
    CHECK(serialize_game(restored)==bytes);
    CHECK(restored.audit_history()==g.audit_history());
}
