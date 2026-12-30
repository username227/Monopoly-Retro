#include "property_game/ai_controller.hpp"
#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
PlayerSetup ai(const char* name,const char* profile="normal") {
    return {name,ControllerKind::predefined_ai,profile};
}
void start(GameState& g) {
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
}
}

TEST_CASE("Autonomous dispatcher leaves human decisions unchanged, even during setup","[ai][controller]") {
    GameState g(make_us_board(),{},{{"Human",ControllerKind::human,{}},ai("Bot")},42);
    const auto bytes=serialize_game(g);
    CHECK_FALSE(step_ai(g));
    CHECK(serialize_game(g)==bytes);
    g.roll_for_order(a,DiceRoll{5,6});
    const auto acted=step_ai(g);
    REQUIRE(acted);CHECK(acted->kind==DecisionKind::roll_order);
    // Natural AI roll may win or tie the setup order; dispatch only until the
    // human is actually responsible for a decision.
    for(unsigned i=0;i<5000 && g.phase()!=TurnPhase::finished;++i) {
        const auto ctx=decision_context(g);
        REQUIRE(ctx);
        if(ctx->actor==a) {
            const auto before=serialize_game(g);
            CHECK_FALSE(step_ai(g));CHECK(serialize_game(g)==before);return;
        }
        REQUIRE(step_ai(g));
    }
    FAIL("No human decision reached");
}

TEST_CASE("Mixed controller auction stops at the human bidder, not the turn player","[ai][controller]") {
    GameState g(make_us_board(),{}, {ai("Bot"),{"Human",ControllerKind::human,{}}},42);
    start(g);
    g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    REQUIRE(g.auction());
    REQUIRE(step_ai(g));
    REQUIRE(g.auction());
    REQUIRE(decision_context(g)->actor==b);
    const auto before=serialize_game(g);
    CHECK_FALSE(step_ai(g));CHECK(serialize_game(g)==before);
}

TEST_CASE("Autonomous AI resolves ordinary human rent without taking over the human challenge","[ai][controller][cheating]") {
    SetupRules r;r.cheating_enabled=true;
    auto profile=make_predefined_ai_profile("normal");profile.settings.cheat_probability=100;
    GameState g(make_us_board(),r,{{"Human",ControllerKind::human,{}},
        {"Bot",ControllerKind::predefined_ai,"custom",profile}},42);
    start(g);g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));
    g.roll_movement(b,DiceRoll{1,2});
    REQUIRE(step_ai(g));
    REQUIRE(g.pending_rent_challenge());
    const auto before=serialize_game(g);
    CHECK_FALSE(step_ai(g));CHECK(serialize_game(g)==before);
    g.advance_clock(5000);
    REQUIRE(g.can_challenge_rent_cheat(a));
    CHECK_FALSE(step_ai(g));
    g.challenge_rent_cheat(a,g.pending_rent_challenge()->obligation.id);
    CHECK_FALSE(g.pending_rent_challenge());
}

TEST_CASE("Mixed controller trade stops at the human recipient", "[ai][controller]") {
    GameState g(make_us_board(),{}, {ai("Bot"),{"Human",ControllerKind::human,{}}},42);
    start(g);
    const TradeTerms terms{a,b,{100,{},{}},{50,{},{}},{}};
    g.propose_trade(terms,g.preview_trade(terms));
    REQUIRE(g.phase()==TurnPhase::awaiting_trade);
    REQUIRE(decision_context(g)->actor==b);
    const auto before=serialize_game(g);
    CHECK_FALSE(step_ai(g));CHECK(serialize_game(g)==before);
}

TEST_CASE("AI chooses the lower historical income tax and dispatches actual engine payment","[ai][controller]") {
    GameState g(make_us_board(),{}, {ai("Bot"),ai("Peer")},42);
    start(g);g.roll_movement(a,DiceRoll{1,3});
    const auto action=step_ai(g);
    REQUIRE(action);CHECK(action->kind==DecisionKind::tax_percentage);
    CHECK(g.player(a).cash==1350);
}

TEST_CASE("Autonomous games complete with deterministic save continuation and enabled rules","[ai][controller][integration]") {
    // Small CI fixtures; the separately runnable simulator provides larger
    // timed/natural workloads without requiring a wall-clock CI threshold.
    for(const auto preset:{RulePreset::historical,RulePreset::speed_die,RulePreset::timed_game}) {
        auto r=make_rule_preset(preset,90000).rules;
        r.cheating_enabled=true;r.advanced_controls_enabled=true;
        r.bank_budget=effective_starting_cash(r)*2+8000;
        if(preset!=RulePreset::timed_game){r.first_stalemate_enabled=true;r.second_stalemate_enabled=true;}
        auto p=make_predefined_ai_profile("normal");p.settings.cheat_probability=100;
        p.settings.luck_direction=LuckDirection::lucky;p.settings.luck_probability=10;
        GameState g(make_us_board(),r,{{"A",ControllerKind::predefined_ai,"explicit",p},ai("B","hard")},101);
        std::uint64_t actions=0;
        while(g.phase()!=TurnPhase::finished && actions<12000) {
            if(r.victory_mode==VictoryMode::timed) g.advance_clock(1000);
            if(g.phase()==TurnPhase::finished) break;
            if(actions%173==0) {
                auto copy=deserialize_game(serialize_game(g));
                const auto actual=step_ai(g);
                REQUIRE(actual);
                CHECK(step_ai(copy)==actual);
                CHECK(serialize_game(copy)==serialize_game(g));
            } else REQUIRE(step_ai(g));
            ++actions;
        }
        INFO("preset="<<static_cast<int>(preset)<<" actions="<<actions);
        REQUIRE(g.phase()==TurnPhase::finished);
        CHECK(g.victory().kind!=VictoryKind::none);
        CHECK_FALSE(step_ai(g));
        CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
    }
}

TEST_CASE("AI pays for early jail release while Stupid overlooks available properties","[ai][controller][jail]") {
    SetupRules r;r.advanced_controls_enabled=true;
    GameState g(make_us_board(),r,{ai("Bot","normal"),{"Human",ControllerKind::human,{}}},42);
    start(g);
    g.advanced_relocate(a,static_cast<SpaceId>(27));
    g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(g.player(a).jailed);
    g.advanced_relocate(b,static_cast<SpaceId>(17));
    g.roll_movement(b,DiceRoll{1,2});g.resolve_no_action_landing(b);
    REQUIRE(g.current_player()==a);
    auto other=g;auto settings=other.player(a).advanced;settings.stupid=true;
    other.advanced_set_player_settings(a,settings);
    const auto cash=g.player(a).cash;const auto rng=g.rng_state();
    REQUIRE(step_ai(g)->kind==DecisionKind::pay_jail_fine);
    CHECK_FALSE(g.player(a).jailed);
    CHECK(g.player(a).cash==cash-r.jail_fine);
    CHECK(g.rng_state()==rng);
    REQUIRE(step_ai(other)->kind==DecisionKind::roll_movement);
}
