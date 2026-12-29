#include "property_game/acquisition_ai.hpp"
#include "property_game/finance_ai.hpp"
#include "property_game/save_game.hpp"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <limits>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned pos){return static_cast<SpaceId>(pos);}
using D=DecisionKind;

GameState start(SetupRules r={},BoardDefinition board=make_us_board(),
                std::string profile="normal",bool second_ai=false) {
    r.advanced_controls_enabled=true;
    r.go_salary=0;
    GameState g(std::move(board),r,{{"A",ControllerKind::predefined_ai,profile},
        {"B",second_ai?ControllerKind::predefined_ai:ControllerKind::human,
        second_ai?std::optional<std::string>{"hard"}:std::nullopt}},432);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    REQUIRE(g.current_player()==a);
    return g;
}
void land(GameState& g,PlayerId actor,unsigned pos) {
    REQUIRE(g.phase()==TurnPhase::awaiting_roll);
    REQUIRE(g.current_player()==actor);
    g.advanced_relocate(actor,at((pos+37U)%40U));
    REQUIRE(g.roll_movement(actor,DiceRoll{1,2}).outcome==MoveOutcome::landed);
    REQUIRE(g.pending_landing()->space==at(pos));
}
void park(GameState& g,PlayerId actor) {
    land(g,actor,20);g.resolve_no_action_landing(actor);
}
void buy(GameState& g,PlayerId actor,unsigned pos) {
    land(g,actor,pos);g.purchase_landing(actor,g.preview_purchase(actor));
}
void own(GameState& g,unsigned pos) {
    buy(g,a,pos);park(g,b);
}
void build(GameState& g,unsigned pos,std::size_t n) {
    for(std::size_t i=0;i<n;++i)g.build(a,at(pos),g.preview_build(a,at(pos)));
}
std::size_t level(const GameState& g,unsigned pos) {return g.property(at(pos)).development_costs.size();}
SetupRules tax_rules(Money amount) {
    SetupRules r;
    r.income_tax_mode=IncomeTaxMode::flat;
    r.income_flat=amount;
    r.require_complete_group=false;
    r.require_even_building=false;
    r.bankruptcy_auctions_enabled=false;
    return r;
}
void tax_debt(GameState& g,Money cash=0) {
    g.advanced_set_cash(a,cash);land(g,a,4);
    (void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    REQUIRE(g.pending_debt()->payer==a);
}
void reserve(GameState& g,Money bank) {
    auto r=g.rules();
    r.bank_budget=bank+g.player(a).cash+g.player(b).cash+g.bank().parking_escrow;
    g.apply_rule_changes(r,g.preview_rule_changes(r));
    REQUIRE(g.bank().cash_reserve==bank);
}
void conserved(const GameState& g) {
    if(g.bank().cash_reserve) {
        Money cash=*g.bank().cash_reserve+g.bank().parking_escrow;
        for(const auto& player:g.players()) cash=checked_add(cash,player.cash);
        CHECK(cash==*g.rules().bank_budget);
    }
    std::size_t houses=0,hotels=0;
    for(const auto& space:g.board().spaces()) {
        if(space.kind!=SpaceKind::street) continue;
        const auto n=g.property(space.id).development_costs.size();
        if(n==g.rules().houses_before_hotel+1U) ++hotels;
        else houses+=n;
    }
    if(g.bank().houses_available) CHECK(houses+*g.bank().houses_available==g.rules().house_limit);
    if(g.bank().hotels_available) CHECK(hotels+*g.bank().hotels_available==g.rules().hotel_limit);
}
DecisionAction step(GameState& g) {
    const auto chosen=step_ai_finance(g);
    REQUIRE(chosen);
    return *chosen;
}
const FinanceQuote& quote(const FinancialOpportunity& f,D kind,SpaceId space) {
    const auto it=std::find_if(f.quotes.begin(),f.quotes.end(),[&](const auto& q){
        return q.action.kind==kind && q.action.space==space;
    });
    REQUIRE(it!=f.quotes.end());
    return *it;
}
}

TEST_CASE("AI construction observes complete groups even building cash reserve and inventory","[ai][finance]") {
    SetupRules r;r.house_limit=2;r.bank_budget=5000;
    auto g=start(r);
    own(g,1);
    CHECK_FALSE(step_ai_finance(g)); // complete group required
    own(g,3);
    const auto bytes=serialize_game(g);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    CHECK(f->reserve==estimate_ai_cash_reserve(g,a,AiDifficulty::normal));
    CHECK(serialize_game(g)==bytes);
    const auto rng=g.rng_state();
    const auto moves=g.completed_moves();
    auto restored=deserialize_game(bytes);
    CHECK(step(g).kind==D::build);
    CHECK(step(restored).kind==D::build);
    CHECK(serialize_game(g)==serialize_game(restored));
    CHECK(level(g,1)+level(g,3)==1U);
    CHECK(step(g).kind==D::build);
    CHECK(level(g,1)==1U);
    CHECK(level(g,3)==1U);
    CHECK_FALSE(step_ai_finance(g));
    CHECK(g.rng_state()==rng);
    CHECK(g.completed_moves()==moves);
    CHECK(g.bank().houses_available==0U);
    conserved(g);
}

TEST_CASE("AI uses the configured short-game hotel rent schedule","[ai][finance]") {
    SetupRules r;r.require_complete_group=false;r.houses_before_hotel=3;r.house_limit=3;r.hotel_limit=1;
    auto g=start(r);own(g,3);build(g,3,3);
    REQUIRE(g.bank().houses_available==0U);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    const auto& q=quote(*f,D::build,at(3));
    const auto& rents=std::get<StreetRents>(g.board().by_id(at(3)).deed->rents);
    CHECK(q.rent_changes.front().gain==rents.by_level[5]-rents.by_level[3]);
    CHECK(step(g).kind==D::build);
    CHECK(level(g,3)==4U);
    CHECK(g.bank().hotels_available==0U);
    CHECK(g.bank().houses_available==3U);
    conserved(g);
}

TEST_CASE("AI respects reserve and can atomically mortgage lower-priority holdings for a productive build","[ai][finance]") {
    SetupRules r;r.bank_budget=5000;
    auto g=start(r);own(g,1);own(g,16);own(g,18);own(g,19);
    auto settings=g.player(a).advanced;
    settings.unmortgage=false;
    g.advanced_set_player_settings(a,settings);
    g.advanced_set_cash(a,105);
    // A low-priority incomplete street supplies only 30: not enough for the
    // 100-cost target and the reserve, and an unfunded action changes nothing.
    const auto before=serialize_game(g);
    CHECK_FALSE(step_ai_finance(g));
    CHECK(serialize_game(g)==before);
    // Higher cash permits the target only with the lower-priority loan.
    g.advanced_set_cash(a,175);
    const auto snapshot=serialize_game(g);
    auto restored=deserialize_game(snapshot);
    const auto chosen=step(g);
    CHECK(chosen.kind==D::funded_build);
    REQUIRE(chosen.space);
    CHECK(g.board().by_id(*chosen.space).deed->group==GroupId::orange);
    CHECK(chosen.funding_space==at(1));
    CHECK(step(restored)==chosen);
    CHECK(serialize_game(g)==serialize_game(restored));
    CHECK(g.property(at(1)).mortgage_principal==30);
    CHECK(level(g,16)+level(g,18)+level(g,19)==1U);
    CHECK(g.player(a).cash==105);
    CHECK_FALSE(step_ai_finance(g));
    conserved(g);
}

TEST_CASE("AI redemption prioritizes complete groups and honors incomplete group preference","[ai][finance]") {
    SetupRules r;r.require_complete_group=true;
    auto g=start(r);own(g,1);own(g,3);own(g,5);
    g.mortgage(a,at(1));g.mortgage(a,at(5));
    auto policy=g.player(a).advanced;policy.unmortgage=false;
    g.advanced_set_player_settings(a,policy);
    g.advanced_set_cash(a,133);
    const auto selection=step(g);
    CHECK(selection.kind==D::redeem);
    CHECK(selection.space==at(1));
    CHECK_FALSE(g.property(at(1)).mortgage_principal);
    CHECK(g.property(at(5)).mortgage_principal);
    CHECK(g.player(a).cash==100);
    CHECK_FALSE(step_ai_finance(g));
    g.advanced_set_cash(a,1000);
    // Inventory can still be built in the clear set, but this preference
    // excludes voluntary redemption of the incomplete railroad group.
    const auto next=choose_ai_action(g,RuleBasedFinancePolicy{});
    REQUIRE(next);
    CHECK(next->kind!=D::redeem);
    policy.unmortgage=true;
    g.advanced_set_player_settings(a,policy);
    g.advanced_set_cash(a,240);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    CHECK(quote(*f,D::redeem,at(5)).investment_cost==110);
}

TEST_CASE("Building auction AI obeys actual bidder and premium reserve","[ai][finance][auction]") {
    SetupRules r;r.require_complete_group=false;r.house_limit=1;r.bank_budget=5000;
    auto g=start(r,make_us_board(),"normal",true);
    buy(g,a,3);buy(g,b,6);
    g.advanced_set_cash(b,200);
    g.start_building_auction(a,{{b,at(6)},{a,at(3)}});
    REQUIRE(step(g).kind==D::building_minimum_bid);
    REQUIRE(decision_context(g)->actor==b);
    CHECK(g.current_player()==a);
    const auto bid=step(g);
    CHECK(bid.kind==D::building_pass); // Hard's 150 reserve would be breached at 51.
    CHECK_FALSE(g.building_auction());
    CHECK(level(g,3)==1U);
    CHECK(level(g,6)==0U);
    CHECK(g.property(at(3)).development_costs.front().cost==50);
    conserved(g);
}

TEST_CASE("AI debt recovery sells one necessary improvement then pays exactly once","[ai][finance][debt]") {
    auto r=tax_rules(25);
    auto spaces=make_us_board().spaces();
    spaces[3].deed->mortgage_value=0;
    auto g=start(r,BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);build(g,3,3);
    auto settings=g.player(a).advanced;settings.never_sell=true;
    g.advanced_set_player_settings(a,settings);
    tax_debt(g);
    const auto debt=*g.pending_debt();
    CHECK(step(g).kind==D::debt_sell);
    CHECK(level(g,3)==2U);
    CHECK(g.player(a).cash==25);
    CHECK(step(g).kind==D::debt_pay);
    CHECK(g.last_debt_settlement()->obligation==debt);
    CHECK(g.last_debt_settlement()->paid==25);
    CHECK_FALSE(g.pending_debt());
    conserved(g);
}

TEST_CASE("AI preserves a feasible finite-bank mortgage subset instead of choosing a dead end","[ai][finance][debt]") {
    auto spaces=make_us_board().spaces();
    spaces[3].deed->mortgage_value=6;
    spaces[6].deed->mortgage_value=5;
    spaces[8].deed->mortgage_value=5;
    auto g=start(tax_rules(10),BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);own(g,6);own(g,8);
    reserve(g,10);tax_debt(g);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    CHECK(quote(*f,D::debt_mortgage,at(3)).recovery==RecoveryStatus::impossible);
    CHECK(quote(*f,D::debt_mortgage,at(6)).recovery==RecoveryStatus::possible);
    CHECK(quote(*f,D::debt_mortgage,at(8)).recovery==RecoveryStatus::possible);
    auto restore=deserialize_game(serialize_game(g));
    const auto one=step(g);
    CHECK(one.kind==D::debt_mortgage);
    CHECK(one.space!=at(3));
    CHECK(one==step(restore));
    CHECK(step(g)==step(restore));
    CHECK(g.player(a).cash==10);
    CHECK(step(g).kind==D::debt_pay);
    CHECK(step(restore).kind==D::debt_pay);
    CHECK(serialize_game(g)==serialize_game(restore));
    CHECK(g.player(a).active);
    conserved(g);
}

TEST_CASE("AI considers a mixed finite-bank debt path when paying a refund first would strand a mortgage","[ai][finance][debt]") {
    auto spaces=make_us_board().spaces();
    spaces[3].deed->mortgage_value=6;
    spaces[6].deed->mortgage_value=0;
    std::get<StreetRents>(spaces[6].deed->rents).house_cost=10;
    auto g=start(tax_rules(9),BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);own(g,6);build(g,6,1);
    reserve(g,10);tax_debt(g);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    CHECK(quote(*f,D::debt_mortgage,at(3)).recovery==RecoveryStatus::possible);
    CHECK(quote(*f,D::debt_sell,at(6)).recovery==RecoveryStatus::impossible);
    CHECK(step(g).kind==D::debt_mortgage);
    CHECK(g.player(a).cash==6);
    CHECK(step(g).kind==D::debt_sell);
    CHECK(g.player(a).cash==10); // forced refund capped to remaining bank reserve
    CHECK(step(g).kind==D::debt_pay);
    CHECK(g.player(a).active);
    conserved(g);
}

TEST_CASE("AI preserves aggregate odd-cost refunds when individual sales cannot finance debt","[ai][finance][debt]") {
    auto spaces=make_us_board().spaces();
    spaces[3].deed->mortgage_value=0;
    std::get<StreetRents>(spaces[3].deed->rents).house_cost=1;
    auto g=start(tax_rules(1),BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);build(g,3,2);
    tax_debt(g);
    CHECK(step(g).kind==D::debt_liquidate);
    CHECK(level(g,3)==0U);
    CHECK(g.player(a).cash==1);
    CHECK(step(g).kind==D::debt_pay);
}

TEST_CASE("Debt AI resolves an off-turn computer debtor and leaves a human actor alone","[ai][finance][debt]") {
    SetupRules r;r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test collection",CardAction::collect_each,100,0,{}}}};
    auto g=start(r,make_us_board(),"normal",true);
    park(g,a);buy(g,b,5);
    g.advanced_set_cash(b,0);
    land(g,a,7);(void)g.draw_card(a);
    REQUIRE(g.pending_debt()->payer==b);
    REQUIRE(g.current_player()==a);
    CHECK(step(g).kind==D::debt_mortgage);
    CHECK(g.property(at(5)).mortgage_principal==100);
    CHECK(step(g).kind==D::debt_pay);
    CHECK_FALSE(g.pending_debt());

    auto human=start(tax_rules(1000));
    human.advanced_set_controller(a,ControllerKind::human);
    tax_debt(human);
    const auto before=serialize_game(human);
    CHECK_FALSE(step_ai_finance(human));
    CHECK(serialize_game(human)==before);
}

TEST_CASE("Finance AI declares engine-approved bankruptcy when no rescue exists","[ai][finance][debt]") {
    auto g=start(tax_rules(10000));own(g,3);build(g,3,1);
    tax_debt(g);
    CHECK(step(g).kind==D::bankruptcy);
    CHECK_FALSE(g.player(a).active);
    CHECK_FALSE(g.property(at(3)).owner);
    CHECK(g.last_debt_settlement()->paid==25);
    CHECK(g.last_debt_settlement()->written_off==9975);
    conserved(g);
}

TEST_CASE("Financial strategy remains bounded with extreme custom costs and zero-cost development","[ai][finance]") {
    auto r=tax_rules(25);
    auto spaces=make_us_board().spaces();
    auto& rents=std::get<StreetRents>(spaces[3].deed->rents);
    rents.house_cost=0;rents.hotel_cost=0;
    rents.by_level[1]=std::numeric_limits<Money>::max();
    auto g=start(r,BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);g.advanced_set_cash(a,0);
    CHECK(step(g).kind==D::build); // free improvement need not erode liquidity
    CHECK(level(g,3)==1U);
    CHECK_FALSE(step_ai_finance(g)); // no beneficial next increment
    CHECK(g.player(a).cash==0);
}

TEST_CASE("Bounded mixed debt search proves a path needing two indivisible mortgages before a sale","[ai][finance][debt]") {
    auto spaces=make_us_board().spaces();
    spaces[3].deed->mortgage_value=4;
    spaces[5].deed->mortgage_value=4;
    spaces[6].deed->mortgage_value=0;
    std::get<StreetRents>(spaces[6].deed->rents).house_cost=6;
    auto g=start(tax_rules(10),BoardDefinition{"finance-test",1,"$",spaces});
    own(g,3);own(g,5);own(g,6);build(g,6,1);
    reserve(g,10);tax_debt(g);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    CHECK(std::any_of(f->quotes.begin(),f->quotes.end(),[](const auto& q){
        return q.action.kind==D::debt_mortgage && q.recovery==RecoveryStatus::possible;
    }));
    CHECK(step(g).kind==D::debt_mortgage);
    CHECK(step(g).kind==D::debt_mortgage);
    CHECK(step(g).kind==D::debt_sell);
    CHECK(g.player(a).cash==10);
    CHECK(step(g).kind==D::debt_pay);
    conserved(g);
}

TEST_CASE("AI debt planning respects physical hotel downgrade shortage and aggregate sale preview","[ai][finance][debt]") {
    auto r=tax_rules(100);r.house_limit=4;r.hotel_limit=1;
    auto g=start(r);
    own(g,3);own(g,6);build(g,3,5);build(g,6,4);
    REQUIRE(g.bank().houses_available==0U);
    tax_debt(g);
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    const auto& hotel=quote(*f,D::debt_sell,at(3));
    CHECK(hotel.units_removed==5U);
    CHECK(hotel.cash_after==125);
    CHECK(hotel.recovery==RecoveryStatus::possible);
    for(std::size_t i=0;i<12U && g.pending_debt();++i) {
        (void)step(g);
        conserved(g);
    }
    CHECK_FALSE(g.pending_debt());
    CHECK(g.player(a).active);
    CHECK(g.last_debt_settlement()->paid==100);
}

TEST_CASE("Emergency AI mortgages a jailed player's asset despite ordinary jail restrictions","[ai][finance][jail][debt]") {
    SetupRules r;r.jail_attempt_limit=1;
    r.jailed_can_mortgage_redeem=false;r.jailed_can_build_sell=false;
    auto g=start(r);own(g,5);
    g.advanced_relocate(a,at(27));
    REQUIRE(g.roll_movement(a,DiceRoll{1,2}).outcome==MoveOutcome::sent_to_jail);
    park(g,b);g.advanced_set_cash(a,0);
    CHECK_FALSE(step_ai_finance(g)); // no elective financing in jail
    REQUIRE(g.roll_movement(a,DiceRoll{1,2}).outcome==MoveOutcome::jail_fine_due);
    REQUIRE(g.pending_debt()->cause==PaymentCause::jail_fine);
    const auto rng=g.rng_state();
    const auto moves=g.completed_moves();
    CHECK(step(g).kind==D::debt_mortgage);
    CHECK(step(g).kind==D::debt_pay);
    CHECK_FALSE(g.pending_jail_fine());
    CHECK_FALSE(g.player(a).jailed);
    CHECK(g.pending_landing()->space==at(13));
    CHECK(g.rng_state()==rng);
    CHECK(g.completed_moves()==moves);
}

TEST_CASE("Incomplete group redemption preference can be changed without changing the rules","[ai][finance]") {
    auto g=start();own(g,5);g.mortgage(a,at(5));
    g.advanced_set_cash(a,210);
    auto settings=g.player(a).advanced;
    settings.unmortgage=false;g.advanced_set_player_settings(a,settings);
    CHECK_FALSE(step_ai_finance(g));
    CHECK(g.property(at(5)).mortgage_principal==100);
    settings.unmortgage=true;g.advanced_set_player_settings(a,settings);
    CHECK(step(g).kind==D::redeem);
    CHECK_FALSE(g.property(at(5)).mortgage_principal);
    CHECK(g.player(a).cash==100);
}

TEST_CASE("Mortgage redemption quotes include the restored group rent on other owned titles","[ai][finance]") {
    SetupRules r;r.group_bonus_includes_mortgages=false;
    auto g=start(r);own(g,5);own(g,15);g.mortgage(a,at(5));
    const auto f=financial_opportunity(g);
    REQUIRE(f);
    const auto& q=quote(*f,D::redeem,at(5));
    REQUIRE(q.rent_changes.size()==2U);
    CHECK(q.rent_changes[0].gain==50);
    CHECK(q.rent_changes[1].gain==25);
    CHECK(step(g).kind==D::redeem);
    CHECK(g.quote_ordinary_rent(at(5),7)==50);
    CHECK(g.quote_ordinary_rent(at(15),7)==50);
}

TEST_CASE("AI retains inherited mortgages at transfer and can redeem during a later safe turn","[ai][finance][debt]") {
    SetupRules r;r.require_complete_group=false;
    r.continue_with_sole_survivor=true;
    auto spaces=make_us_board().spaces();
    std::get<StreetRents>(spaces[6].deed->rents).by_level[5]=10000;
    auto g=start(r,BoardDefinition{"finance-test",1,"$",spaces},"normal",true);
    buy(g,a,3);buy(g,b,6);
    g.mortgage(a,at(3));park(g,a);
    for(std::size_t i=0;i<5U;++i)g.build(b,at(6),g.preview_build(b,at(6)));
    park(g,b);g.advanced_set_cash(a,0);land(g,a,6);
    REQUIRE(g.resolve_owned_landing(a)->amount==10000);
    REQUIRE(step(g).kind==D::bankruptcy);
    REQUIRE(g.phase()==TurnPhase::awaiting_bankruptcy_mortgages);
    REQUIRE(decision_context(g)->actor==b);
    const auto cash=g.player(b).cash;
    CHECK(step(g).kind==D::mortgage_retain_all);
    CHECK(g.property(at(3)).owner==b);
    CHECK(g.property(at(3)).mortgage_principal==30);
    CHECK(g.player(b).cash==cash-3);
    CHECK_FALSE(g.pending_debt());
    CHECK(g.current_player()==b);
    CHECK(step(g).kind==D::redeem);
    CHECK_FALSE(g.property(at(3)).mortgage_principal);
}
