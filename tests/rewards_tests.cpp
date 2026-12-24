#include "property_game/game_state.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned n) { return static_cast<SpaceId>(n); }
GameState start(SetupRules r) {
    r.advanced_controls_enabled=true;
    GameState g(make_us_board(),r,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},123);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,2});
    return g;
}
MovementResult land(GameState& g,PlayerId id,unsigned destination,DiceRoll dice={1,2}) {
    g.advanced_relocate(id,at((destination+40U-dice.total())%40U));
    return g.roll_movement(id,dice);
}
void balance(const GameState& g) {
    if (g.rules().bank_budget)
        CHECK(*g.bank().cash_reserve+g.bank().parking_escrow+g.player(a).cash+g.player(b).cash==*g.rules().bank_budget);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}
}
TEST_CASE("Parking fixed payout and tax jackpot operate independently in all four combinations","[rewards]") {
    for (const bool fixed : {false,true}) for (const bool jackpot : {false,true}) {
        CAPTURE(fixed,jackpot);
        SetupRules r;
        r.bank_budget=4000; r.income_tax_mode=IncomeTaxMode::flat; r.income_flat=200; r.luxury_tax=75;
        if (fixed) r.free_parking_fixed_reward=100;
        r.free_parking_tax_jackpot=jackpot;
        auto g=start(r);
        land(g,a,4); (void)g.resolve_tax_landing(a);
        land(g,b,38); (void)g.resolve_tax_landing(b);
        CHECK(g.bank().parking_escrow==(jackpot?275:0));
        balance(g);
        land(g,a,20);
        auto restored=deserialize_game(serialize_game(g));
        const auto payout=g.resolve_no_action_landing(a);
        CHECK(payout.fixed.paid==(fixed?100:0));
        CHECK(payout.fixed.shortfall==0);
        CHECK(payout.jackpot_paid==(jackpot?275:0));
        CHECK(g.bank().parking_escrow==0);
        CHECK(g.player(a).cash==1300+(fixed?100:0)+(jackpot?275:0));
        CHECK(g.player_statistics(a).parking_fixed_received==payout.fixed.paid);
        CHECK(g.player_statistics(a).parking_jackpot_received==payout.jackpot_paid);
        (void)restored.resolve_no_action_landing(a);
        CHECK(serialize_game(restored)==serialize_game(g));
        CHECK_THROWS_AS(g.resolve_no_action_landing(a),std::logic_error);
        land(g,b,20);
        CHECK(g.resolve_no_action_landing(b).jackpot_paid==0);
        balance(g);
    }
}
TEST_CASE("Escrow remains funded independently of fixed payment shortfall","[rewards]") {
    SetupRules r; r.bank_budget=3000; r.income_tax_mode=IncomeTaxMode::flat;
    r.free_parking_tax_jackpot=true; r.free_parking_fixed_reward=500;
    auto g=start(r);
    land(g,a,4); (void)g.resolve_tax_landing(a);
    REQUIRE(g.bank().cash_reserve==0);
    land(g,b,20);
    const auto result=g.resolve_no_action_landing(b);
    CHECK(result.jackpot_paid==200);
    CHECK((result.fixed==RewardPayment{0,500}));
    CHECK(g.player_statistics(b).bank_shortfall==500);
    CHECK(g.player(b).cash==1700);
    balance(g);
}
TEST_CASE("Partial bankruptcy contributes actual tax proceeds only","[rewards][debt]") {
    SetupRules r; r.starting_cash=100; r.bank_budget=200; r.income_tax_mode=IncomeTaxMode::flat;
    r.free_parking_tax_jackpot=true; r.continue_with_sole_survivor=true;
    auto g=start(r);
    land(g,a,4); (void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    CHECK(g.bank().parking_escrow==0);
    g=deserialize_game(serialize_game(g));
    g.declare_bankruptcy(a,g.preview_bankruptcy(a));
    CHECK(g.bank().parking_escrow==100);
    CHECK(g.player_statistics(a).taxes_paid==100);
    CHECK(g.last_debt_settlement()->written_off==100);
    land(g,b,20);
    CHECK(g.resolve_no_action_landing(b).jackpot_paid==100);
    balance(g);
}
TEST_CASE("Non-tax payments do not fund Free Parking","[rewards]") {
    SetupRules r; r.free_parking_tax_jackpot=true; r.bank_budget=4000;
    r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test charge",CardAction::pay_bank,50,0,{}}}};
    auto g=start(r);
    land(g,a,3); g.purchase_landing(a,g.preview_purchase(a));
    land(g,b,7); (void)g.draw_card(b);
    land(g,a,30); // sent to jail, no landing resolution
    land(g,b,20); CHECK(g.resolve_no_action_landing(b).jackpot_paid==0);
    (void)g.pay_jail_fine(a);
    CHECK(g.bank().parking_escrow==0);
    balance(g);
}
TEST_CASE("Exact GO arrival and snake eyes have separate payout and shortfall accounting","[rewards]") {
    SetupRules r; r.go_landing_bonus=true; r.snake_eyes_reward=500; r.bank_budget=3450;
    auto g=start(r);
    const auto m=land(g,a,0,{1,1});
    CHECK(m.salary_paid==200);
    CHECK((m.go_bonus==RewardPayment{200,0}));
    CHECK((m.snake_eyes_bonus==RewardPayment{50,450}));
    CHECK(g.player_statistics(a).salary_received==200);
    CHECK(g.player_statistics(a).go_bonus_received==200);
    CHECK(g.player_statistics(a).snake_eyes_received==50);
    CHECK(g.player_statistics(a).bank_shortfall==450);
    g.resolve_no_action_landing(a);
    balance(g);
}
TEST_CASE("Passing GO does not give an exact-landing bonus and third doubles do not pay snake eyes","[rewards]") {
    SetupRules r; r.go_landing_bonus=true; r.snake_eyes_reward=500;
    auto g=start(r);
    const auto first=land(g,a,1,{1,1});
    CHECK(first.salary_paid==200);
    CHECK(first.go_bonus.paid==0);
    CHECK(first.snake_eyes_bonus.paid==500);
    g.purchase_landing(a,g.preview_purchase(a));
    const auto second=land(g,a,20,{1,1});
    CHECK(second.snake_eyes_bonus.paid==500);
    g.resolve_no_action_landing(a);
    const auto third=g.roll_movement(a,DiceRoll{1,1});
    CHECK(third.outcome==MoveOutcome::sent_to_jail);
    CHECK(third.snake_eyes_bonus.paid==0);
    land(g,b,20); g.resolve_no_action_landing(b);
    const auto release=g.roll_movement(a,DiceRoll{1,1});
    CHECK(release.snake_eyes_bonus.paid==0);
    CHECK(g.player_statistics(a).snake_eyes_received==1000);
    balance(g);
}
TEST_CASE("Card movement bonus honors forward salary permission and excludes backward arrivals","[rewards][cards]") {
    for (const auto action : {CardAction::forward,CardAction::backward}) for (const bool salary : {false,true}) {
        SetupRules r; r.go_landing_bonus=true;
        const bool forward=action==CardAction::forward;
        r.chance_deck={CardEdition::custom,ShuffleMode::cycle,
            {{1,"Test movement",action,forward?0:7,0,forward?std::optional<SpaceId>{at(0)}:std::nullopt,salary}}};
        auto g=start(r);
        land(g,a,7);
        const auto draw=g.draw_card(a);
        CHECK(g.player(a).location==at(0));
        CHECK(draw.bank_paid==(forward&&salary?200:0));
        CHECK(draw.go_bonus.paid==(forward&&salary?200:0));
        CHECK(g.player(a).cash==(forward&&salary?1900:1500));
        balance(g);
        g.resolve_no_action_landing(a);
        balance(g);
    }
}
TEST_CASE("Overflowing a reward leaves the entire pre-roll state intact","[rewards]") {
    SetupRules r; r.snake_eyes_reward=std::numeric_limits<Money>::max();
    auto g=start(r);
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.roll_movement(a,DiceRoll{1,1}),std::overflow_error);
    CHECK(serialize_game(g)==before);
}
TEST_CASE("Deferred tax settlement after mortgage funding contributes once","[rewards][debt]") {
    SetupRules r; r.starting_cash=100; r.bank_budget=500;
    r.free_parking_tax_jackpot=true; r.income_tax_mode=IncomeTaxMode::flat; r.income_flat=60;
    auto g=start(r);
    land(g,a,3); g.purchase_landing(a,g.preview_purchase(a));
    land(g,b,20); g.resolve_no_action_landing(b);
    land(g,a,4); (void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    CHECK(g.bank().parking_escrow==0);
    g.mortgage(a,at(3));
    g.pay_pending_debt(a);
    CHECK(g.bank().parking_escrow==60);
    CHECK(g.player_statistics(a).taxes_paid==60);
    land(g,b,20); CHECK(g.resolve_no_action_landing(b).jackpot_paid==60);
    balance(g);
}
TEST_CASE("Order and fresh utility rolls of snake eyes do not earn a reward","[rewards]") {
    SetupRules r; r.snake_eyes_reward=500; r.utility_roll_mode=UtilityRollMode::fresh;
    r.advanced_controls_enabled=true;
    GameState g(make_us_board(),r,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},123);
    g.roll_for_order(a,DiceRoll{5,6});
    g.roll_for_order(b,DiceRoll{1,1});
    CHECK(g.player(b).cash==1500);
    land(g,a,12); g.purchase_landing(a,g.preview_purchase(a));
    land(g,b,12); (void)g.resolve_owned_landing(b,DiceRoll{1,1});
    CHECK(g.player_statistics(b).snake_eyes_received==0);
    CHECK(g.player(b).cash==1492);
    balance(g);
}
TEST_CASE("Fixed parking overflow leaves pending landing and escrow intact","[rewards]") {
    SetupRules r; r.free_parking_fixed_reward=std::numeric_limits<Money>::max(); r.free_parking_tax_jackpot=true;
    r.income_tax_mode=IncomeTaxMode::flat;
    auto g=start(r);
    land(g,a,4); (void)g.resolve_tax_landing(a);
    land(g,b,20);
    const auto before=serialize_game(g);
    CHECK_THROWS_AS(g.resolve_no_action_landing(b),std::overflow_error);
    CHECK(serialize_game(g)==before);
}
