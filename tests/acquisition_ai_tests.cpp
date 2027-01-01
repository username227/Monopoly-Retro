#include "property_game/acquisition_ai.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned position){return static_cast<SpaceId>(position);}
GameState start(SetupRules r={},std::string profile="normal",bool both_ai=false,BoardDefinition board=make_us_board()) {
    return [&]{
        GameState g(std::move(board),r,{{"A",ControllerKind::predefined_ai,profile},
            {"B",both_ai?ControllerKind::predefined_ai:ControllerKind::human,
            both_ai?std::optional<std::string>{"hard"}:std::nullopt}},321);
        g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
        REQUIRE(g.current_player()==a);
        return g;
    }();
}
void land_at(GameState& g,PlayerId who,unsigned position) {
    REQUIRE(g.current_player()==who);
    REQUIRE(g.phase()==TurnPhase::awaiting_roll);
    g.advanced_relocate(who,at((position+37U)%40U));
    g.roll_movement(who,DiceRoll{1,2});
    REQUIRE(g.phase()==TurnPhase::awaiting_landing);
    REQUIRE(g.pending_landing()->space==at(position));
}
void buy_at(GameState& g,PlayerId who,unsigned position) {
    land_at(g,who,position);
    g.purchase_landing(who,g.preview_purchase(who));
}
void park(GameState& g,PlayerId who) {
    land_at(g,who,20);
    g.resolve_no_action_landing(who);
}
AcquisitionOpportunity example() {
    AcquisitionOpportunity f{};
    f.space=at(9);f.group=GroupId::light_blue;f.list_price=120;f.cash=1500;
    f.standalone_rent=8;f.go_salary=200;f.tax_and_jail_buffer=200;
    f.group_size=3;f.offered_price=120;f.cash_after=1380;
    return f;
}
AcquisitionEvaluation evaluate(const AcquisitionOpportunity& f,std::string_view profile="normal") {
    const auto p=make_predefined_ai_profile(profile);
    return evaluate_acquisition(f,p.personality,p.settings);
}
void conserved(const GameState& g) {
    if(!g.bank().cash_reserve) return;
    Money sum=*g.bank().cash_reserve+g.bank().parking_escrow;
    for(const auto& p:g.players()) sum=checked_add(sum,p.cash);
    REQUIRE(sum==*g.rules().bank_budget);
}
}

TEST_CASE("AI valuation favors preferences group completion and blocking without hidden information","[ai][acquisition]") {
    auto f=example();
    auto p=make_predefined_ai_profile("normal");
    p.personality.preferences={GroupId::light_blue,GroupId::pink};
    const auto preferred=evaluate_acquisition(f,p.personality,p.settings);
    p.personality.preferences={GroupId::pink,GroupId::light_blue};
    const auto lower=evaluate_acquisition(f,p.personality,p.settings);
    p.personality.preferences={GroupId::pink};
    const auto omitted=evaluate_acquisition(f,p.personality,p.settings);
    CHECK(preferred.strategic_value>lower.strategic_value);
    CHECK(lower.strategic_value>omitted.strategic_value);
    CHECK(preferred.acceptable);
    CHECK_FALSE(omitted.acceptable);
    const auto baseline=evaluate(f);
    f.own_group_count=1;
    const auto progress=evaluate(f);
    f.own_group_count=2;
    const auto complete=evaluate(f);
    CHECK(progress.strategic_value>baseline.strategic_value);
    CHECK(complete.strategic_value>progress.strategic_value);
    f.own_group_count=0;f.largest_opponent_group_count=2;
    CHECK(evaluate(f).strategic_value>baseline.strategic_value);
    CHECK(evaluate(f,"hard").strategic_value>evaluate(f,"easy").strategic_value);
    f.largest_opponent_group_count=0;
    CHECK_FALSE(evaluate(f,"stupid").acceptable);
    // With a fourth railroad, the last title gets the same completion premium.
    f.group=GroupId::railroad;f.group_size=4;f.own_group_count=2;
    const auto three=evaluate(f);
    f.own_group_count=3;
    CHECK(evaluate(f).strategic_value>three.strategic_value);
}

TEST_CASE("Risk-aware reserves limit purchases and identical acquisition bids","[ai][acquisition]") {
    auto f=example();f.cash=250;f.cash_after=130;
    CHECK(evaluate(f,"easy").acceptable);
    CHECK(evaluate(f,"normal").acceptable);
    CHECK(evaluate(f,"hard").acceptable);
    CHECK(evaluate(f,"normal").cash_reserve<evaluate(f,"easy").cash_reserve);
    f.cash=800;f.cash_after=680;f.peak_opponent_rent=2000;f.expected_next_roll_rent=900;
    CHECK(evaluate(f,"hard").cash_reserve==900);
    CHECK_FALSE(evaluate(f,"hard").acceptable);
    CHECK(evaluate(f,"easy").acceptable);
    f.liquid_collateral=1000;
    CHECK(evaluate(f,"hard").cash_reserve==675);
    CHECK(evaluate(f,"hard").acceptable);
    f.liquid_collateral=0;f.cash=1500;f.cash_after=1380;
    f.peak_opponent_rent=0;f.expected_next_roll_rent=0;
    const auto baseline=evaluate(f);
    f.offered_price=baseline.maximum_price;
    f.cash_after=f.cash-*f.offered_price;
    CHECK(evaluate(f).acceptable);
    ++*f.offered_price;--*f.cash_after;
    CHECK_FALSE(evaluate(f).acceptable);
    f.offered_price=120;f.cash_after=1380;f.redistribution_loss=200;
    CHECK_FALSE(evaluate(f).acceptable);
    f.redistribution_loss=0;f.cash_after.reset();
    CHECK_FALSE(evaluate(f).acceptable);
}

TEST_CASE("AI acquisition arithmetic saturates without overflowing extreme custom values","[ai][acquisition]") {
    const auto max=std::numeric_limits<Money>::max();
    auto f=example();
    f.list_price=max;f.cash=max;f.standalone_rent=max;f.peak_opponent_rent=max;
    f.expected_next_roll_rent=max;f.go_salary=max;f.tax_and_jail_buffer=max;
    f.offered_price=max;f.cash_after=0;f.own_group_count=2;
    const auto e=evaluate(f,"hard");
    CHECK(e.strategic_value==max);
    CHECK(e.cash_reserve==max);
    CHECK(e.maximum_price==0);
    CHECK_FALSE(e.acceptable);
    f.group_size=0;
    CHECK_THROWS_AS(evaluate(f),std::invalid_argument);
    f=example();f.cash=0;f.list_price=0;f.standalone_rent=0;f.offered_price=0;f.cash_after=0;
    CHECK(evaluate(f).acceptable); // a free deed need not worsen an existing reserve shortfall
}

TEST_CASE("AI acquisition executes a confirmed legal purchase without changing random streams","[ai][acquisition][save]") {
    SetupRules r;r.bank_budget=4000;
    auto g=start(r);
    CHECK_FALSE(step_ai_acquisition(g));
    g.roll_movement(a,DiceRoll{1,2});
    const auto before=serialize_game(g);
    const auto opportunity=acquisition_opportunity(g);
    REQUIRE(opportunity);
    CHECK(opportunity->space==at(3));
    CHECK(opportunity->offered_price==60);
    CHECK(opportunity->cash_after==1440);
    const RuleBasedAcquisitionPolicy policy;
    REQUIRE(choose_ai_action(g,policy));
    CHECK(choose_ai_action(g,policy)->kind==DecisionKind::purchase);
    CHECK(serialize_game(g)==before);
    auto restored=deserialize_game(before);
    REQUIRE(step_ai_acquisition(g));
    REQUIRE(step_ai_acquisition(restored));
    CHECK(serialize_game(g)==serialize_game(restored));
    CHECK(g.property(at(3)).owner==a);
    CHECK(g.player(a).cash==1440);
    CHECK(g.bank().cash_reserve==1060);
    conserved(g);
    g.roll_movement(b,DiceRoll{1,4}); // human at unowned railroad
    const auto human=serialize_game(g);
    CHECK_FALSE(step_ai_acquisition(g));
    CHECK(serialize_game(g)==human);
}

TEST_CASE("AI respects first circuit insufficient cash and disabled auctions","[ai][acquisition]") {
    SetupRules r;r.first_circuit_required=true;r.auctions_enabled=false;
    auto g=start(r);
    g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(acquisition_opportunity(g));
    CHECK_FALSE(acquisition_opportunity(g)->cash_after);
    REQUIRE(step_ai_acquisition(g));
    CHECK_FALSE(g.property(at(3)).owner);
    CHECK(g.phase()==TurnPhase::awaiting_roll);
    r.first_circuit_required=false;r.starting_cash=50;
    auto poor=start(r);
    poor.roll_movement(a,DiceRoll{1,2});
    REQUIRE(step_ai_acquisition(poor));
    CHECK_FALSE(poor.property(at(3)).owner);
    CHECK(poor.player(a).cash==50);
}

TEST_CASE("Auction AI accepts minimum bids within its ceiling and passes above it","[ai][acquisition][auction]") {
    SetupRules r;r.bank_budget=4000;r.auction_opening=10;r.auction_increment=5;
    auto g=start(r);
    g.roll_movement(a,DiceRoll{1,2});
    g.decline_landing(a);
    REQUIRE(g.auction());
    auto f=*acquisition_opportunity(g);
    const auto ceiling=evaluate(f).maximum_price;
    REQUIRE(ceiling>=10);
    const auto first=step_ai_acquisition(g);
    REQUIRE(first);
    CHECK(first->kind==DecisionKind::auction_minimum_bid);
    CHECK(first->amount==10);
    CHECK(g.player(a).cash==1500); // bid reservation not payment
    REQUIRE(decision_context(g)->actor==b);
    CHECK_FALSE(step_ai_acquisition(g));
    g.bid(b,ceiling);
    REQUIRE(decision_context(g)->actor==a);
    REQUIRE(step_ai_acquisition(g));
    CHECK(g.property(at(3)).owner==b);
    CHECK(g.player(a).cash==1500);
    CHECK(g.player(b).cash==1500-ceiling);
    conserved(g);

    auto win=start(r);
    win.roll_movement(a,DiceRoll{1,2});win.decline_landing(a);
    REQUIRE(step_ai_acquisition(win));
    win.pass_auction(b);
    CHECK(win.property(at(3)).owner==a);
    CHECK(win.player(a).cash==1490);
    conserved(win);
}

TEST_CASE("AI valuation uses the acting bidder rather than the landing player","[ai][acquisition][auction]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auction_opening=10;
    auto g=start(r,"normal",true);
    g.advanced_set_cash(a,15);
    g.roll_movement(a,DiceRoll{1,2});
    REQUIRE(step_ai_acquisition(g)); // unaffordable landing
    REQUIRE(step_ai_acquisition(g)); // a passes as low cash
    REQUIRE(g.current_player()==a);
    REQUIRE(decision_context(g)->actor==b);
    const auto f=acquisition_opportunity(g);
    REQUIRE(f);
    CHECK(f->cash==1500);
    REQUIRE(step_ai_acquisition(g));
    CHECK(g.property(at(3)).owner==b);
    CHECK(g.player(b).cash==1490);
    CHECK(g.player(a).cash==15);
}

TEST_CASE("Group facts count title ownership and distinguish completion from blocking","[ai][acquisition]") {
    SetupRules r;r.advanced_controls_enabled=true;
    auto g=start(r);
    buy_at(g,a,6);park(g,b);buy_at(g,a,8);park(g,b);land_at(g,a,9);
    const auto completion=acquisition_opportunity(g);
    REQUIRE(completion);
    CHECK(completion->own_group_count==2U);
    CHECK(completion->largest_opponent_group_count==0U);
    auto h=start(r);
    park(h,a);buy_at(h,b,6);park(h,a);buy_at(h,b,8);
    auto poor_game=h;poor_game.advanced_set_cash(b,0);land_at(poor_game,a,9);
    land_at(h,a,9);
    const auto block=acquisition_opportunity(h);
    REQUIRE(block);
    CHECK(block->own_group_count==0U);
    CHECK(block->largest_opponent_group_count==2U);
    CHECK(block->blocking_base_rent>0);
    CHECK(block->blocking_development_rent>0);
    const auto poor=acquisition_opportunity(poor_game);
    REQUIRE(poor);
    CHECK(poor->blocking_development_rent==0);
    CHECK(evaluate(*completion).strategic_value>evaluate(*poor).strategic_value);
    CHECK(evaluate(*block).strategic_value>evaluate(*poor).strategic_value);
}

TEST_CASE("Opponent developed rent affects AI risk and mortgage removes exposure","[ai][acquisition]") {
    SetupRules r;r.advanced_controls_enabled=true;r.require_complete_group=false;r.jailed_receive_rent=false;
    r.starting_cash=5000;
    auto g=start(r,"hard");
    park(g,a);buy_at(g,b,9);
    park(g,a);
    // B owns Connecticut; build a hotel, then finish turn.
    for(unsigned n=0;n<5U;++n) g.build(b,at(9),g.preview_build(b,at(9)));
    park(g,b);
    g.advanced_set_cash(a,350);
    land_at(g,a,3); // Connecticut 6 squares ahead
    const auto danger=acquisition_opportunity(g);
    REQUIRE(danger);
    CHECK(danger->peak_opponent_rent==600);
    CHECK(danger->expected_next_roll_rent==83); // 5/36 * 600
    CHECK(g.quote_ordinary_rent(at(9),7)==600);
    CHECK(danger->reachable_peak_rent==600);
    CHECK(evaluate(*danger,"hard").cash_reserve==300);
    REQUIRE(choose_ai_action(g,RuleBasedAcquisitionPolicy{}));
    CHECK(choose_ai_action(g,RuleBasedAcquisitionPolicy{})->kind==DecisionKind::decline_purchase);
    // Recreate a game where the same deed is mortgaged instead of developed.
    auto mortgaged=start(r,"hard");
    park(mortgaged,a);buy_at(mortgaged,b,9);park(mortgaged,a);
    mortgaged.mortgage(b,at(9));park(mortgaged,b);
    mortgaged.advanced_set_cash(a,350);land_at(mortgaged,a,3);
    auto safe=acquisition_opportunity(mortgaged);
    REQUIRE(safe);
    CHECK(safe->peak_opponent_rent==0);
    CHECK(safe->expected_next_roll_rent==0);
    CHECK(evaluate(*safe,"hard").cash_reserve<evaluate(*danger,"hard").cash_reserve);
    REQUIRE(choose_ai_action(mortgaged,RuleBasedAcquisitionPolicy{}));
    CHECK(choose_ai_action(mortgaged,RuleBasedAcquisitionPolicy{})->kind==DecisionKind::purchase);
}

TEST_CASE("Acquisition previews charge lost development value but not moved units","[ai][acquisition][redistribution]") {
    SetupRules r;r.advanced_controls_enabled=true;r.require_complete_group=false;r.hotel_limit=1;
    r.house_limit=4;r.bank_budget=4000;
    auto g=start(r);
    buy_at(g,a,6);park(g,b);
    for(unsigned n=0;n<5U;++n) g.build(a,at(6),g.preview_build(a,at(6)));
    land_at(g,a,8);
    const auto preview=g.preview_purchase(a);
    REQUIRE(preview.development.refund_paid==25);
    const auto facts=acquisition_opportunity(g);
    REQUIRE(facts);
    CHECK(facts->redistribution_loss==25);
    CHECK(facts->cash_after==preview.cash_after);
    REQUIRE(step_ai_acquisition(g));
    CHECK(g.property(at(8)).owner==a);
    CHECK(g.property(at(6)).development_costs.size()==2U);
    CHECK(g.property(at(8)).development_costs.size()==2U);
    conserved(g);
    r.house_limit=0;
    auto no_loss=start(r);
    buy_at(no_loss,a,6);park(no_loss,b);
    for(unsigned n=0;n<5U;++n) no_loss.build(a,at(6),no_loss.preview_build(a,at(6)));
    land_at(no_loss,a,8);
    REQUIRE(acquisition_opportunity(no_loss));
    CHECK(acquisition_opportunity(no_loss)->redistribution_loss==0);
    REQUIRE(step_ai_acquisition(no_loss));
    CHECK(no_loss.property(at(6)).development_costs.size()+no_loss.property(at(8)).development_costs.size()==5U);
}

TEST_CASE("Two AI bidders terminate at legal finite ceilings and restore identically","[ai][acquisition][auction]") {
    SetupRules r;r.bank_budget=4000;
    auto g=start(r,"normal",true);
    g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    auto restored=deserialize_game(serialize_game(g));
    unsigned choices=0;
    while(g.auction() && choices<300U) {
        REQUIRE(step_ai_acquisition(g));
        REQUIRE(step_ai_acquisition(restored));
        CHECK(serialize_game(g)==serialize_game(restored));
        ++choices;
    }
    REQUIRE_FALSE(g.auction());
    REQUIRE(g.property(at(3)).owner);
    CHECK(choices<300U);
    CHECK(choices>1U);
    conserved(g);
}


TEST_CASE("Acquisition rent exposure honors the jailed owner's rent permission","[ai][acquisition]") {
    SetupRules r;r.advanced_controls_enabled=true;r.starting_cash=5000;r.require_complete_group=false;
    r.jailed_receive_rent=false;
    SECTION("No jailed rent") { r.jailed_receive_rent=false; }
    SECTION("Ordinary jailed rent") { r.jailed_receive_rent=true; }
    auto g=start(r);
    park(g,a);buy_at(g,b,9);park(g,a);
    for(unsigned n=0;n<5U;++n) g.build(b,at(9),g.preview_build(b,at(9)));
    g.advanced_relocate(b,at(27));g.roll_movement(b,DiceRoll{1,2});
    land_at(g,a,3);
    const auto f=acquisition_opportunity(g);
    REQUIRE(f);
    CHECK(f->peak_opponent_rent==(r.jailed_receive_rent?600:0));
    CHECK(f->expected_next_roll_rent==(r.jailed_receive_rent?83:0));
}

TEST_CASE("Acquisition utility risk uses the configured utility rent dice","[ai][acquisition]") {
    SetupRules r;r.advanced_controls_enabled=true;
    SECTION("Movement dice") { r.utility_roll_mode=UtilityRollMode::movement; }
    SECTION("Fresh dice") { r.utility_roll_mode=UtilityRollMode::fresh; }
    auto g=start(r);
    park(g,a);buy_at(g,b,12);land_at(g,a,3);
    const auto before=serialize_game(g);
    const auto f=acquisition_opportunity(g);
    REQUIRE(f);
    CHECK(f->peak_opponent_rent==48);
    CHECK(f->expected_next_roll_rent==(r.utility_roll_mode==UtilityRollMode::fresh?3:4));
    CHECK(g.quote_ordinary_rent(at(12),9)==36);
    CHECK(serialize_game(g)==before);
}

TEST_CASE("Contested auction AI uses a funded strategic raise above the minimum","[ai][acquisition][auction]") {
    SetupRules rules;rules.auction_opening=10;rules.auction_increment=1;
    auto g=start(rules);g.roll_movement(a,DiceRoll{1,2});g.decline_landing(a);
    REQUIRE(step_ai_acquisition(g));g.bid(b,15);
    const auto minimum=*g.minimum_bid();const auto f=*acquisition_opportunity(g);
    const auto ceiling=evaluate(f).maximum_price;
    auto restored=deserialize_game(serialize_game(g));
    const auto action=step_ai_acquisition(g);REQUIRE(action);REQUIRE(action->amount);
    CHECK(*action->amount>minimum);CHECK(*action->amount<=ceiling);
    CHECK(step_ai_acquisition(restored)==action);
    CHECK(serialize_game(g)==serialize_game(restored));
}

TEST_CASE("AI mortgages low-cost collateral to buy ordinary unowned property","[ai][acquisition][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.bank_budget=5000;r.auctions_enabled=false;
    auto g=start(r);
    buy_at(g,a,1);park(g,b);buy_at(g,a,6);park(g,b);
    g.advanced_set_cash(a,140);
    land_at(g,a,16);
    REQUIRE_FALSE(g.can_purchase_landing(a));
    auto restored=deserialize_game(serialize_game(g));
    const auto action=step_ai_acquisition(g);
    REQUIRE(action);CHECK(action->kind==DecisionKind::purchase);
    CHECK(g.property(at(16)).owner==a);
    CHECK(g.property(at(1)).mortgage_principal==30);
    CHECK(g.property(at(6)).mortgage_principal==50);
    CHECK(g.player(a).cash==40);
    CHECK(step_ai_acquisition(restored)==action);
    CHECK(serialize_game(g)==serialize_game(restored));
    conserved(g);
}

TEST_CASE("AI prefers to mortgage an isolated deed rather than its established monopoly","[ai][acquisition][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auctions_enabled=false;
    auto g=start(r,"hard");
    buy_at(g,a,1);park(g,b);buy_at(g,a,3);park(g,b);
    buy_at(g,a,6);park(g,b);buy_at(g,a,16);park(g,b);buy_at(g,a,18);park(g,b);
    g.advanced_set_cash(a,185);land_at(g,a,19);
    REQUIRE_FALSE(g.can_purchase_landing(a));
    REQUIRE(step_ai_acquisition(g));
    CHECK(g.property(at(19)).owner==a);
    CHECK(g.property(at(6)).mortgage_principal==50);
    for(const auto pos:{1U,3U,16U,18U}) CHECK_FALSE(g.property(at(pos)).mortgage_principal);
}

TEST_CASE("AI leaves collateral untouched when mortgages cannot fund a safe acquisition","[ai][acquisition][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auctions_enabled=false;r.bank_budget=5000;
    auto g=start(r);
    buy_at(g,a,1);park(g,b);
    g.advanced_set_cash(a,80);land_at(g,a,16);
    const auto chosen=step_ai_acquisition(g);REQUIRE(chosen);
    CHECK(chosen->kind==DecisionKind::decline_purchase);
    CHECK_FALSE(g.property(at(16)).owner);
    CHECK_FALSE(g.property(at(1)).mortgage_principal);
    CHECK(g.player(a).cash==80);
    conserved(g);
}

TEST_CASE("AI may fund an actual property auction bid with a mortgage","[ai][acquisition][auction][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auction_opening=100;r.bank_budget=5000;
    auto g=start(r);
    buy_at(g,a,6);park(g,b);
    g.advanced_set_cash(a,95);land_at(g,a,16);g.decline_landing(a);
    const auto action=step_ai_acquisition(g);REQUIRE(action);
    CHECK(action->kind==DecisionKind::auction_minimum_bid);
    CHECK(action->amount==100);
    CHECK(g.property(at(6)).mortgage_principal==50);
    g.pass_auction(b);
    CHECK(g.property(at(16)).owner==a);
    CHECK(g.player(a).cash==45);
    conserved(g);
}

TEST_CASE("AI declines rather than sacrificing high-value rent for a marginal purchase","[ai][acquisition][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auctions_enabled=false;
    auto g=start(r);
    buy_at(g,a,5);park(g,b);buy_at(g,a,15);park(g,b);buy_at(g,a,25);park(g,b);
    g.advanced_set_cash(a,100);land_at(g,a,6);
    // One railroad could fund the purchase, but the portfolio rent loss
    // outweighs the value of this isolated street.
    const auto action=step_ai_acquisition(g);REQUIRE(action);
    CHECK(action->kind==DecisionKind::decline_purchase);
    for(const auto pos:{5U,15U,25U}) CHECK_FALSE(g.property(at(pos)).mortgage_principal);
    CHECK(g.player(a).cash==100);
}

TEST_CASE("AI never mortgages collateral when an ordinary purchase is already acceptable","[ai][acquisition][mortgage]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auctions_enabled=false;
    auto g=start(r);
    buy_at(g,a,1);park(g,b);land_at(g,a,16);
    REQUIRE(step_ai_acquisition(g));
    CHECK(g.property(at(16)).owner==a);
    CHECK_FALSE(g.property(at(1)).mortgage_principal);
}

TEST_CASE("A wealthy opponent's imminent street monopoly justifies defensive mortgage funding","[ai][acquisition][mortgage][blocking]") {
    SetupRules r;r.advanced_controls_enabled=true;r.auctions_enabled=false;
    auto g=start(r);
    buy_at(g,a,5);buy_at(g,b,16);park(g,a);buy_at(g,b,18);
    g.advanced_set_cash(a,120);g.advanced_set_cash(b,2000);
    auto poor=g;poor.advanced_set_cash(b,0);land_at(poor,a,19);
    land_at(g,a,19);
    const auto threat=acquisition_opportunity(g);REQUIRE(threat);
    CHECK(threat->largest_opponent_group_count==2);
    CHECK(threat->blocking_base_rent>0);
    CHECK(threat->blocking_development_rent>0);
    const auto less=acquisition_opportunity(poor);REQUIRE(less);
    CHECK(less->blocking_development_rent==0);
    CHECK(evaluate(*threat).strategic_value>evaluate(*less).strategic_value);
    const auto defended=step_ai_acquisition(g);REQUIRE(defended);
    CHECK(defended->kind==DecisionKind::purchase);
    CHECK(g.property(at(19)).owner==a);
    CHECK(g.property(at(5)).mortgage_principal==100);
    CHECK(g.player(a).cash==20);
    const auto declined=step_ai_acquisition(poor);REQUIRE(declined);
    CHECK(declined->kind==DecisionKind::decline_purchase);
    CHECK_FALSE(poor.property(at(5)).mortgage_principal);
}

TEST_CASE("Defensive spending cannot remove immediate rent safety or invent construction threats","[ai][acquisition][blocking]") {
    auto f=example();f.largest_opponent_group_count=2;
    f.blocking_base_rent=10;f.blocking_development_rent=200;
    f.cash=140;f.cash_after=20;f.expected_next_roll_rent=300;f.reachable_peak_rent=500;
    CHECK_FALSE(evaluate(f,"hard").acceptable);
    f.expected_next_roll_rent=0;f.reachable_peak_rent=0;
    CHECK(evaluate(f,"hard").acceptable);
    f.wealth_horizon=true;
    CHECK_FALSE(evaluate(f,"hard").acceptable); // no long-term defensive reserve concession
    SetupRules r;r.advanced_controls_enabled=true;r.require_complete_group=false;
    auto g=start(r);
    park(g,a);buy_at(g,b,16);park(g,a);buy_at(g,b,18);land_at(g,a,19);
    const auto relaxed=acquisition_opportunity(g);REQUIRE(relaxed);
    CHECK(relaxed->blocking_base_rent>0);
    CHECK(relaxed->blocking_development_rent==0);
}
