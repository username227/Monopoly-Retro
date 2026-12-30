#include "property_game/decisions.hpp"
#include "property_game/save_game.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
GameState game(SetupRules rules={}, std::uint64_t seed=321) {
    return GameState(make_us_board(),rules,{{"A",ControllerKind::human,{}},{"B",ControllerKind::random_ai,{}}},seed);
}
}

TEST_CASE("Random profiles follow bounded trial distributions and reproduce exactly","[ai][personality]") {
    unsigned stupid=0,shuffled=0,never_sell=0,no_redeem=0;
    for(std::uint64_t seed=0;seed<10000U;++seed) {
        const auto p=make_random_ai_profile(seed);
        REQUIRE(p==make_random_ai_profile(seed));
        REQUIRE_NOTHROW(validate_ai_profile(p));
        const auto& s=p.settings;
        if(s.stupid) {
            ++stupid;
            CHECK(p.personality.preferences.empty());
            CHECK(s.observant==0U);
            CHECK(s.cheat_probability==0U);
        } else {
            if(p.personality.preferences!=default_ai_preferences()) ++shuffled;
            CHECK(p.personality.preferences.size()==10U);
            CHECK(s.observant>=25U);
            CHECK(s.observant<=75U);
            CHECK(s.cheat_probability<=9U);
        }
        if(s.never_sell) ++never_sell;
        if(!s.unmortgage) ++no_redeem;
        CHECK(s.luck_probability==0U);
        CHECK(s.luck_direction==LuckDirection::normal);
        CHECK(signed_luck(s)==0);
        if(s.sell_willingness==0U) CHECK(s.never_sell);
    }
    CHECK(stupid>70U); CHECK(stupid<140U);
    CHECK(shuffled>1750U); CHECK(shuffled<2200U);
    CHECK(never_sell>600U); CHECK(never_sell<900U);
    CHECK(no_redeem>850U); CHECK(no_redeem<1150U);
}

TEST_CASE("Predefined profiles and custom ordered interests are independent validated snapshots","[ai][personality]") {
    CHECK(make_predefined_ai_profile("easy").personality.difficulty==AiDifficulty::easy);
    CHECK(make_predefined_ai_profile("normal").personality.difficulty==AiDifficulty::normal);
    CHECK(make_predefined_ai_profile("hard").personality.difficulty==AiDifficulty::hard);
    CHECK(make_predefined_ai_profile("stupid").settings.stupid);
    auto p=make_predefined_ai_profile("hard");
    p.personality.name="Custom";
    p.personality.preferences={GroupId::utility,GroupId::pink};
    p.settings.sell_willingness=0;
    PlayerSetup custom{"B",ControllerKind::predefined_ai,"custom",p};
    GameState g(make_us_board(),{},{{"A",ControllerKind::human,{}},custom},321);
    REQUIRE(g.player(b).personality);
    CHECK(*g.player(b).personality==p.personality);
    CHECK(g.player(b).advanced.never_sell);
    CHECK_FALSE(g.advanced_controls_enabled());
    CHECK(g.audit_history().empty());
    auto copy=deserialize_game(serialize_game(g));
    CHECK(copy.player(b).personality==g.player(b).personality);
    CHECK(copy.player(b).advanced==g.player(b).advanced);
    CHECK(serialize_game(copy)==serialize_game(g));
    p.personality.preferences.push_back(GroupId::utility);
    CHECK_THROWS(validate_ai_profile(p));
    p.personality.preferences.clear();
    CHECK_NOTHROW(validate_ai_profile(p));
    p.settings.luck_probability=101;
    CHECK_THROWS(validate_ai_profile(p));
}

TEST_CASE("Random personality generation is isolated from gameplay randomness and survives saves","[ai][save]") {
    auto g=game();
    GameState human(make_us_board(),{},{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},321);
    REQUIRE(g.player(b).personality);
    CHECK(g.player(b).personality==game().player(b).personality);
    CHECK(g.player(b).advanced==game().player(b).advanced);
    CHECK(g.rng_state()==human.rng_state());
    CHECK(g.speed_rng_state()==human.speed_rng_state());
    CHECK(g.deck(DeckKind::chance).order==human.deck(DeckKind::chance).order);
    CHECK(g.deck(DeckKind::community_chest).order==human.deck(DeckKind::community_chest).order);
    auto copy=deserialize_game(serialize_game(g));
    CHECK(serialize_game(copy)==serialize_game(g));
    CHECK(g.roll_for_order(a).dice==human.roll_for_order(a).dice);
    CHECK(g.roll_for_order(b).dice==human.roll_for_order(b).dice);
}

TEST_CASE("Decision routing follows the acting seat without consuming random state","[ai][decision]") {
    auto g=game();
    REQUIRE(decision_context(g)->actor==a);
    CHECK(decision_actions(g)==std::vector<DecisionAction>{{DecisionKind::roll_order}});
    g.roll_for_order(a,DiceRoll{5,6});
    REQUIRE(decision_context(g)->actor==b);
    g.roll_for_order(b,DiceRoll{1,2});
    g.roll_movement(a,DiceRoll{1,2});
    const auto before=serialize_game(g);
    const auto options=decision_actions(g);
    CHECK(std::find(options.begin(),options.end(),DecisionAction{DecisionKind::purchase})!=options.end());
    CHECK(serialize_game(g)==before);
    g.decline_landing(a);
    REQUIRE(g.auction());
    CHECK(decision_context(g)->actor==g.auction()->next_bidder);
    const auto restored=deserialize_game(serialize_game(g));
    CHECK(decision_context(restored)==decision_context(g));
    CHECK(decision_actions(restored)==decision_actions(g));
}

TEST_CASE("Advanced controller changes initialize policy and audit it without allowing locked access","[ai][personality]") {
    auto locked=game();
    locked.roll_for_order(a,DiceRoll{5,6});locked.roll_for_order(b,DiceRoll{1,2});
    CHECK_THROWS(locked.advanced_set_controller(a,ControllerKind::predefined_ai,"stupid"));
    SetupRules r;r.advanced_controls_enabled=true;
    auto g=game(r);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    g.advanced_set_controller(a,ControllerKind::predefined_ai,"stupid");
    REQUIRE(g.player(a).personality);
    CHECK(g.player(a).advanced.stupid);
    CHECK(g.audit_history().size()==2U);
    CHECK(g.player(a).cash==1500);
    g.advanced_set_controller(a,ControllerKind::human);
    CHECK_FALSE(g.player(a).personality);
    CHECK(g.player(a).advanced==AdvancedPlayerSettings{});
    CHECK(g.audit_history().size()==4U);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}


TEST_CASE("AI dispatch selects only offered actions and never makes a human decision","[ai][decision]") {
    struct TestPolicy final : AiPolicy {
        bool invalid{};
        std::optional<DecisionAction> choose(const AiPersonality&,const AdvancedPlayerSettings&,
            const DecisionContext&,const std::vector<DecisionAction>& actions) const override {
            if(invalid) return DecisionAction{DecisionKind::bankruptcy};
            return actions.empty()?std::nullopt:std::optional<DecisionAction>{actions.front()};
        }
    } policy;
    auto g=game();
    CHECK_FALSE(choose_ai_action(g,policy));
    g.roll_for_order(a,DiceRoll{5,6});
    const auto before=serialize_game(g);
    REQUIRE(choose_ai_action(g,policy));
    CHECK(choose_ai_action(g,policy)->kind==DecisionKind::roll_order);
    policy.invalid=true;
    CHECK_THROWS(choose_ai_action(g,policy));
    CHECK(serialize_game(g)==before);
}


TEST_CASE("Decision context routes a trade or card debt to another seat","[ai][decision]") {
    auto g=game();
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    TradeTerms terms{a,b,{10,{},{}},{20,{},{}},{}};
    g.propose_trade(terms,g.preview_trade(terms));
    REQUIRE(g.current_player()==a);
    REQUIRE(decision_context(g)->actor==b);
    const auto trade=decision_actions(g);
    CHECK(std::find(trade.begin(),trade.end(),DecisionAction{DecisionKind::trade_accept})!=trade.end());
    g.reject_trade(b,g.pending_trade()->id);
    CHECK(decision_context(g)->actor==a);

    SetupRules r;r.starting_cash=20;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test collection",CardAction::collect_each,100,0,{}}}};
    auto debt=game(r);
    debt.roll_for_order(a,DiceRoll{5,6});debt.roll_for_order(b,DiceRoll{1,2});
    debt.roll_movement(a,DiceRoll{3,4});(void)debt.draw_card(a);
    REQUIRE(debt.pending_debt());
    REQUIRE(debt.current_player()==a);
    CHECK(decision_context(debt)->actor==b);
    const auto opts=decision_actions(debt);
    CHECK(opts==std::vector<DecisionAction>{{DecisionKind::bankruptcy}});
    CHECK(decision_actions(deserialize_game(serialize_game(debt)))==opts);
}

TEST_CASE("All built-in AI difficulties start with neutral luck","[ai][personality]") {
    for(const auto id:{"easy","normal","hard","stupid"}) {
        const auto p=make_predefined_ai_profile(id);
        CHECK(p.settings.luck_probability==0U);
        CHECK(p.settings.luck_direction==LuckDirection::normal);
        CHECK(signed_luck(p.settings)==0);
    }
    for(const auto difficulty:{AiDifficulty::easy,AiDifficulty::normal,AiDifficulty::hard}) {
        for(std::uint64_t seed=0;seed<1000U;++seed) {
            const auto p=make_random_ai_profile(seed,difficulty);
            CHECK(p.settings.luck_probability==0U);
            CHECK(p.settings.luck_direction==LuckDirection::normal);
        }
    }
}

TEST_CASE("Default preferences rank railroads third without overriding custom orders","[ai][personality]") {
    const auto order=default_ai_preferences();
    REQUIRE(order.size()==10U);
    CHECK(order[0]==GroupId::orange);
    CHECK(order[1]==GroupId::light_blue);
    CHECK(order[2]==GroupId::railroad);
    CHECK(order[3]==GroupId::brown);
    for(const auto name:{"easy","normal","hard"})
        CHECK(make_predefined_ai_profile(name).personality.preferences==order);
}
