#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
SetupRules rules() {
    SetupRules r;
    r.speed_die_enabled=true;
    r.auctions_enabled=false;
    r.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test forward to start",CardAction::forward,0,0,at(0),true}}};
    return r;
}
GameState fresh(SetupRules r=rules(),std::uint64_t seed=321) {
    return GameState(make_us_board(),r,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},seed);
}
void order(GameState& g) {
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
}
GameState active(SetupRules r=rules()) {
    auto g=fresh(r);order(g);
    CHECK_FALSE(g.speed_die_active(a));
    CHECK_THROWS(g.roll_movement(a,DiceRoll{1,1},SpeedFace::bus));
    const auto before=g.speed_rng_state();
    CHECK_FALSE(g.roll_movement(a,DiceRoll{1,1}).speed_face);
    CHECK(g.speed_rng_state()==before);
    (void)g.draw_card(a);
    REQUIRE(g.pending_landing());
    REQUIRE(g.pending_landing()->space==at(0));
    g.resolve_no_action_landing(a);
    REQUIRE(g.current_player()==a);
    REQUIRE(g.speed_die_active(a));
    REQUIRE_FALSE(g.speed_die_active(b));
    return g;
}
GameState copy(const GameState& g) {
    auto bytes=serialize_game(g);
    auto other=deserialize_game(bytes);
    CHECK(serialize_game(other)==bytes);
    return other;
}
}

TEST_CASE("Speed die setup cash is optional checked and conserved","[speed]") {
    auto r=rules();r.bank_budget=6000;
    auto g=fresh(r);
    CHECK(g.player(a).cash==2500);
    CHECK(g.bank().cash_reserve==1000);
    CHECK(initial_funding(r,2).distributed_cash==5000);
    (void)copy(g);
    r.speed_die_extra_cash=200;
    CHECK(fresh(r).player(b).cash==1700);
    r.speed_die_enabled=false;
    CHECK(fresh(r).player(a).cash==1500);
    r.dice_sides=20;
    CHECK_NOTHROW(fresh(r));
    r.speed_die_enabled=true;
    CHECK_THROWS_AS(fresh(r),std::invalid_argument);
    r.dice_sides=6;r.speed_die_extra_cash=-1;
    CHECK_THROWS_AS(fresh(r),std::invalid_argument);
    r.speed_die_extra_cash=1000;r.bank_budget=4999;
    CHECK_THROWS_AS(fresh(r),std::invalid_argument);
    r.bank_budget.reset();r.starting_cash=std::numeric_limits<Money>::max();
    CHECK_THROWS_AS(fresh(r),std::overflow_error);
}

TEST_CASE("Bus options are validated and reproducible across saves","[speed][save]") {
    auto g=active();
    auto result=g.roll_movement(a,DiceRoll{2,3},SpeedFace::bus);
    CHECK(result.outcome==MoveOutcome::speed_choice);
    CHECK(g.phase()==TurnPhase::awaiting_speed_choice);
    CHECK((g.speed_destinations()==std::vector<SpaceId>{at(2),at(3),at(5)}));
    auto restored=copy(g);
    CHECK_THROWS(restored.choose_speed_destination(b,at(3)));
    CHECK_THROWS(restored.choose_speed_destination(a,at(6)));
    CHECK(serialize_game(restored)==serialize_game(g));
    result=restored.choose_speed_destination(a,at(5));
    CHECK(result.position==at(5));
    CHECK(result.speed_face==SpeedFace::bus);
    restored.purchase_landing(a,restored.preview_purchase(a));
    CHECK(restored.current_player()==b);
    CHECK_FALSE(restored.speed_roll());
    (void)copy(restored);
}

TEST_CASE("Numeric speed faces affect movement and only regular dice determine doubles","[speed]") {
    auto g=active();
    const auto result=g.roll_movement(a,DiceRoll{2,2},SpeedFace::three);
    CHECK(result.position==at(7));
    CHECK(g.pending_landing()->extra_roll);
    CHECK(g.consecutive_doubles()==2);
    (void)copy(g);
    // A triple takes precedence over an otherwise third consecutive double.
    auto r=rules();
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test bank receipt",CardAction::collect_bank,1,0,{}}}};
    g=active(r);
    g.roll_movement(a,DiceRoll{2,2},SpeedFace::three);
    (void)g.draw_card(a);
    CHECK(g.consecutive_doubles()==2);
    CHECK(g.roll_movement(a,DiceRoll{3,3},SpeedFace::three).outcome==MoveOutcome::speed_choice);
    CHECK(g.speed_destinations().size()==40U);
    auto restored=copy(g);
    CHECK(restored.choose_speed_destination(a,at(20)).position==at(20));
    restored.resolve_no_action_landing(a);
    CHECK(restored.current_player()==b);
    CHECK(restored.consecutive_doubles()==0);
    CHECK_FALSE(restored.speed_roll());
}

TEST_CASE("Express landing is resolved before its bonus movement and counts as one roll","[speed][save]") {
    auto g=active();
    const auto moves=g.completed_moves();
    CHECK(g.roll_movement(a,DiceRoll{1,2},SpeedFace::express).position==at(3));
    REQUIRE(g.speed_roll()->express_pending);
    auto restored=copy(g);
    restored.purchase_landing(a,restored.preview_purchase(a));
    CHECK(restored.player(a).location==at(5));
    CHECK(restored.phase()==TurnPhase::awaiting_landing);
    CHECK(restored.completed_moves()==moves);
    CHECK_FALSE(restored.speed_roll()->express_pending);
    auto second=copy(restored);
    second.purchase_landing(a,second.preview_purchase(a));
    CHECK(second.property(at(3)).owner==a);
    CHECK(second.property(at(5)).owner==a);
    CHECK(second.completed_moves()==moves+1U);
    CHECK(second.current_player()==b);
    CHECK_FALSE(second.speed_roll());
    (void)copy(second);
}

TEST_CASE("Numeric speed rent uses three dice but jail rolls never use the special die","[speed][rent]") {
    auto g=active();
    g.roll_movement(a,DiceRoll{2,3},SpeedFace::bus);
    g.choose_speed_destination(a,at(5));
    g.decline_landing(a);
    g.roll_movement(b,DiceRoll{6,6});
    g.purchase_landing(b,g.preview_purchase(b));
    g.roll_movement(b,DiceRoll{3,5});
    g.resolve_no_action_landing(b);
    const auto move=g.roll_movement(a,DiceRoll{1,3},SpeedFace::three);
    CHECK(move.position==at(12));
    auto rent=g.resolve_owned_landing(a);
    REQUIRE(rent);
    CHECK(rent->amount==28);
    CHECK(g.current_player()==b);

    auto j=active();
    j.roll_movement(a,DiceRoll{2,2},SpeedFace::two);
    CHECK(j.choose_speed_destination(a,at(30)).outcome==MoveOutcome::sent_to_jail);
    CHECK_FALSE(j.speed_roll());
    j.roll_movement(b,DiceRoll{1,2});
    j.decline_landing(b);
    CHECK_THROWS(j.roll_movement(a,DiceRoll{1,1},SpeedFace::one));
    const auto rng=j.speed_rng_state();
    CHECK_FALSE(j.roll_movement(a,DiceRoll{1,1}).speed_face);
    CHECK(j.speed_rng_state()==rng);
    CHECK_FALSE(j.pending_landing()->extra_roll);
}

TEST_CASE("Random active third die is replayable and independent of ordinary dice","[speed][rng]") {
    auto g=active();
    auto restored=copy(g);
    auto baseline=g.rng_state();
    const auto result=g.roll_movement(a,DiceRoll{1,2});
    CHECK(result.speed_face.has_value());
    CHECK(g.rng_state()==baseline);
    CHECK(g.speed_rng_state()!=restored.speed_rng_state());
    const auto again=restored.roll_movement(a,DiceRoll{1,2});
    CHECK(result.speed_face==again.speed_face);
    CHECK(serialize_game(restored)==serialize_game(g));
}

TEST_CASE("Express fall-back targets opposing rent after all deeds are owned","[speed][rent]") {
    auto r=rules();r.starting_deeds_per_player=14;
    auto g=active(r);
    SpaceId target{};
    bool found=false;
    for (std::size_t offset=1;offset<40U;++offset) {
        const auto& s=g.board().at_position((4U+offset)%40U);
        if (s.deed && g.property(s.id).owner==b) {target=s.id;found=true;break;}
    }
    REQUIRE(found);
    const auto moves=g.completed_moves();
    g.roll_movement(a,DiceRoll{1,3},SpeedFace::express);
    REQUIRE(g.pending_landing()->space==at(4));
    (void)g.resolve_tax_landing(a,TaxChoice::flat);
    REQUIRE(g.pending_landing());
    CHECK(g.pending_landing()->space==target);
    CHECK(g.completed_moves()==moves);
    auto restored=copy(g);
    CHECK(restored.resolve_owned_landing(a).has_value());
    CHECK(restored.completed_moves()==moves+1U);
    CHECK(restored.current_player()==b);
}

TEST_CASE("Time expiry during a speed choice waits until the whole roll is settled","[speed][timer]") {
    auto r=rules();r.victory_mode=VictoryMode::timed;r.time_limit_ms=1;
    auto g=active(r);
    g.roll_movement(a,DiceRoll{2,3},SpeedFace::bus);
    g.advance_clock(1);
    CHECK(g.phase()==TurnPhase::awaiting_speed_choice);
    auto restored=copy(g);
    restored.choose_speed_destination(a,at(3));
    CHECK(restored.victory().kind==VictoryKind::none);
    restored.purchase_landing(a,restored.preview_purchase(a));
    CHECK(restored.phase()==TurnPhase::finished);
    CHECK(restored.victory().reason==VictoryReason::time_limit);
    CHECK_FALSE(restored.speed_roll());
    (void)copy(restored);
}

TEST_CASE("Express waits for the first property auction to close","[speed][auction]") {
    auto r=rules();r.auctions_enabled=true;
    auto g=active(r);
    g.roll_movement(a,DiceRoll{1,2},SpeedFace::express);
    g.decline_landing(a);
    REQUIRE(g.auction());
    CHECK(g.auction()->space==at(3));
    const auto moves=g.completed_moves();
    auto restored=copy(g);
    while(restored.auction()) restored.pass_auction(restored.auction()->next_bidder);
    CHECK(restored.phase()==TurnPhase::awaiting_landing);
    CHECK(restored.pending_landing()->space==at(5));
    CHECK(restored.completed_moves()==moves);
    restored.purchase_landing(a,restored.preview_purchase(a));
    CHECK(restored.completed_moves()==moves+1U);
    CHECK_FALSE(restored.speed_roll());
}

TEST_CASE("A card sending an express mover to jail cancels the follow-up","[speed][card]") {
    auto r=rules();
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test jail",CardAction::jail,0,0,{}}}};
    auto g=active(r);
    const auto moves=g.completed_moves();
    CHECK(g.roll_movement(a,DiceRoll{3,4},SpeedFace::express).position==at(7));
    (void)g.draw_card(a);
    CHECK(g.player(a).jailed);
    CHECK(g.player(a).location==at(10));
    CHECK(g.current_player()==b);
    CHECK(g.completed_moves()==moves+1U);
    CHECK_FALSE(g.speed_roll());
    (void)copy(g);
}
