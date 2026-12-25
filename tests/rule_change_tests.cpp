#include "property_game/rule_configuration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

using namespace property_game;
namespace {
constexpr auto a=static_cast<PlayerId>(1);
constexpr auto b=static_cast<PlayerId>(2);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
GameState fresh(SetupRules r={}) {
    return GameState(make_us_board(),r,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},321);
}
GameState start(SetupRules r={}) {
    auto g=fresh(r);g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});return g;
}
void commit(GameState& g,const SetupRules& desired) {g.apply_rule_changes(desired,g.preview_rule_changes(desired));}
void reject(GameState& g,const SetupRules& desired) {
    const auto before=serialize_game(g);
    CHECK_THROWS(g.preview_rule_changes(desired));
    CHECK(serialize_game(g)==before);
}
void buy(GameState& g,PlayerId p,DiceRoll roll) {
    g.roll_movement(p,roll);g.purchase_landing(p,g.preview_purchase(p));
}
void build(GameState& g,SpaceId s,unsigned n) {
    for(unsigned i=0;i<n;++i)g.build(a,s,g.preview_build(a,s));
}
}

TEST_CASE("Prospective rule changes are atomic individually audited and persisted without advanced access","[rule_changes]") {
    auto g=start();auto desired=g.rules();
    desired.go_salary=350;desired.jailed_receive_rent=false;desired.first_stalemate_enabled=true;
    const auto before=serialize_game(g);
    const auto preview=g.preview_rule_changes(desired);
    CHECK(serialize_game(g)==before);
    REQUIRE(preview.changes.size()==3U);
    CHECK(preview.changes[0].id==RuleId::go_salary);
    CHECK(preview.changes[0].before=="200");
    CHECK(preview.changes[0].after=="350");
    g.apply_rule_changes(desired,preview);
    CHECK(changed_rules(g.rules(),desired).empty());
    CHECK_FALSE(g.rules().advanced_controls_enabled);
    REQUIRE(g.audit_history().size()==3U);
    for(const auto& e:g.audit_history()) {CHECK(e.kind==AuditKind::rule_change);CHECK(e.turn_player==a);}
    const auto after=serialize_game(g);
    const auto restored=deserialize_game(after);
    CHECK(serialize_game(restored)==after);
    CHECK(restored.audit_history()==g.audit_history());
    commit(g,desired);
    CHECK(serialize_game(g)==after); // no-op
    CHECK_THROWS(g.apply_rule_changes(desired,preview)); // already applied
    CHECK(serialize_game(g)==after);
}

TEST_CASE("Setup locks and advanced-only rules cannot be bypassed by a multi-field preset","[rule_changes]") {
    auto g=start();auto r=g.rules();
    r.go_salary=400;r.starting_cash=999;
    reject(g,r);
    r=g.rules();r.advanced_controls_enabled=true;r.diagnostic_log_enabled=true;
    reject(g,r);
    r=g.rules();r.diagnostic_log_enabled=true;
    reject(g,r);
    r=make_rule_preset(RulePreset::short_game).rules;
    reject(g,r);
    r=make_rule_preset(RulePreset::modern).rules;
    commit(g,r);
    CHECK(g.rules().income_tax_mode==IncomeTaxMode::flat);
    CHECK(g.rules().auction_opening==10);
    auto pre=fresh();r=pre.rules();r.go_salary=400;
    reject(pre,r);
    auto advanced_rules=SetupRules{};advanced_rules.advanced_controls_enabled=true;
    auto advanced=start(advanced_rules);r=advanced.rules();r.diagnostic_log_enabled=true;
    commit(advanced,r);
    CHECK(advanced.rules().diagnostic_log_enabled);
    CHECK(advanced.audit_history().size()==1U);
}

TEST_CASE("Rule edits never interrupt pending actions and reject stale previews","[rule_changes]") {
    auto g=start();auto r=g.rules();r.go_salary=333;
    const auto preview=g.preview_rule_changes(r);
    g.roll_movement(a,DiceRoll{1,2});
    reject(g,r);
    CHECK_THROWS(g.apply_rule_changes(r,preview));
    g.purchase_landing(a,g.preview_purchase(a));
    const auto before=serialize_game(g);
    CHECK_THROWS(g.apply_rule_changes(r,preview));
    CHECK(serialize_game(g)==before);
    commit(g,r);
    CHECK(g.rules().go_salary==333);
}

TEST_CASE("Bank resizing preserves player cash and outstanding jackpot escrow","[rule_changes]") {
    SetupRules r;r.free_parking_tax_jackpot=true;r.bank_budget=5000;
    auto g=start(r);
    g.roll_movement(a,DiceRoll{1,3});
    (void)g.resolve_tax_landing(a,TaxChoice::flat);
    REQUIRE(g.bank().parking_escrow==200);
    auto desired=g.rules();desired.bank_budget=2999;
    reject(g,desired);
    desired.bank_budget=3000;
    commit(g,desired);
    CHECK(g.bank().cash_reserve==0);
    CHECK(g.player(a).cash==1300);
    CHECK(g.player(b).cash==1500);
    CHECK(g.bank().parking_escrow==200);
    desired.free_parking_tax_jackpot=false;reject(g,desired);
    desired.free_parking_tax_jackpot=true;desired.bank_budget.reset();commit(g,desired);
    CHECK_FALSE(g.bank().cash_reserve);
    CHECK(g.bank().parking_escrow==200);
    desired.bank_budget=3500;commit(g,desired);
    CHECK(g.bank().cash_reserve==500);
    CHECK(g.bank().parking_escrow==200);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Building limit and group policy changes reject incompatible existing assets","[rule_changes]") {
    SetupRules r;r.require_complete_group=false;r.require_even_building=false;
    auto g=start(r);
    buy(g,a,{3,3});buy(g,a,{1,1});
    build(g,at(6),2);
    auto desired=g.rules();desired.house_limit=1;reject(g,desired);
    desired=g.rules();desired.require_complete_group=true;reject(g,desired);
    desired=g.rules();desired.require_even_building=true;reject(g,desired);
    desired=g.rules();desired.house_limit=2;commit(g,desired);
    CHECK(g.bank().houses_available==0U);
    desired.house_limit=0;commit(g,desired);
    CHECK_FALSE(g.bank().houses_available);
    CHECK(g.property(at(6)).development_costs.size()==2U);
    build(g,at(6),3);build(g,at(8),5);
    CHECK(g.bank().hotels_available==10U);
    desired=g.rules();desired.hotel_limit=1;reject(g,desired);
    desired.hotel_limit=2;commit(g,desired);
    CHECK(g.bank().hotels_available==0U);
    desired.house_limit=1;commit(g,desired); // two hotels use no houses
    CHECK(g.bank().houses_available==1U);
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Mortgage percentage changes preserve previously locked interest","[rule_changes]") {
    auto g=start();buy(g,a,{3,3});
    g.mortgage(a,at(6));
    const auto existing=g.redemption_cost(at(6));
    auto desired=g.rules();desired.mortgage_interest_percent=20;
    desired.mortgage_transfer_mode=MortgageTransferMode::defer;
    commit(g,desired);
    CHECK(g.redemption_cost(at(6))==existing);
    buy(g,a,{1,1});g.mortgage(a,at(8));
    CHECK(g.property(at(6)).mortgage_interest_due==5);
    CHECK(g.property(at(8)).mortgage_interest_due==10);
}

TEST_CASE("Dice edits enforce completed turns queued overrides and speed-die compatibility","[rule_changes]") {
    SetupRules r;r.advanced_controls_enabled=true;r.dice_sides=20;
    auto g=start(r);buy(g,a,{3,3});
    auto desired=g.rules();desired.dice_sides=6;reject(g,desired);
    g.roll_movement(a,DiceRoll{1,3});g.resolve_no_action_landing(a);
    g.advanced_set_next_throw(b,DiceRoll{10,20});
    reject(g,desired);
    g.advanced_set_next_throw(b,std::nullopt);
    commit(g,desired);
    CHECK(g.rules().dice_sides==6);
    CHECK_THROWS(g.roll_movement(b,DiceRoll{7,1}));
    r=SetupRules{};r.speed_die_enabled=true;
    auto speed=start(r);desired=speed.rules();desired.dice_sides=10;reject(speed,desired);
}

TEST_CASE("Anti-stalemate switches reset counters and ordinary solo continuation can be ended","[rule_changes]") {
    SetupRules r;r.first_stalemate_enabled=true;r.second_stalemate_enabled=true;r.continue_with_sole_survivor=true;
    auto g=start(r);buy(g,a,{1,2});
    CHECK(g.stalemate_counters().first_moves==1U);
    CHECK(g.stalemate_counters().second_moves==1U);
    auto desired=g.rules();desired.first_stalemate_enabled=false;desired.second_stalemate_enabled=false;
    commit(g,desired);
    CHECK(g.stalemate_counters().first_moves==0U);
    CHECK(g.stalemate_counters().second_moves==0U);
    // B owns no deeds, so resignation has no remaining auction.
    g.resign(b,true);
    REQUIRE(g.current_player()==a);
    REQUIRE(g.victory().kind==VictoryKind::winner);
    desired=g.rules();desired.continue_with_sole_survivor=false;
    const auto preview=g.preview_rule_changes(desired);
    CHECK(preview.ends_game);
    g.apply_rule_changes(desired,preview);
    CHECK(g.phase()==TurnPhase::finished);
    CHECK_FALSE(g.current_player());
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}
