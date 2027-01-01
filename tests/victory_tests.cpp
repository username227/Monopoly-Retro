#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto c=static_cast<PlayerId>(3);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
std::vector<PlayerSetup> seats(bool three=true) {
    std::vector<PlayerSetup> result{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}};
    if(three) result.push_back({"C",ControllerKind::human,{}});
    return result;
}
GameState fresh(SetupRules r,bool three=true,std::uint64_t seed=123) {
    r.dice_sides=20;
    return GameState(make_us_board(),r,seats(three),seed);
}
void order(GameState& g) {
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    if(g.players().size()==3U) g.roll_for_order(c,DiceRoll{2,3});
}
void park(GameState& g,PlayerId p) {
    g.roll_movement(p,DiceRoll{9,11});
    g.resolve_no_action_landing(p);
}
GameState copy(const GameState& g) {
    const auto bytes=serialize_game(g);
    auto restored=deserialize_game(bytes);
    CHECK(serialize_game(restored)==bytes);
    return restored;
}
}
TEST_CASE("Starting deeds are equal unique reproducible and isolated from all live RNG streams","[victory][setup]") {
    SetupRules r; r.starting_deeds_per_player=3; r.bank_budget=5000;
    r.first_circuit_required=true;
    auto g=fresh(r);
    auto another=fresh(r);
    SetupRules ordinary=r; ordinary.starting_deeds_per_player=0;
    auto baseline=fresh(ordinary);
    CHECK(g.rng_state()==baseline.rng_state());
    CHECK(g.intervention_rng_state()==baseline.intervention_rng_state());
    CHECK(g.deck(DeckKind::chance).order==baseline.deck(DeckKind::chance).order);
    CHECK(g.deck(DeckKind::community_chest).order==baseline.deck(DeckKind::community_chest).order);
    CHECK(serialize_game(g)==serialize_game(another));
    std::size_t deeds=0;
    for(const auto& p:g.players()) {
        CHECK(p.cash==1500);
        CHECK(p.completed_circuits==0U);
        CHECK(g.wealth(p.id).deeds==3U);
    }
    for(const auto& s:g.board().spaces()) if(s.deed && g.property(s.id).owner) {
        ++deeds;
        const auto& stats=g.square_statistics(s.id);
        REQUIRE(stats.ownership_periods.size()==1U);
        CHECK(stats.lifetime.acquisition_cash==0);
        CHECK(stats.arrivals==0);
    }
    CHECK(deeds==9U);
    CHECK(g.bank().cash_reserve==500);
    CHECK(g.completed_moves()==0U);
    auto restored=copy(g);
    order(restored);
    CHECK(restored.current_player()==a);
    CHECK(restored.rules().first_circuit_required);
}

TEST_CASE("Paid starting allocation charges actual face values and conserves the finite bank","[victory][setup]") {
    SetupRules r; r.starting_deeds_per_player=2; r.starting_deeds_paid=true;
    r.starting_cash=750; r.bank_budget=2250;
    CHECK_NOTHROW(validate_new_game_rules(make_us_board(),r,3));
    auto g=fresh(r);
    Money total=0;
    for(const auto& p:g.players()) {
        Money paid=0;
        for(const auto& s:g.board().spaces()) if(s.deed && g.property(s.id).owner==p.id) {
            paid=checked_add(paid,s.deed->price);
            CHECK(g.square_statistics(s.id).lifetime.acquisition_cash==s.deed->price);
        }
        CHECK(p.cash==750-paid);
        CHECK(g.wealth(p.id).deeds==2U);
        CHECK(g.book_net_worth(p.id)==750);
        total=checked_add(total,paid);
    }
    CHECK(g.bank().cash_reserve==total);
    (void)copy(g);
    r.starting_cash=749;
    CHECK_THROWS_AS(validate_new_game_rules(make_us_board(),r,3),std::invalid_argument);
    CHECK_THROWS_AS(fresh(r),std::invalid_argument);
    r.starting_deeds_paid=false; r.starting_cash=0; r.starting_deeds_per_player=10;
    CHECK_THROWS_AS(fresh(r),std::invalid_argument);
}

TEST_CASE("Short and timed setup helpers configure independent editable rules","[victory][setup]") {
    auto short_rules=short_game_rules();
    CHECK(short_rules.starting_deeds_per_player==3U);
    CHECK_FALSE(short_rules.starting_deeds_paid);
    CHECK(short_rules.houses_before_hotel==3U);
    CHECK(short_rules.jail_attempt_limit==1U);
    CHECK(short_rules.income_tax_mode==IncomeTaxMode::flat);
    CHECK(short_rules.victory_mode==VictoryMode::first_bankruptcy);
    auto g=fresh(short_rules);
    CHECK(g.wealth(a).deeds==3U);
    auto timed=timed_game_rules(60000);
    CHECK(timed.starting_deeds_per_player==2U);
    CHECK(timed.starting_deeds_paid);
    CHECK(timed.victory_mode==VictoryMode::timed);
    CHECK(timed.time_limit_ms==60000U);
    CHECK(timed.houses_before_hotel==4U);
    CHECK_THROWS_AS(timed_game_rules(0),std::invalid_argument);
    timed.continue_with_sole_survivor=true;
    CHECK_THROWS_AS(fresh(timed),std::invalid_argument);
    timed.continue_with_sole_survivor=false; timed.time_limit_ms=0;
    CHECK_THROWS_AS(fresh(timed),std::invalid_argument);
    short_rules.time_limit_ms=1;
    CHECK_THROWS_AS(fresh(short_rules),std::invalid_argument);
}

TEST_CASE("Timed game excludes setup and paused time and records a shared victory across a save","[victory][timer]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1000;
    auto g=fresh(r);
    g.advance_clock(700);
    CHECK(g.timer().elapsed_ms==0);
    order(g);
    g.advance_clock(400);
    g.set_timer_paused(true);
    auto restored=copy(g);
    CHECK(restored.timer().paused);
    restored.advance_clock(std::numeric_limits<std::uint64_t>::max());
    CHECK(restored.timer().elapsed_ms==400);
    restored.set_timer_paused(false);
    restored.advance_clock(599);
    CHECK(restored.phase()==TurnPhase::awaiting_roll);
    restored.advance_clock(1);
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.victory().kind==VictoryKind::shared);
    CHECK(restored.victory().reason==VictoryReason::time_limit);
    CHECK((restored.victory().shared_winners==std::vector<PlayerId>{a,b,c}));
    CHECK_FALSE(restored.victory().winner);
    CHECK(restored.completed_moves()==0U);
    const auto before=serialize_game(restored);
    restored.advance_clock(10000);
    CHECK(serialize_game(restored)==before);
    (void)copy(restored);
}

TEST_CASE("Timer expiry waits for tax settlement and ranks survivors only at a safe boundary","[victory][timer]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1000;
    r.income_tax_mode=IncomeTaxMode::flat;
    auto g=fresh(r); order(g);
    g.roll_movement(a,DiceRoll{1,3});
    g.advance_clock(2000);
    CHECK(g.timer().elapsed_ms==1000);
    CHECK(g.phase()==TurnPhase::awaiting_landing);
    CHECK(g.victory().kind==VictoryKind::none);
    auto restored=copy(g);
    CHECK(restored.resolve_tax_landing(a).amount==200);
    CHECK(restored.player(a).cash==1300);
    CHECK(restored.completed_moves()==1U);
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK((restored.victory().shared_winners==std::vector<PlayerId>{b,c}));
    (void)copy(restored);
}

TEST_CASE("Timer expiry during a trade waits for acceptance or rejection","[victory][timer][trade]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1;
    auto g=fresh(r,false); order(g);
    TradeTerms terms{}; terms.proposer=a; terms.recipient=b; terms.offered.cash=100;
    const auto preview=g.preview_trade(terms);
    g.propose_trade(terms,preview);
    g.advance_clock(1);
    CHECK(g.phase()==TurnPhase::awaiting_trade);
    auto restored=copy(g);
    SECTION("Accept") {
        restored.accept_trade(b,restored.pending_trade()->id,preview);
        CHECK(restored.victory().winner==b);
        CHECK(restored.player(b).cash==1600);
    }
    SECTION("Reject") {
        restored.reject_trade(b,restored.pending_trade()->id);
        CHECK(restored.victory().kind==VictoryKind::shared);
    }
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.completed_moves()==0);
    (void)copy(restored);
}

TEST_CASE("First bankruptcy completes estate auctions before calculating the winner","[victory][bankruptcy]") {
    SetupRules r; r.starting_cash=100; r.victory_mode=VictoryMode::first_bankruptcy;
    auto g=fresh(r); order(g);
    g.roll_movement(a,DiceRoll{1,2});
    g.purchase_landing(a,g.preview_purchase(a));
    park(g,b); park(g,c);
    g.roll_movement(a,DiceRoll{17,18}); // tax at 38, cannot fund even with mortgage
    (void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    g.declare_bankruptcy(a,g.preview_bankruptcy(a));
    REQUIRE(g.auction());
    CHECK(g.victory().kind==VictoryKind::none);
    CHECK_FALSE(g.player(a).active);
    auto restored=copy(g);
    restored.bid(b,1);
    restored.pass_auction(c);
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.victory().winner==b);
    CHECK(restored.victory().reason==VictoryReason::first_bankruptcy);
    CHECK(restored.book_net_worth(b)==159);
    CHECK(restored.property(at(3)).owner==b);
    (void)copy(restored);
}

TEST_CASE("Timed victory may finish early with a sole survivor and cannot enable solo continuation","[victory][timer]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1000;
    r.advanced_controls_enabled=true;
    auto g=fresh(r,false); order(g);
    CHECK_THROWS_AS(g.advanced_set_keep_going(true),std::logic_error);
    g.resign(a,true);
    CHECK_FALSE(g.can_continue_solo());
    CHECK_THROWS_AS(g.continue_solo(),std::logic_error);
    CHECK(g.phase()==TurnPhase::finished);
    CHECK(g.victory().winner==b);
    CHECK(g.victory().reason==VictoryReason::last_survivor);
    (void)copy(g);
}

TEST_CASE("Timer expiry waits for a scarce building auction", "[victory][timer][auction]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1;
    r.require_complete_group=false; r.house_limit=1;
    auto g=fresh(r,false); order(g);
    g.roll_movement(a,DiceRoll{1,2});
    g.purchase_landing(a,g.preview_purchase(a));
    g.roll_movement(b,DiceRoll{2,4});
    g.purchase_landing(b,g.preview_purchase(b));
    g.start_building_auction(a,{{a,at(3)},{b,at(6)}});
    g.advance_clock(1);
    CHECK(g.phase()==TurnPhase::awaiting_building_auction);
    auto restored=copy(g);
    restored.bid_building(a,50,restored.preview_building_bid(a,50));
    restored.pass_building(b);
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.victory().kind==VictoryKind::shared);
    CHECK(restored.book_net_worth(a)==1500);
    (void)copy(restored);
}

TEST_CASE("Timer expiry waits for an anti-stalemate decision", "[victory][timer][advanced]") {
    SetupRules r; r.victory_mode=VictoryMode::timed; r.time_limit_ms=1;
    r.advanced_controls_enabled=true;
    auto g=fresh(r,false); order(g);
    g.advanced_request_first_stalemate();
    g.advance_clock(1);
    REQUIRE(g.pending_stalemate());
    auto restored=copy(g);
    restored.decide_stalemate(restored.pending_stalemate()->id,false);
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.victory().kind==VictoryKind::shared);
    CHECK(restored.victory().reason==VictoryReason::time_limit);
    (void)copy(restored);
}

TEST_CASE("Ordinary winner can continue alone without changing the competitive result","[victory][solo][save]") {
    SetupRules r;
    r.free_parking_fixed_reward=5000;
    auto g=fresh(r,false);
    g.enable_transaction_windows();
    order(g);
    g.resign(a,true);
    REQUIRE(g.competitive_result());
    CHECK(g.phase()==TurnPhase::finished);
    CHECK(g.can_continue_solo());
    CHECK_FALSE(g.solo_playing());
    CHECK_FALSE(g.rules().advanced_controls_enabled);
    const auto frozen=g.competitive_result()->seats[1];
    auto restored=copy(g);
    restored.continue_solo();
    CHECK(restored.solo_playing());
    CHECK(restored.current_player()==b);
    park(restored,b);
    CHECK(restored.current_player()==b);
    CHECK(restored.player(b).cash==frozen.cash+5000);
    CHECK(restored.competitive_result()->seats[1].cash==frozen.cash);
    CHECK(restored.competitive_result()->seats[1].net_worth==frozen.net_worth);
    CHECK(restored.competitive_result()->completed_moves==0);
    CHECK_FALSE(restored.player(a).active);
    if(restored.phase()==TurnPhase::between_turns) restored.continue_turn(b);
    restored.substitute_controller(b,ControllerKind::random_ai,AiDifficulty::hard);
    CHECK(restored.competitive_result()->seats[1].controller==ControllerKind::human);
    restored=copy(restored);
    restored.substitute_controller(b,ControllerKind::human,AiDifficulty::normal);
    restored.end_solo();
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK_FALSE(restored.solo_playing());
    CHECK(restored.victory().winner==b);
    CHECK(restored.competitive_result()->seats[1].cash==frozen.cash);
    (void)copy(restored);
}

TEST_CASE("Solo elimination cannot erase the original competitive winner","[victory][solo][save]") {
    auto g=fresh({},false);
    order(g);
    g.resign(a,true);
    g.continue_solo();
    g.resign(b,true);
    CHECK(g.victory().kind==VictoryKind::draw);
    CHECK(g.phase()==TurnPhase::finished);
    CHECK_FALSE(g.can_continue_solo());
    CHECK(g.competitive_result()->outcome.winner==b);
    CHECK(g.competitive_result()->seats[1].active);
    (void)copy(g);
}

TEST_CASE("Solo play retains the normal property economy and exceeds ten thousand moves","[victory][solo]") {
    SetupRules r; r.free_parking_fixed_reward=5000;
    auto g=fresh(r,false);order(g);g.resign(a,true);g.continue_solo();
    g.roll_movement(b,DiceRoll{1,2});g.purchase_landing(b,g.preview_purchase(b));
    g.mortgage(b,at(3));g.redeem(b,at(3));
    g.roll_movement(b,DiceRoll{18,20});g.purchase_landing(b,g.preview_purchase(b));
    g.build(b,at(3),g.preview_build(b,at(3)));
    g.sell(b,at(3),g.preview_sell(b,at(3)));
    CHECK(g.property(at(1)).owner==b);
    CHECK(g.property(at(3)).owner==b);
    g.roll_movement(b,DiceRoll{9,10});g.resolve_no_action_landing(b);
    const auto cash=g.player(b).cash;
    for(unsigned i=0;i<5001;++i) {
        park(g,b); // parking to GO
        park(g,b); // GO to parking
    }
    CHECK(g.completed_moves()>10000U);
    CHECK(g.player(b).cash>=cash+25005000);
    CHECK(g.current_player()==b);
    CHECK(g.solo_playing());
    CHECK(g.competitive_result()->seats[1].cash==1500);
    CHECK(g.competitive_result()->completed_moves==0U);
    (void)copy(g);
}
