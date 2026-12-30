#include "property_game/acquisition_ai.hpp"
#include "property_game/finance_ai.hpp"
#include "property_game/trade_ai.hpp"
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
using D=DecisionKind;
using P=TurnPhase;
constexpr auto easy=AiDifficulty::easy,normal=AiDifficulty::normal,hard=AiDifficulty::hard;

GameState start(SetupRules r={},BoardDefinition board=make_us_board(),bool actor_b=false) {
    r.advanced_controls_enabled=true;
    GameState g(std::move(board),r,{{"A",actor_b?ControllerKind::human:ControllerKind::predefined_ai,
        actor_b?std::nullopt:std::optional<std::string>{"normal"}},
        {"B",actor_b?ControllerKind::predefined_ai:ControllerKind::human,
        actor_b?std::optional<std::string>{"normal"}:std::nullopt}},867);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    REQUIRE(g.current_player()==a);
    return g;
}
void land(GameState& g,PlayerId id,unsigned n) {
    REQUIRE(g.phase()==P::awaiting_roll);REQUIRE(g.current_player()==id);
    g.advanced_relocate(id,at((n+37U)%40U));
    REQUIRE(g.roll_movement(id,DiceRoll{1,2}).outcome==MoveOutcome::landed);
    REQUIRE(g.pending_landing()->space==at(n));
}
void buy(GameState& g,PlayerId id,unsigned pos){land(g,id,pos);g.purchase_landing(id,g.preview_purchase(id));}
void park(GameState& g,PlayerId id){land(g,id,20);g.resolve_no_action_landing(id);}
void own(GameState& g,unsigned pos){buy(g,a,pos);park(g,b);}
void stupid(GameState& g,PlayerId id,bool enabled=true) {
    auto s=g.player(id).advanced;s.stupid=enabled;g.advanced_set_player_settings(id,s);
}
void unchanged_random(const GameState& g,const GameState& before) {
    CHECK(g.rng_state()==before.rng_state());
    CHECK(g.speed_rng_state()==before.speed_rng_state());
    CHECK(g.intervention_rng_state()==before.intervention_rng_state());
    for(const auto deck:{DeckKind::chance,DeckKind::community_chest}) {
        CHECK(g.deck(deck).order==before.deck(deck).order);
        CHECK(g.deck(deck).random.state()==before.deck(deck).random.state());
    }
}
const FinanceQuote& quote(const FinancialOpportunity& op,D kind,SpaceId id) {
    const auto it=std::find_if(op.quotes.begin(),op.quotes.end(),[&](const auto& q){
        return q.action.kind==kind && q.action.space==id;
    });
    REQUIRE(it!=op.quotes.end());return *it;
}
DecisionAction financial_choice(const FinancialOpportunity& facts,AiDifficulty difficulty,bool trait=false,
                               bool unmortgage=true) {
    auto profile=make_predefined_ai_profile("normal");
    profile.personality.difficulty=difficulty;
    profile.settings.stupid=trait;profile.settings.unmortgage=unmortgage;
    const auto choice=RuleBasedFinancePolicy{}.choose_with_finance(
        profile.personality,profile.settings,facts.context,financial_actions(facts),facts);
    REQUIRE(choice);return *choice;
}
BoardDefinition planning_board() {
    auto spaces=make_us_board().spaces();
    auto& r=std::get<StreetRents>(spaces[3].deed->rents);
    r.house_cost=50;r.hotel_cost=50;r.by_level={4,5,80,100,150,200};
    return {"strategy-planning",1,"$",spaces};
}
AcquisitionOpportunity acquisition() {
    AcquisitionOpportunity f{};
    f.group=GroupId::orange;f.group_size=3;f.space=at(18);
    f.list_price=100;f.standalone_rent=5;f.cash=1000;f.go_salary=200;f.tax_and_jail_buffer=200;
    f.offered_price=180;f.cash_after=820;f.own_group_count=2;
    return f;
}
AcquisitionEvaluation evaluate(const AcquisitionOpportunity& f,AiDifficulty difficulty,bool trait=false) {
    AiPersonality p{"Same identity",difficulty,{GroupId::orange}};
    AdvancedPlayerSettings s{};s.stupid=trait;
    return evaluate_acquisition(f,p,s);
}
void priced(AcquisitionOpportunity& f,Money value) {
    f.offered_price=value;f.cash_after=f.cash-value;
}
TradeTerms sale(Money cash) {return {a,b,{cash,{},{}},{0,{at(16)},{}},{}};}
void propose(GameState& g,const TradeTerms& terms){g.propose_trade(terms,g.preview_trade(terms));}
void conserved(const GameState& g) {
    if(g.bank().cash_reserve) {
        Money cash=*g.bank().cash_reserve+g.bank().parking_escrow;
        for(const auto& player:g.players()) cash=checked_add(cash,player.cash);
        CHECK(cash==*g.rules().bank_budget);
    }
}
}

TEST_CASE("Difficulty profiles differ on the same purchase and auction economics","[ai][strategy][acquisition]") {
    auto f=acquisition();
    CHECK(evaluate(f,easy).strategic_value<evaluate(f,normal).strategic_value);
    CHECK(evaluate(f,normal).strategic_value<evaluate(f,hard).strategic_value);
    CHECK_FALSE(evaluate(f,easy).acceptable);
    CHECK(evaluate(f,normal).acceptable);
    CHECK(evaluate(f,hard).acceptable);
    priced(f,220);
    CHECK_FALSE(evaluate(f,normal).acceptable);
    CHECK(evaluate(f,hard).acceptable);
    CHECK_FALSE(evaluate(f,hard,true).acceptable);
    const auto trait=evaluate(f,hard,true);
    f.own_group_count=0;f.largest_opponent_group_count=2;
    CHECK(evaluate(f,easy,true)==trait);
    CHECK(evaluate(f,normal,true)==trait); // trait suppresses group/defense strategy at every difficulty
    f.cash=250;f.peak_opponent_rent=200;f.reachable_peak_rent=200;
    priced(f,100);
    CHECK(evaluate(f,easy).acceptable);
    CHECK(evaluate(f,normal).acceptable);
    CHECK(evaluate(f,hard).acceptable);
    CHECK(evaluate(f,hard).cash_reserve==100);
    CHECK_FALSE(evaluate(f,hard,true).acceptable);
    CHECK(evaluate(f,hard,true).cash_reserve==50);
    // Stupid prefers prestige even when an inexpensive monopoly is within reach.
    f.group=GroupId::dark_blue;f.largest_opponent_group_count=0;f.group_size=2;
    priced(f,150);
    CHECK(evaluate(f,hard,true).acceptable);
    CHECK(evaluate(f,hard,true).strategic_value==175);
}

TEST_CASE("Stupid overlooks a valuable affordable deed without changing dice or profile identity","[ai][strategy][acquisition]") {
    SetupRules r;r.bank_budget=5000;
    auto original=start(r);
    original.advanced_set_cash(a,200);
    auto g=original;g.advanced_set_ai_difficulty(a,hard);stupid(g,a);
    const auto personality=g.player(a).personality;
    auto conservative=original;conservative.advanced_set_ai_difficulty(a,hard);
    land(g,a,9);land(conservative,a,9);
    CHECK(choose_ai_action(conservative,RuleBasedAcquisitionPolicy{})->kind==D::purchase);
    CHECK(choose_ai_action(g,RuleBasedAcquisitionPolicy{})->kind==D::decline_purchase);
    const auto before=g;
    auto restored=deserialize_game(serialize_game(g));
    const auto chosen=step_ai_acquisition(g);REQUIRE(chosen);
    CHECK(chosen->kind==D::decline_purchase);
    CHECK(step_ai_acquisition(restored)==chosen);
    CHECK(serialize_game(restored)==serialize_game(g));
    CHECK(g.player(a).cash==200);
    CHECK_FALSE(g.property(at(9)).owner);
    CHECK(g.player(a).personality==personality);
    unchanged_random(g,before);
    conserved(g);
}

TEST_CASE("Hard values nearby rent while equal remote exposure uses the ordinary weighted reserve","[ai][strategy][risk]") {
    SetupRules r;r.require_complete_group=false;r.starting_cash=5000;
    auto g=start(r);
    park(g,a);buy(g,b,9);park(g,a);
    for(unsigned i=0;i<5U;++i)g.build(b,at(9),g.preview_build(b,at(9)));
    park(g,b);
    g.advanced_relocate(a,at(3));
    CHECK(estimate_ai_cash_reserve(g,a,hard)==300);
    CHECK(estimate_ai_cash_reserve(g,a,normal)==120);
    CHECK(estimate_ai_cash_reserve(g,a,hard,true)==50);
    g.advanced_relocate(a,at(20));
    CHECK(estimate_ai_cash_reserve(g,a,hard)==150);
    CHECK(estimate_ai_cash_reserve(g,a,normal)==120);
}

TEST_CASE("Hard invests in a proven two-action construction sequence Normal would pass","[ai][strategy][finance]") {
    SetupRules r;r.require_complete_group=false;r.require_even_building=false;
    auto baseline=start(r,planning_board());own(baseline,3);baseline.advanced_set_cash(a,130);
    const auto facts=financial_opportunity(baseline);REQUIRE(facts);
    CHECK(quote(*facts,D::build,at(3)).continuations.empty());
    CHECK_FALSE(step_ai_finance(baseline));
    auto g=baseline;g.advanced_set_ai_difficulty(a,hard);
    const auto before=serialize_game(g);const auto op=financial_opportunity(g);REQUIRE(op);
    CHECK(serialize_game(g)==before);
    const auto& q=quote(*op,D::build,at(3));
    REQUIRE(q.continuations.size()==1U);
    CHECK(q.continuations.front().action.kind==D::build);
    CHECK(q.continuations.front().action.space==at(3));
    CHECK(q.cash_after==80);CHECK(q.continuations.front().cash_after==30);
    CHECK(q.continuations.front().investment_cost==50);
    CHECK(q.continuations.front().rent_changes.front().gain==75);
    auto restored=deserialize_game(before);
    const auto step=step_ai_finance(g);REQUIRE(step);
    CHECK(step->kind==D::build);
    CHECK(step_ai_finance(restored)==step);
    CHECK(serialize_game(restored)==serialize_game(g));
    CHECK(g.property(at(3)).development_costs.size()==1U);
    REQUIRE(step_ai_finance(g)->kind==D::build);
    CHECK(g.property(at(3)).development_costs.size()==2U);
    CHECK(g.player(a).cash==30);
    CHECK_FALSE(step_ai_finance(g));
    unchanged_random(g,baseline);
}

TEST_CASE("Hard cannot count an unaffordable or inventory-blocked follow-up","[ai][strategy][finance]") {
    SetupRules r;r.require_complete_group=false;r.require_even_building=false;
    auto g=start(r,planning_board());own(g,3);g.advanced_set_ai_difficulty(a,hard);
    g.advanced_set_cash(a,125);
    const auto before=serialize_game(g);
    CHECK_FALSE(step_ai_finance(g));
    CHECK(serialize_game(g)==before);
    r.house_limit=1;
    auto scarce=start(r,planning_board());own(scarce,3);scarce.advanced_set_ai_difficulty(a,hard);
    scarce.advanced_set_cash(a,260);
    const auto op=financial_opportunity(scarce);REQUIRE(op);
    CHECK(quote(*op,D::build,at(3)).continuations.empty());
    CHECK_FALSE(step_ai_finance(scarce));
}

TEST_CASE("Easy prefers amount of immediate rent Normal and Hard prefer yield","[ai][strategy][finance]") {
    FinancialOpportunity op{};op.context={a,P::awaiting_roll,0};op.cash=1000;op.reserve=100;
    FinanceQuote pass{};pass.action={D::roll_movement};
    FinanceQuote efficient{};efficient.action={D::build,at(16),50};efficient.cash_after=950;
    efficient.group=GroupId::orange;efficient.investment_cost=50;
    efficient.rent_changes={{GroupId::orange,false,10,0}};
    FinanceQuote expensive=efficient;expensive.action={D::build,at(18),150};
    expensive.cash_after=850;expensive.investment_cost=150;expensive.rent_changes.front().gain=20;
    op.quotes={pass,efficient,expensive};
    CHECK(financial_choice(op,easy).space==at(18));
    CHECK(financial_choice(op,normal).space==at(16));
    CHECK(financial_choice(op,hard).space==at(16));
    CHECK(financial_choice(op,hard,true).space==at(18));
}

TEST_CASE("Easy and Stupid do not take compound investment loans and Unmortgage is independent","[ai][strategy][finance]") {
    SetupRules r;
    auto baseline=start(r);own(baseline,1);own(baseline,16);own(baseline,18);own(baseline,19);
    baseline.advanced_set_cash(a,120);baseline.advanced_set_ai_difficulty(a,easy);
    const auto op=financial_opportunity(baseline);REQUIRE(op);
    CHECK(std::any_of(op->quotes.begin(),op->quotes.end(),[](const auto& q){return q.action.kind==D::funded_build;}));
    CHECK_FALSE(step_ai_finance(baseline)); // simple strategy will not borrow for voluntary development
    SetupRules incomplete;incomplete.require_complete_group=false;
    auto g=start(incomplete);own(g,3);g.mortgage(a,at(3));
    auto s=g.player(a).advanced;s.unmortgage=false;
    g.advanced_set_player_settings(a,s);
    for(const auto difficulty:{easy,normal,hard}) {
        auto copy=g;copy.advanced_set_ai_difficulty(a,difficulty);
        CHECK_FALSE(step_ai_finance(copy));
        stupid(copy,a);
        CHECK_FALSE(step_ai_finance(copy));
        CHECK(copy.property(at(3)).mortgage_principal);
    }
}

TEST_CASE("All debt personalities preserve solvency but rank legal funding differently","[ai][strategy][debt]") {
    SetupRules r;r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=80;r.bank_budget=6000;
    auto spaces=make_us_board().spaces();
    std::get<StreetRents>(spaces[1].deed->rents).by_level[0]=40;
    auto base=start(r,BoardDefinition{"strategy-debt",1,"$",spaces});
    own(base,1);own(base,5);own(base,39);base.advanced_set_cash(a,0);
    for(const auto difficulty:{easy,normal,hard}) {
        auto g=base;g.advanced_set_ai_difficulty(a,difficulty);
        land(g,a,4);(void)g.resolve_tax_landing(a);REQUIRE(g.pending_debt());
        const auto before=g;
        auto chosen=step_ai_finance(g);REQUIRE(chosen);
        CHECK(chosen->kind==D::debt_mortgage);
        CHECK(chosen->space==(difficulty==easy?at(39):at(5)));
        REQUIRE(step_ai_finance(g)->kind==D::debt_pay);
        CHECK_FALSE(g.pending_debt());CHECK(g.player(a).active);
        unchanged_random(g,before);conserved(g);
    }
    auto g=base;g.advanced_set_ai_difficulty(a,hard);stupid(g,a);
    land(g,a,4);(void)g.resolve_tax_landing(a);
    CHECK(step_ai_finance(g)->space==at(1)); // board order, not cheapest loss
    CHECK(g.player(a).cash==30);
    REQUIRE(g.pending_debt());
    for(unsigned i=0;i<4U && g.pending_debt();++i) REQUIRE(step_ai_finance(g));
    CHECK_FALSE(g.pending_debt());CHECK(g.player(a).active);conserved(g);
}

TEST_CASE("Even Stupid will not choose a known dead-end funding path over a proven rescue","[ai][strategy][debt]") {
    FinancialOpportunity op{};op.context={a,P::awaiting_debt,0};op.cash=0;op.debt=100;
    FinanceQuote bad{};bad.action={D::debt_mortgage,at(1)};bad.cash_after=90;
    bad.recovery=RecoveryStatus::impossible;
    FinanceQuote good{};good.action={D::debt_mortgage,at(5)};good.cash_after=100;
    good.recovery=RecoveryStatus::possible;
    FinanceQuote bankrupt{};bankrupt.action={D::bankruptcy};
    op.quotes={bad,good,bankrupt};
    for(const auto difficulty:{easy,normal,hard}) {
        CHECK(financial_choice(op,difficulty)==good.action);
        CHECK(financial_choice(op,difficulty,true)==good.action);
    }
    FinanceQuote pay{};pay.action={D::debt_pay};pay.cash_after=0;
    op.cash=100;op.quotes.push_back(pay);
    CHECK(financial_choice(op,hard,true)==pay.action);
}

TEST_CASE("Hard values future income more strongly than Normal in debt disposal","[ai][strategy][debt]") {
    FinancialOpportunity op{};op.context={a,P::awaiting_debt,0};op.debt=100;
    FinanceQuote rent_loss{};rent_loss.action={D::debt_mortgage,at(16)};
    rent_loss.cash_after=100;rent_loss.recovery=RecoveryStatus::possible;
    rent_loss.group=GroupId::orange;rent_loss.rent_changes={{GroupId::orange,false,0,10}};
    FinanceQuote interest=rent_loss;interest.action={D::debt_mortgage,at(18)};
    interest.rent_changes.clear();interest.financing_cost=50;
    op.quotes={rent_loss,interest};
    CHECK(financial_choice(op,normal)==rent_loss.action);
    CHECK(financial_choice(op,hard)==interest.action);
}

TEST_CASE("Stupid accepts a bounded bad trade but cannot be made to surrender assets or cash for nothing","[ai][strategy][trade]") {
    auto base=start({},make_us_board(),true);
    park(base,a);buy(base,b,16);
    auto rational=base;propose(rational,sale(120));
    REQUIRE(step_ai_trade(rational));
    CHECK(rational.property(at(16)).owner==b);
    auto g=base;g.advanced_set_ai_difficulty(b,hard);stupid(g,b);
    auto settings=g.player(b).advanced;settings.never_sell=true;settings.sell_willingness=0;
    g.advanced_set_player_settings(b,settings);
    auto gratuitous=g;
    propose(gratuitous,sale(0));
    CHECK(step_ai_trade(gratuitous)->kind!=D::trade_accept);
    CHECK(gratuitous.property(at(16)).owner==b);
    propose(g,sale(120));
    const auto bytes=serialize_game(g);
    const auto op=trade_opportunity(g);REQUIRE(op);
    REQUIRE(!op->quotes.empty());
    const auto e=evaluate_trade(op->quotes.front(),*g.player(b).personality,g.player(b).advanced);
    CHECK(e.gain<0);CHECK(e.acceptable);
    auto copy=deserialize_game(bytes);
    REQUIRE(step_ai_trade(g)->kind==D::trade_accept);
    CHECK(step_ai_trade(copy)->kind==D::trade_accept);
    CHECK(serialize_game(copy)==serialize_game(g));
    CHECK(g.property(at(16)).owner==a);
    propose(g,{a,b,{0,{},{}},{50,{},{}},{}});
    CHECK(step_ai_trade(g)->kind==D::trade_reject);
}

TEST_CASE("Hard considers rival net benefit beyond group completion without overriding Never Sell","[ai][strategy][trade]") {
    TradeQuote q{};q.action={D::trade_accept};q.actor.player=b;q.peer.player=a;
    q.preview.terms={a,b,{4,{at(13)},{}},{0,{at(18)},{}},{}};
    q.actor.before.cash=1000;q.actor.after.cash=1004;
    q.peer.before.cash=1000;q.peer.after.cash=996;
    q.actor.before.groups[3]={GroupId::orange,1,3,100,0,0,10};
    q.actor.after.groups[3]={GroupId::orange,0,3,0,0,0,0};
    q.actor.before.groups[2]={GroupId::pink,0,3,0,0,0,0};
    q.actor.after.groups[2]={GroupId::pink,1,3,100,0,0,10};
    q.peer.before.groups[3]={GroupId::orange,1,3,100,0,0,10};
    q.peer.after.groups[3]={GroupId::orange,2,3,200,0,0,20};
    q.peer.before.groups[2]={GroupId::pink,1,3,100,0,0,10};
    q.peer.after.groups[2]={GroupId::pink,0,3,0,0,0,0};
    const AiPersonality normal_p{"Same",normal,{GroupId::orange,GroupId::pink}};
    auto hard_p=normal_p;hard_p.difficulty=hard;
    AdvancedPlayerSettings s{};
    CHECK(evaluate_trade(q,normal_p,s).gain==1);
    CHECK(evaluate_trade(q,normal_p,s).acceptable);
    CHECK_FALSE(evaluate_trade(q,hard_p,s).acceptable);
    // For a sale, live Never Sell remains authoritative at every ordinary level.
    q.preview.terms={a,b,{1000,{},{}},{0,{at(18)},{}},{}};
    q.actor.after.cash=2000;q.actor.after.groups[2]=q.actor.before.groups[2];q.actor.after.groups[3]={GroupId::orange,0,3,0,0,0,0};
    s.never_sell=true;
    for(const auto diff:{easy,normal,hard}) {
        auto p=normal_p;p.difficulty=diff;
        CHECK_FALSE(evaluate_trade(q,p,s).acceptable);
    }
}

TEST_CASE("Elective negotiation effort differs by strategy and leaves both RNG and opponent policy private","[ai][strategy][trade]") {
    SetupRules r;r.starting_deeds_per_player=9;
    auto base=start(r);
    const auto checks=[&](AiDifficulty diff,bool trait,std::size_t cap) {
        auto g=base;g.advanced_set_ai_difficulty(a,diff);stupid(g,a,trait);
        const auto before=serialize_game(g);
        const auto op=trade_opportunity(g);REQUIRE(op);
        CHECK(op->quotes.size()<=cap);CHECK(!op->quotes.empty());
        const auto actions=trade_actions(*op);
        CHECK(serialize_game(g)==before);
        CHECK(trade_actions(*trade_opportunity(deserialize_game(before)))==actions);
        return op->quotes.size();
    };
    const auto simple=checks(easy,false,128U);
    const auto standard=checks(normal,false,384U);
    CHECK(standard>simple);
    CHECK(checks(hard,false,384U)>simple);
    CHECK(checks(hard,true,96U)<=96U);
}

TEST_CASE("Independent difficulty edits preserve custom personality settings audit and save replay","[ai][strategy][save]") {
    SetupRules r;r.advanced_controls_enabled=true;
    auto profile=make_predefined_ai_profile("hard");
    profile.personality.name="Custom profile";profile.personality.preferences={GroupId::utility,GroupId::orange};
    profile.settings.never_sell=true;profile.settings.sell_willingness=13;profile.settings.unmortgage=false;
    profile.settings.luck_probability=17;profile.settings.luck_direction=LuckDirection::unlucky;
    profile.settings.observant=67;profile.settings.cheat_probability=8;
    GameState g(make_us_board(),r,{{"A",ControllerKind::predefined_ai,"custom",profile},
        {"B",ControllerKind::human,{}}},1234);
    CHECK_THROWS_AS(g.advanced_set_ai_difficulty(a,easy),std::logic_error);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    const auto before=g;const auto count=g.audit_history().size();
    g.advanced_set_ai_difficulty(a,easy);
    REQUIRE(g.player(a).personality);
    CHECK(g.player(a).personality->difficulty==easy);
    CHECK(g.player(a).personality->name==profile.personality.name);
    CHECK(g.player(a).personality->preferences==profile.personality.preferences);
    CHECK(g.player(a).advanced==profile.settings);
    CHECK(g.player(a).setup.personality_id==before.player(a).setup.personality_id);
    CHECK(g.player(a).cash==before.player(a).cash);
    CHECK(g.audit_history().size()==count+1U);
    CHECK(g.audit_history().back().field=="ai_difficulty");
    CHECK(g.audit_history().back().before=="Hard");
    CHECK(g.audit_history().back().after=="Easy");
    unchanged_random(g,before);
    const auto edited=serialize_game(g);
    g.advanced_set_ai_difficulty(a,easy); // audited no-op
    CHECK(serialize_game(g)==edited);
    CHECK_THROWS_AS(g.advanced_set_ai_difficulty(b,hard),std::invalid_argument);
    CHECK_THROWS_AS(g.advanced_set_ai_difficulty(a,static_cast<AiDifficulty>(99)),std::invalid_argument);
    CHECK(serialize_game(g)==edited);
    auto copy=deserialize_game(edited);
    CHECK(serialize_game(copy)==edited);
    CHECK(copy.player(a).personality==g.player(a).personality);
    CHECK(copy.player(a).advanced==g.player(a).advanced);
    auto locked=GameState(make_us_board(),{},{{"A",ControllerKind::predefined_ai,"normal"},
        {"B",ControllerKind::human,{}}},1234);
    locked.roll_for_order(a,DiceRoll{5,6});locked.roll_for_order(b,DiceRoll{1,2});
    CHECK_THROWS_AS(locked.advanced_set_ai_difficulty(a,easy),std::logic_error);
}

TEST_CASE("Hard bids for a valuable completing title at a price Easy Normal and Stupid decline","[ai][strategy][auction]") {
    SetupRules r;r.auction_opening=420;r.bank_budget=5000;
    auto base=start(r);
    own(base,16);own(base,18);
    for(const auto difficulty:{easy,normal,hard}) {
        auto g=base;g.advanced_set_ai_difficulty(a,difficulty);
        land(g,a,19);g.decline_landing(a);
        REQUIRE(g.auction());REQUIRE(decision_context(g)->actor==a);
        const auto before=g;
        const auto chosen=step_ai_acquisition(g);REQUIRE(chosen);
        if(difficulty==hard) {
            CHECK(chosen->kind==D::auction_minimum_bid);
            CHECK(chosen->amount==420);
            g.pass_auction(b);
            CHECK(g.property(at(19)).owner==a);
            CHECK(g.player(a).cash==before.player(a).cash-420);
        } else {
            CHECK(chosen->kind==D::auction_pass);
            CHECK_FALSE(g.property(at(19)).owner);
            CHECK(g.player(a).cash==before.player(a).cash);
        }
        unchanged_random(g,before);conserved(g);
    }
    auto g=base;g.advanced_set_ai_difficulty(a,hard);stupid(g,a);
    land(g,a,19);g.decline_landing(a);
    CHECK(step_ai_acquisition(g)->kind==D::auction_pass);
}

TEST_CASE("Hard credits a concrete affordable redemption and development plan not an abstract option","[ai][strategy][finance]") {
    auto spaces=make_us_board().spaces();
    for(const auto n:{1U,3U}) {
        auto& rents=std::get<StreetRents>(spaces[n].deed->rents);
        rents.house_cost=500;rents.by_level={0,200,300,400,500,600};
    }
    auto baseline=start({},BoardDefinition{"strategy-redemption",1,"$",spaces});
    own(baseline,1);own(baseline,3);baseline.mortgage(a,at(3));
    baseline.advanced_set_cash(a,300);
    auto g=baseline;g.advanced_set_ai_difficulty(a,hard);
    auto op=financial_opportunity(g);REQUIRE(op);
    CHECK(quote(*op,D::redeem,at(3)).unlocks_construction);
    CHECK(quote(*op,D::redeem,at(3)).continuations.empty());
    CHECK_FALSE(step_ai_finance(g));
    CHECK(g.property(at(3)).mortgage_principal);
    // Normal retains the established abstract construction-option premium.
    CHECK(step_ai_finance(baseline)->kind==D::redeem);
    g.advanced_set_cash(a,700);
    op=financial_opportunity(g);REQUIRE(op);
    const auto& q=quote(*op,D::redeem,at(3));
    REQUIRE(q.continuations.size()==2U);
    CHECK(q.continuations.front().cash_after==167);
    CHECK(step_ai_finance(g)->kind==D::redeem);
    CHECK_FALSE(g.property(at(3)).mortgage_principal);
    CHECK(step_ai_finance(g)->kind==D::build);
    CHECK(g.player(a).cash==167);
}

TEST_CASE("Profile generation is identical across requested difficulties apart from the difficulty field","[ai][strategy][personality]") {
    std::size_t stupid_count=0;
    for(std::uint64_t seed=0;seed<512U;++seed) {
        const auto n=make_random_ai_profile(seed,normal);
        if(n.settings.stupid) ++stupid_count;
        for(const auto d:{easy,hard}) {
            auto p=make_random_ai_profile(seed,d);
            CHECK(p.personality.difficulty==d);
            p.personality.difficulty=normal;
            CHECK(p==n);
        }
    }
    CHECK(stupid_count>0U);
}

TEST_CASE("Hard lookahead is capped on a larger custom street group","[ai][strategy][finance]") {
    SetupRules r;r.require_complete_group=false;r.require_even_building=false;r.starting_cash=10000;
    auto spaces=make_us_board().spaces();
    for(const auto n:{6U,8U,9U,11U}) spaces[n].deed->group=GroupId::brown;
    auto g=start(r,BoardDefinition{"strategy-large-group",1,"$",spaces});
    for(const auto n:{1U,3U,6U,8U,9U,11U}) own(g,n);
    g.advanced_set_ai_difficulty(a,hard);
    const auto op=financial_opportunity(g);REQUIRE(op);
    for(const auto& q:op->quotes) CHECK(q.continuations.size()<=4U);
    CHECK(quote(*op,D::build,at(1)).continuations.size()==4U);
    CHECK(step_ai_finance(g)->kind==D::build);
}

TEST_CASE("Unsupported custom group IDs safely decline automated trade without changing human legality","[ai][strategy][trade]") {
    auto spaces=make_us_board().spaces();
    spaces[16].deed->group=static_cast<GroupId>(11);
    auto g=start({},BoardDefinition{"strategy-unknown-group",1,"$",spaces},true);
    park(g,a);buy(g,b,16);
    const auto terms=sale(200);
    propose(g,terms);
    const auto before=g;
    REQUIRE(trade_opportunity(g));
    CHECK(trade_opportunity(g)->quotes.empty());
    CHECK(step_ai_trade(g)->kind==D::trade_reject);
    CHECK(g.property(at(16)).owner==b);
    unchanged_random(g,before);
    propose(g,terms);
    // The ordinary engine still accepts a confirmed transaction.
    g.accept_trade(b,g.pending_trade()->id,g.pending_trade()->preview);
    CHECK(g.property(at(16)).owner==a);
}

TEST_CASE("Normal uses opening liquidity for productive development rather than Easy's fixed threshold","[ai][strategy][finance]") {
    FinancialOpportunity op{};op.context={a,P::awaiting_roll,0};op.cash=1000;op.reserve=40;
    FinanceQuote pass{};pass.action={D::roll_movement};
    FinanceQuote build{};build.action={D::build,at(16),100};build.cash_after=900;
    build.group=GroupId::orange;build.investment_cost=100;
    build.rent_changes={{GroupId::orange,false,6,0}};
    op.quotes={pass,build};
    CHECK(financial_choice(op,easy)==pass.action);
    CHECK(financial_choice(op,normal)==build.action);
}

TEST_CASE("Hard evaluates the affordable three-house milestone and preserves scarce houses","[ai][strategy][finance]") {
    auto g=start();own(g,1);own(g,3);g.advanced_set_ai_difficulty(a,hard);
    const auto op=financial_opportunity(g);REQUIRE(op);
    const auto& q=quote(*op,D::build,at(1));
    CHECK(q.milestone_remaining_cost==250);
    CHECK(q.milestone_remaining_gain>0);

    SetupRules r;r.require_complete_group=false;r.house_limit=4;r.starting_cash=5000;
    auto scarce=start(r);
    buy(scarce,a,3);buy(scarce,b,6);
    for(unsigned i=0;i<4U;++i) scarce.build(a,at(3),scarce.preview_build(a,at(3)));
    scarce.advanced_set_ai_difficulty(a,hard);
    REQUIRE(scarce.bank().houses_available==0U);
    const auto inventory=financial_opportunity(scarce);REQUIRE(inventory);
    CHECK(quote(*inventory,D::build,at(3)).releases_scarce_houses);
    CHECK_FALSE(step_ai_finance(scarce));
    scarce.advanced_set_ai_difficulty(a,normal);
    REQUIRE(step_ai_finance(scarce)->kind==D::build);
    CHECK(scarce.bank().houses_available==4U);
}

TEST_CASE("Hard accounts for a rival's affordable development rather than just title transfer","[ai][strategy][trade]") {
    TradeQuote q{};q.action={D::trade_accept};q.actor.player=b;q.peer.player=a;
    q.preview.terms={a,b,{500,{},{}},{0,{at(18)},{}},{}};
    q.actor.before.cash=500;q.actor.after.cash=1000;
    q.peer.before.cash=2000;q.peer.after.cash=1500;
    q.actor.before.groups[3]={GroupId::orange,1,3,200,0,0,16};
    q.actor.after.groups[3]={GroupId::orange,0,3,0,0,0};
    q.peer.before.groups[3]={GroupId::orange,2,3,360,0,0,28};
    q.peer.after.groups[3]={GroupId::orange,3,3,560,0,0,88};
    auto p=make_predefined_ai_profile("hard");
    const auto no_development=evaluate_trade(q,p.personality,p.settings);
    q.peer.after.groups[3].affordable_development_gain=1200;
    const auto developed=evaluate_trade(q,p.personality,p.settings);
    CHECK(developed.margin<no_development.margin);
}

TEST_CASE("Normal and Hard avoid spending more than book value near timed victory","[ai][strategy][timed]") {
    auto f=acquisition();
    REQUIRE(evaluate(f,normal).acceptable);
    REQUIRE(evaluate(f,hard).acceptable);
    f.wealth_horizon=true;
    CHECK(evaluate(f,normal).maximum_price==f.list_price);
    CHECK(evaluate(f,hard).maximum_price==f.list_price);
    CHECK_FALSE(evaluate(f,normal).acceptable);
    CHECK_FALSE(evaluate(f,hard).acceptable);
    priced(f,f.list_price);
    CHECK(evaluate(f,normal).acceptable);
    CHECK(evaluate(f,hard).acceptable);

    TradeQuote trade{};trade.action={D::trade_accept};trade.actor.player=b;trade.peer.player=a;
    trade.preview.terms={a,b,{0,{at(18)},{}},{150,{},{}},{}};
    trade.actor.before.cash=500;trade.actor.after.cash=350;
    trade.actor.before.groups[3]={GroupId::orange,2,3,400,0,0,20};
    trade.actor.after.groups[3]={GroupId::orange,3,3,500,0,0,80};
    trade.actor.before.book_net_worth=900;trade.actor.after.book_net_worth=850;
    trade.wealth_horizon=true;
    auto p=make_predefined_ai_profile("hard");
    CHECK_FALSE(evaluate_trade(trade,p.personality,p.settings).acceptable);
    p.personality.difficulty=normal;
    CHECK_FALSE(evaluate_trade(trade,p.personality,p.settings).acceptable);
}
