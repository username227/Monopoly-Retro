#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
SetupRules enabled() {
    SetupRules r;
    r.advanced_controls_enabled=true;
    r.auctions_enabled=false;
    return r;
}
GameState start(SetupRules r=enabled(),std::uint64_t seed=42) {
    GameState g(make_us_board(),r,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},seed);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    return g;
}
std::size_t interventions(const GameState& g) {
    return static_cast<std::size_t>(std::count_if(g.audit_history().begin(),g.audit_history().end(),
        [](const auto& e){return e.kind==AuditKind::luck_intervention;}));
}
GameState speed_game() {
    auto r=enabled();
    r.speed_die_enabled=true;
    r.free_parking_fixed_reward=10000;
    auto g=start(r);
    g.advanced_relocate(a,at(38));
    g.roll_movement(a,DiceRoll{1,1});
    g.resolve_no_action_landing(a);
    REQUIRE(g.speed_die_active(a));
    g.advanced_relocate(a,at(1));
    return g;
}
void jail(GameState& g) {
    g.advanced_relocate(a,at(27));
    g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(g.player(a).jailed);
    g.roll_movement(b,DiceRoll{1,2});
    g.decline_landing(b);
    REQUIRE(g.current_player()==a);
}
}

TEST_CASE("Signed luck is one authorized setting with atomic validation and no-op edits","[luck]") {
    auto g=start();
    g.advanced_set_luck(a,-100);
    CHECK(signed_luck(g.player(a).advanced)==-100);
    const auto n=g.audit_history().size();
    g.advanced_set_luck(a,-100);
    CHECK(g.audit_history().size()==n);
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.advanced_set_luck(a,101),std::invalid_argument);
    CHECK_THROWS_AS(g.advanced_set_luck(a,-101),std::invalid_argument);
    CHECK(serialize_game(g)==before);
    g.advanced_set_luck(a,0);
    CHECK(signed_luck(g.player(a).advanced)==0);
    CHECK(g.audit_history().back().field=="luck");
    CHECK(g.audit_history().back().before=="-100");
    CHECK(g.audit_history().back().after=="0");
    g.advanced_set_luck(a,100);
    CHECK(signed_luck(g.player(a).advanced)==100);
}

TEST_CASE("Locked games ignore even explicitly supplied AI luck without changing natural dice","[luck]") {
    auto r=enabled();r.advanced_controls_enabled=false;
    auto profile=make_predefined_ai_profile("normal");
    profile.settings.luck_direction=LuckDirection::lucky;
    profile.settings.luck_probability=100;
    GameState g(make_us_board(),r,{{"A",ControllerKind::predefined_ai,"normal",profile},
                                 {"B",ControllerKind::human,{}}},42);
    DiceGenerator natural(42);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    CHECK_THROWS_AS(g.advanced_set_luck(a,0),std::logic_error);
    CHECK(g.roll_movement(a).dice==natural.roll(6));
    CHECK(g.rng_state()==natural.state());
    CHECK(g.audit_history().empty());
}

TEST_CASE("Luck extremes evaluate all legal movement rolls, preserve natural streams and audit even repeated faces","[luck]") {
    auto r=enabled();r.dice_sides=20;r.free_parking_fixed_reward=10000;
    r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=10000;
    auto positive=start(r),negative=positive,neutral=positive;
    positive.advanced_set_luck(a,100);negative.advanced_set_luck(a,-100);
    const auto before=positive.deck(DeckKind::chance).order;
    const auto natural=neutral.roll_movement(a);
    CHECK(positive.roll_movement(a).position==at(20));
    CHECK(negative.roll_movement(a).position==at(4));
    CHECK(positive.rng_state()==neutral.rng_state());
    CHECK(negative.rng_state()==neutral.rng_state());
    CHECK(positive.deck(DeckKind::chance).order==before);
    CHECK(interventions(positive)==1U);
    CHECK(interventions(negative)==1U);
    CHECK(interventions(neutral)==0U);
    const auto& entry=positive.audit_history().back();
    CHECK(entry.field=="luck.movement");
    CHECK(entry.before==std::to_string(natural.dice.first)+"+"+std::to_string(natural.dice.second));
    CHECK(entry.after.starts_with("luck=100; "));
    CHECK(serialize_game(deserialize_game(serialize_game(positive)))==serialize_game(positive));
}

TEST_CASE("Intermediate luck probability is the independent uniform threshold and zero is natural","[luck]") {
    unsigned positive=0,negative=0;
    for (std::uint64_t seed=0;seed<400;++seed) {
        for (const int luck:{25,-25,0}) {
            auto g=start(enabled(),seed);
            g.advanced_set_luck(a,luck);
            DiceGenerator natural(seed), decision(seed ^ UINT64_C(0x57b349ac8e1d620f));
            const auto expected=natural.roll(6);
            const bool chosen=luck!=0 && decision.uniform_below(100)<25U;
            const auto result=g.roll_movement(a);
            CHECK(interventions(g)==(chosen?1U:0U));
            CHECK(g.rng_state()==natural.state());
            if (!chosen) CHECK(result.dice==expected);
            else if (luck>0) ++positive;
            else ++negative;
        }
    }
    CHECK(positive==negative);
    CHECK(positive>75U);
    CHECK(positive<125U);
}

TEST_CASE("Explicit and queued movement throws take precedence over enabled luck","[luck]") {
    auto g=start();
    g.advanced_set_luck(a,100);
    const auto rng=g.rng_state();
    g.advanced_set_next_throw(a,DiceRoll{1,2});
    const auto save=serialize_game(g);
    CHECK_THROWS(g.roll_movement(a,DiceRoll{2,3}));
    CHECK(serialize_game(g)==save);
    CHECK((g.roll_movement(a).dice==DiceRoll{1,2}));
    CHECK(g.rng_state()==rng);
    CHECK(interventions(g)==0U);
    CHECK_FALSE(g.player(a).next_throw);
    g.decline_landing(a);
    g.advanced_set_luck(b,-100);
    CHECK((g.roll_movement(b,DiceRoll{2,3}).dice==DiceRoll{2,3}));
    CHECK(g.rng_state()==rng);
    CHECK(interventions(g)==0U);
}

TEST_CASE("Luck scores card squares by public deck composition not next hidden card","[luck][cards]") {
    auto r=enabled();
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test receipt",CardAction::collect_bank,10000,0,{}},
         {2,"Test fee",CardAction::pay_bank,100,0,{}}}};
    bool first=false,second=false;
    for (std::uint64_t seed=0;seed<20;++seed) {
        auto g=start(r,seed);
        g.advanced_set_luck(a,100);
        const auto order=g.deck(DeckKind::chance).order;
        const auto rng=g.deck(DeckKind::chance).random.state();
        CHECK(g.roll_movement(a).position==at(7));
        CHECK(g.deck(DeckKind::chance).order==order);
        CHECK(g.deck(DeckKind::chance).random.state()==rng);
        const auto card=g.draw_card(a);
        REQUIRE(card.card);
        CHECK(card.card->id==order.front());
        first|=order.front()==1U;
        second|=order.front()==2U;
    }
    CHECK(first);
    CHECK(second);
}

TEST_CASE("Jail luck can select legal release and preserve the ordinary final-attempt rules","[luck][jail]") {
    auto r=enabled();r.free_parking_fixed_reward=10000;
    auto g=start(r);
    jail(g);
    g.advanced_set_luck(a,100);
    auto copy=deserialize_game(serialize_game(g));
    const auto roll=g.roll_movement(a);
    CHECK((roll.dice==DiceRoll{5,5}));
    CHECK_FALSE(g.player(a).jailed);
    CHECK(roll.position==at(20));
    CHECK(g.audit_history().back().field=="luck.jail");
    CHECK(copy.roll_movement(a).dice==roll.dice);
    CHECK(serialize_game(copy)==serialize_game(g));
    CHECK_FALSE(g.pending_landing()->extra_roll);
}

TEST_CASE("Luck does not bypass the compulsory third consecutive doubles rule","[luck]") {
    auto g=start();
    g.roll_movement(a,DiceRoll{2,2});(void)g.resolve_tax_landing(a,TaxChoice::flat);
    g.roll_movement(a,DiceRoll{3,3});g.resolve_no_action_landing(a);
    REQUIRE(g.consecutive_doubles()==2U);
    g.advanced_set_luck(a,-100);
    // From jail-visiting, all other reachable squares have no mandatory
    // penalty in this controlled setup. A third double is the worst outcome.
    const auto roll=g.roll_movement(a);
    CHECK(roll.dice.doubles());
    CHECK(roll.outcome==MoveOutcome::sent_to_jail);
    CHECK(g.player(a).jailed);
}

TEST_CASE("Fresh utility rent uses luck for the paying player and preserves natural consumption","[luck]") {
    auto r=enabled();r.utility_roll_mode=UtilityRollMode::fresh;
    auto base=start(r);
    base.advanced_relocate(a,at(9));
    base.roll_movement(a,DiceRoll{1,2});base.purchase_landing(a);
    REQUIRE(base.current_player()==b);
    base.advanced_relocate(b,at(9));
    auto lucky=base,unlucky=base,neutral=base,forced=base;
    lucky.advanced_set_luck(b,100);
    unlucky.advanced_set_luck(b,-100);
    forced.advanced_set_luck(b,100);
    for (auto* g:{&lucky,&unlucky,&neutral,&forced}) g->roll_movement(b,DiceRoll{1,2});
    CHECK(lucky.resolve_owned_landing(b)->amount==8);
    CHECK(unlucky.resolve_owned_landing(b)->amount==48);
    (void)neutral.resolve_owned_landing(b);
    CHECK(lucky.rng_state()==neutral.rng_state());
    CHECK(unlucky.rng_state()==neutral.rng_state());
    CHECK(lucky.audit_history().back().field=="luck.utility");
    CHECK(unlucky.audit_history().back().field=="luck.utility");
    CHECK(forced.resolve_owned_landing(b,DiceRoll{3,4})->amount==28);
    CHECK(interventions(forced)==0U);
    CHECK(forced.rng_state()==base.rng_state());
}

TEST_CASE("Active speed face and ordinary dice are jointly selected, including legal triples","[luck][speed]") {
    auto lucky=speed_game(),neutral=lucky;
    lucky.advanced_set_luck(a,100);
    const auto roll=lucky.roll_movement(a);
    (void)neutral.roll_movement(a);
    REQUIRE(roll.speed_face);
    CHECK(roll.dice.doubles());
    CHECK(roll.dice.first==static_cast<unsigned>(*roll.speed_face));
    CHECK(roll.outcome==MoveOutcome::speed_choice);
    CHECK(lucky.speed_destinations().size()==40U);
    CHECK(lucky.rng_state()==neutral.rng_state());
    CHECK(lucky.speed_rng_state()==neutral.speed_rng_state());
    auto copy=deserialize_game(serialize_game(lucky));
    CHECK(copy.choose_speed_destination(a,at(20)).position==at(20));
    CHECK(copy.resolve_no_action_landing(a).fixed.paid==10000);
    CHECK(interventions(copy)==1U);
}

TEST_CASE("Explicit Speed Die override bypasses the combined intervention without suppressing normal rolls","[luck][speed]") {
    auto g=speed_game();
    g.advanced_set_luck(a,100);
    DiceGenerator natural(g.rng_state());
    const auto speed_rng=g.speed_rng_state();
    const auto result=g.roll_movement(a,std::nullopt,SpeedFace::bus);
    CHECK(result.dice==natural.roll(6));
    CHECK(result.speed_face==SpeedFace::bus);
    CHECK(g.rng_state()==natural.state());
    CHECK(g.speed_rng_state()==speed_rng);
    CHECK(interventions(g)==0U);
}

TEST_CASE("Luck-specific RNG survives a save then reproduces subsequent interventions","[luck][save]") {
    auto r=enabled();r.snake_eyes_reward=100000;
    r.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Test receipt",CardAction::collect_bank,1,0,{}}}};
    auto g=start(r);
    g.advanced_set_luck(a,100);
    CHECK((g.roll_movement(a).dice==DiceRoll{1,1}));
    (void)g.draw_card(a);
    REQUIRE(g.current_player()==a);
    g.advanced_set_luck(a,50);
    auto other=deserialize_game(serialize_game(g));
    CHECK(g.roll_movement(a).dice==other.roll_movement(a).dice);
    CHECK(serialize_game(g)==serialize_game(other));
}

TEST_CASE("Equal joint outcomes retain ordered-pair weighting and both physical express faces","[luck][speed]") {
    auto r=enabled();
    r.speed_die_enabled=true;r.speed_die_extra_cash=0;r.starting_cash=0;r.go_salary=0;
    r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=0;r.luxury_tax=0;r.jail_fine=0;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Neutral",CardAction::collect_bank,0,0,{}}}};
    r.community_chest_deck=r.chance_deck;
    for (std::uint64_t seed=0;seed<30;++seed) {
        auto g=start(r,seed);
        g.advanced_relocate(a,at(38));
        g.roll_movement(a,DiceRoll{1,1});g.resolve_no_action_landing(a);
        g.advanced_relocate(a,at(1));
        g.advanced_set_luck(a,100);
        DiceGenerator rng(seed ^ UINT64_C(0x57b349ac8e1d620f));
        const auto index=rng.uniform_below(216);
        const auto result=g.roll_movement(a);
        CHECK(result.dice.first==index/36+1);
        CHECK(result.dice.second==(index%36)/6+1);
        CHECK(result.speed_face==static_cast<SpeedFace>(std::min(index%6+1,UINT64_C(5))));
        CHECK(interventions(g)==1U);
    }
}

TEST_CASE("Starting order remains natural even for an opted-in AI at maximum luck","[luck]") {
    auto r=enabled();
    auto profile=make_predefined_ai_profile("normal");
    profile.settings.luck_direction=LuckDirection::unlucky;
    profile.settings.luck_probability=100;
    GameState g(make_us_board(),r,{{"A",ControllerKind::predefined_ai,"normal",profile},
                                 {"B",ControllerKind::human,{}}},42);
    DiceGenerator natural(42);
    CHECK(g.roll_for_order(a).dice==natural.roll(6));
    CHECK(g.roll_for_order(b).dice==natural.roll(6));
    CHECK(g.rng_state()==natural.state());
    CHECK(interventions(g)==0U);
}

TEST_CASE("Negative luck prioritizes unaffordable opposing rent, while positive luck avoids it","[luck]") {
    auto r=enabled();
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
        {{1,"Neutral",CardAction::collect_bank,0,0,{}}}};
    r.community_chest_deck=r.chance_deck;
    auto g=start(r);
    g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    g.advanced_relocate(b,at(8));
    g.roll_movement(b,DiceRoll{1,2});g.purchase_landing(b);
    g.advanced_relocate(a,at(7));
    g.advanced_set_cash(a,0);
    auto positive=g,negative=g;
    positive.advanced_set_luck(a,100);negative.advanced_set_luck(a,-100);
    CHECK(positive.roll_movement(a).position!=at(11));
    CHECK(negative.roll_movement(a).position==at(11));
    CHECK(negative.resolve_owned_landing(a)->amount>0);
    CHECK(negative.phase()==TurnPhase::awaiting_debt);
}
