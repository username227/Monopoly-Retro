#include "property_game/decisions.hpp"
#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
PlayerSetup bot(const char* name, std::uint32_t cheat=0, std::uint32_t observant=0) {
    auto profile=make_predefined_ai_profile("normal");
    profile.settings.cheat_probability=cheat;
    profile.settings.observant=observant;
    return {name,ControllerKind::predefined_ai,"custom",profile};
}
PlayerSetup human(const char* name){return {name,ControllerKind::human,{}};}
GameState rent_game(SetupRules rules, PlayerSetup owner, PlayerSetup visitor, std::uint64_t seed=42,
    DiceRoll destination={1,2}) {
    GameState g(make_us_board(),rules,{std::move(owner),std::move(visitor)},seed);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    g.roll_movement(a,destination);
    g.purchase_landing(a,g.preview_purchase(a));
    g.roll_movement(b,destination);
    return g;
}
SetupRules enabled() { SetupRules r; r.cheating_enabled=true; return r; }
bool offers(const GameState& g,DecisionKind kind){
    const auto actions=decision_actions(g);
    return std::any_of(actions.begin(),actions.end(),[&](const auto& x){return x.kind==kind;});
}
}

TEST_CASE("Rent cheating is opt-in and rejects multiple human seats","[cheating]") {
    CHECK_FALSE(SetupRules{}.cheating_enabled);
    CHECK(SetupRules{}.max_cheat_attempts==5);
    CHECK_THROWS_AS(GameState(make_us_board(),enabled(),{human("A"),human("B")},42),std::invalid_argument);
    auto g=rent_game({},human("A"),bot("B",100));
    const auto rng=g.cheating_rng_state();
    const auto cash=g.player(b).cash;
    auto debt=g.resolve_owned_landing(b);
    REQUIRE(debt);
    CHECK(g.player(b).cash==cash-debt->amount);
    CHECK(g.cheating_rng_state()==rng);
    CHECK(g.audit_history().empty());
    CHECK_FALSE(g.pending_rent_challenge());
}

TEST_CASE("A human property owner has a silent immediate challenge window, with exact restore","[cheating][save]") {
    auto g=rent_game(enabled(),human("A"),bot("B",100));
    const auto dice=g.rng_state(),luck=g.luck_rng_state();
    const auto cash_a=g.player(a).cash,cash_b=g.player(b).cash;
    const auto debt=g.resolve_owned_landing(b);
    REQUIRE(debt);
    REQUIRE(g.pending_rent_challenge());
    CHECK(g.phase()==TurnPhase::awaiting_rent_challenge);
    CHECK(g.player(b).advanced.cheats_left==4);
    CHECK(g.player(a).cash==cash_a);
    CHECK(g.player(b).cash==cash_b);
    CHECK(g.rng_state()==dice);
    CHECK(g.luck_rng_state()==luck);
    CHECK(decision_context(g)->actor==a);
    CHECK(offers(g,DecisionKind::challenge_rent_cheat));
    auto immediate=g;immediate.challenge_rent_cheat(a,debt->id);
    CHECK_FALSE(immediate.pending_rent_challenge());
    g.advance_clock(4999);
    CHECK(g.can_challenge_rent_cheat(a));
    g.advance_clock(1);
    CHECK(offers(g,DecisionKind::challenge_rent_cheat));
    CHECK_FALSE(g.can_challenge_rent_cheat(b));
    CHECK_THROWS(g.challenge_rent_cheat(b,debt->id));
    CHECK_THROWS(g.challenge_rent_cheat(a,debt->id+1));
    auto restored=deserialize_game(serialize_game(g));
    CHECK(restored.pending_rent_challenge()==g.pending_rent_challenge());
    CHECK(restored.cheating_rng_state()==g.cheating_rng_state());
    restored.challenge_rent_cheat(a,debt->id);
    g.challenge_rent_cheat(a,debt->id);
    CHECK(serialize_game(restored)==serialize_game(g));
    CHECK(g.player(a).cash==cash_a+debt->amount);
    CHECK(g.player(b).cash==cash_b-debt->amount);
    REQUIRE(g.audit_history().size()==2);
    CHECK(g.audit_history().back().after=="caught");
    CHECK_FALSE(g.pending_rent_challenge());
    CHECK_THROWS(g.challenge_rent_cheat(a,debt->id));
}

TEST_CASE("An expired rent challenge writes off rent and cannot be replayed","[cheating][save]") {
    auto g=rent_game(enabled(),human("A"),bot("B",100));
    const auto cash_a=g.player(a).cash,cash_b=g.player(b).cash;
    const auto debt=g.resolve_owned_landing(b);
    REQUIRE(debt);
    g.advance_clock(9999);
    CHECK(g.can_challenge_rent_cheat(a));
    auto restored=deserialize_game(serialize_game(g));
    restored.advance_clock(1);
    g.advance_clock(1);
    CHECK(serialize_game(restored)==serialize_game(g));
    CHECK(g.player(a).cash==cash_a);
    CHECK(g.player(b).cash==cash_b);
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    CHECK(g.last_debt_settlement()->written_off==debt->amount);
    CHECK(g.square_statistics(at(3)).lifetime.rent_written_off==debt->amount);
    CHECK(g.player_statistics(b).rent_paid==0);
    CHECK(g.audit_history().back().after=="evaded");
    CHECK_THROWS(g.challenge_rent_cheat(a,debt->id));
}

TEST_CASE("Human evasion is deliberate; AI observation resolves without waiting","[cheating]") {
    auto normal=rent_game(enabled(),bot("A"),human("B"));
    CHECK(offers(normal,DecisionKind::attempt_rent_cheat));
    const auto cash=normal.player(b).cash;
    auto cheat=normal;
    const auto paid=normal.resolve_owned_landing(b);
    REQUIRE(paid);
    CHECK(normal.player(b).cash==cash-paid->amount);
    CHECK(normal.player(b).advanced.cheats_left==5);
    CHECK(normal.audit_history().empty());
    const auto evaded=cheat.resolve_owned_landing(b,std::nullopt,true);
    REQUIRE(evaded);
    CHECK(cheat.player(b).cash==cash);
    CHECK(cheat.player(b).advanced.cheats_left==4);
    CHECK_FALSE(cheat.pending_rent_challenge());
    CHECK(cheat.audit_history().back().after=="evaded");
    CHECK(serialize_game(deserialize_game(serialize_game(cheat)))==serialize_game(cheat));
    auto ai=rent_game(enabled(),bot("A"),bot("B",100));
    CHECK_FALSE(offers(ai,DecisionKind::attempt_rent_cheat));
    CHECK_THROWS(ai.resolve_owned_landing(b,std::nullopt,true));
    CHECK(ai.player(b).advanced.cheats_left==5);
}

TEST_CASE("Only the property owner's observation affects AI detection and neither random stream biases movement","[cheating]") {
    unsigned caught=0;
    for(std::uint64_t seed=0;seed<100U;++seed){
        auto g=rent_game(enabled(),bot("A",0,50),bot("B",100,99),seed);
        const auto natural=g.rng_state(),luck=g.luck_rng_state(),speed=g.speed_rng_state();
        const auto debt=g.resolve_owned_landing(b);
        REQUIRE(debt);
        REQUIRE(g.last_debt_settlement());
        CHECK_FALSE(g.pending_rent_challenge());
        if(g.last_debt_settlement()->paid!=0) ++caught;
        CHECK(g.rng_state()==natural);
        CHECK(g.luck_rng_state()==luck);
        CHECK(g.speed_rng_state()==speed);
        CHECK(g.player(b).advanced.cheats_left==4);
    }
    CHECK(caught>30);
    CHECK(caught<70);
    auto p=make_predefined_ai_profile("normal");
    p.settings.observant=100;
    CHECK_THROWS(validate_ai_profile(p));
}

TEST_CASE("Cheating quota cannot be replenished or bypassed by controller changes","[cheating]") {
    auto r=enabled();r.max_cheat_attempts=1;r.advanced_controls_enabled=true;
    auto g=rent_game(r,bot("A"),bot("B",100));
    (void)g.resolve_owned_landing(b);
    REQUIRE(g.player(b).advanced.cheats_left==0);
    auto settings=g.player(b).advanced;settings.cheats_left=1;
    const auto before=serialize_game(g);
    CHECK_THROWS(g.advanced_set_player_settings(b,settings));
    CHECK(serialize_game(g)==before);
    g.advanced_set_controller(b,ControllerKind::human);
    CHECK(g.player(b).advanced.cheats_left==0);
    CHECK_THROWS(g.advanced_set_controller(a,ControllerKind::human));
    g.advanced_set_controller(b,ControllerKind::predefined_ai,"normal");
    CHECK(g.player(b).advanced.cheats_left==0);
    settings=g.player(b).advanced;settings.cheat_probability=100;
    g.advanced_set_player_settings(b,settings);
    g.advanced_relocate(a,at(0));
    g.roll_movement(a,DiceRoll{1,2});
    (void)g.resolve_owned_landing(a);
    g.advanced_relocate(b,at(0));
    g.roll_movement(b,DiceRoll{1,2});
    const auto rng=g.cheating_rng_state();
    const auto amount=g.resolve_owned_landing(b);
    REQUIRE(amount);
    CHECK(g.last_debt_settlement()->paid==amount->amount);
    CHECK(g.cheating_rng_state()==rng);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Caught rent follows the existing debt and settlement path","[cheating][debt]") {
    auto r=enabled();r.advanced_controls_enabled=true;
    GameState g(make_us_board(),r,{human("A"),bot("B",100)},42);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));
    g.advanced_set_cash(b,0);
    g.roll_movement(b,DiceRoll{1,2});
    const auto debt=g.resolve_owned_landing(b);
    REQUIRE(debt);
    g.advance_clock(5000);
    g.challenge_rent_cheat(a,debt->id);
    CHECK(g.phase()==TurnPhase::awaiting_debt);
    CHECK(g.pending_debt()==debt);
    CHECK(g.player(b).advanced.cheats_left==4);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Fresh utility rent is calculated only once before a challenge","[cheating][utility]") {
    auto r=enabled();r.utility_roll_mode=UtilityRollMode::fresh;r.dice_sides=20;
    auto g=rent_game(r,human("A"),bot("B",100),42,{5,7});
    const auto natural=g.rng_state();
    const auto debt=g.resolve_owned_landing(b,DiceRoll{2,3});
    REQUIRE(debt);CHECK(debt->amount==20);
    REQUIRE(g.pending_rent_challenge());
    g.advance_clock(5000);g.challenge_rent_cheat(a,debt->id);
    CHECK(g.last_debt_settlement()->paid==20);
    CHECK(g.rng_state()==natural);
}

TEST_CASE("No valid rent or exhausted budget means no cheating attempt or random draw","[cheating]") {
    auto r=enabled();r.max_cheat_attempts=0;
    auto g=rent_game(r,human("A"),bot("B",100));
    auto rng=g.cheating_rng_state();
    const auto paid=g.resolve_owned_landing(b);
    REQUIRE(paid);
    CHECK(g.last_debt_settlement()->paid==paid->amount);
    CHECK(g.cheating_rng_state()==rng);
    CHECK(g.audit_history().empty());
    auto r2=enabled();r2.advanced_controls_enabled=true;
    GameState mortgaged(make_us_board(),r2,{bot("A"),human("B")},42);
    mortgaged.roll_for_order(a,DiceRoll{5,6});mortgaged.roll_for_order(b,DiceRoll{1,2});
    mortgaged.roll_movement(a,DiceRoll{3,3});
    mortgaged.purchase_landing(a,mortgaged.preview_purchase(a));
    mortgaged.mortgage(a,at(6));
    mortgaged.roll_movement(a,DiceRoll{1,2});
    mortgaged.decline_landing(a);
    while (mortgaged.auction()) mortgaged.pass_auction(mortgaged.auction()->next_bidder);
    mortgaged.roll_movement(b,DiceRoll{3,3});
    CHECK_FALSE(mortgaged.can_attempt_rent_cheat(b));
    CHECK_THROWS(mortgaged.resolve_owned_landing(b,std::nullopt,true));
    CHECK_FALSE(mortgaged.resolve_owned_landing(b));
    CHECK(mortgaged.player(b).advanced.cheats_left==5);
}

TEST_CASE("Probabilistic AI conserves attempts for costly rent and avoids watchful owners","[cheating][ai]") {
    unsigned low=0,high=0,watchful=0;
    // Paired deterministic seeds: all runs have the same starting RNG state,
    // but high rent is a materially larger expense with the same cash.
    for(std::uint64_t seed=0;seed<200U;++seed) {
        auto cheap=rent_game(enabled(),bot("A"),bot("B",90),seed);
        auto illiquid=enabled();illiquid.starting_cash=60;
        // $4 is a larger fraction of $60 than $1500.
        auto expensive=rent_game(illiquid,bot("A"),bot("B",90),seed);
        auto observed=rent_game(illiquid,bot("A",0,90),bot("B",90),seed);
        (void)cheap.resolve_owned_landing(b);
        (void)expensive.resolve_owned_landing(b);
        (void)observed.resolve_owned_landing(b);
        if(cheap.player(b).advanced.cheats_left==4) ++low;
        if(expensive.player(b).advanced.cheats_left==4) ++high;
        if(observed.player(b).advanced.cheats_left==4) ++watchful;
    }
    CHECK(high>low);
    CHECK(watchful<high);
}

TEST_CASE("Cheating configuration is locked and a timed pause preserves the challenge clock","[cheating][rules]") {
    auto r=enabled();r.victory_mode=VictoryMode::timed;r.time_limit_ms=20000;
    auto g=rent_game(r,human("A"),bot("B",100));
    const auto debt=g.resolve_owned_landing(b);
    REQUIRE(debt);
    g.advance_clock(3000);
    g.set_timer_paused(true);
    g.advance_clock(20000);
    REQUIRE(g.pending_rent_challenge());
    CHECK(g.pending_rent_challenge()->elapsed_ms==3000);
    CHECK(g.timer().elapsed_ms==3000);
    auto copy=deserialize_game(serialize_game(g));
    copy.set_timer_paused(false);
    copy.advance_clock(2000);
    copy.challenge_rent_cheat(a,debt->id);
    CHECK(copy.phase()==TurnPhase::awaiting_roll);
    auto desired=copy.rules();
    desired.cheating_enabled=false;
    CHECK_THROWS(copy.preview_rule_changes(desired));
    desired=copy.rules();
    ++desired.max_cheat_attempts;
    CHECK_THROWS(copy.preview_rule_changes(desired));
}


TEST_CASE("Human rent decision preserves exact amount and deadline through restore","[cheating][save]") {
    auto g=rent_game(enabled(),bot("A"),human("B"));
    const auto cash=g.player(b).cash;
    g.begin_rent_decision(b);
    REQUIRE(g.pending_rent_decision());
    const auto amount=g.pending_rent_decision()->obligation.amount;
    CHECK(amount>0);CHECK(g.player(b).cash==cash);
    CHECK_THROWS(g.begin_rent_decision(b));
    g.advance_clock(4999);
    auto copy=deserialize_game(serialize_game(g));
    REQUIRE(copy.pending_rent_decision());
    CHECK(copy.pending_rent_decision()->elapsed_ms==4999);
    g.advance_clock(1);copy.advance_clock(1);
    CHECK(serialize_game(g)==serialize_game(copy));
    CHECK_FALSE(g.pending_rent_decision());
    CHECK(g.player(b).cash==cash-amount);
    CHECK(g.player(b).advanced.cheats_left==5);
    CHECK_FALSE(g.can_attempt_rent_cheat(b));
}

TEST_CASE("Prepared utility rent is calculated once for the human choice","[cheating][utility][save]") {
    auto r=enabled();r.utility_roll_mode=UtilityRollMode::fresh;r.dice_sides=20;
    auto g=rent_game(r,bot("A"),human("B"),42,{5,7});
    g.begin_rent_decision(b);
    REQUIRE(g.pending_rent_decision());
    auto copy=deserialize_game(serialize_game(g));
    const auto prepared=*g.pending_rent_decision();
    const auto rng=g.rng_state();
    const auto result=g.resolve_owned_landing(b);
    REQUIRE(result);CHECK(*result==prepared.obligation);
    CHECK(g.rng_state()==rng);
    (void)copy.resolve_owned_landing(b,std::nullopt,true);
    CHECK(copy.rng_state()==rng);
    CHECK(copy.player(b).advanced.cheats_left==4);
    CHECK_FALSE(copy.pending_rent_decision());
}
