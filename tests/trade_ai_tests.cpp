#include "property_game/trade_ai.hpp"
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
constexpr auto c=static_cast<PlayerId>(3);
constexpr auto at(unsigned n){return static_cast<SpaceId>(n);}
using D=DecisionKind;
using P=TurnPhase;
GameState start(SetupRules r={},bool ai_a=true,bool ai_b=true,bool third=false,
                BoardDefinition board=make_us_board(),bool transaction_windows=false) {
    r.advanced_controls_enabled=true;r.go_salary=0;
    std::vector<PlayerSetup> setup{{"A",ai_a?ControllerKind::predefined_ai:ControllerKind::human,
        ai_a?std::optional<std::string>{"normal"}:std::nullopt},
        {"B",ai_b?ControllerKind::predefined_ai:ControllerKind::human,
        ai_b?std::optional<std::string>{"normal"}:std::nullopt}};
    if(third) setup.push_back({"C",ControllerKind::human,{}});
    GameState g(std::move(board),r,std::move(setup),913);
    if(transaction_windows) g.enable_transaction_windows();
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{3,4});
    if(third) g.roll_for_order(c,DiceRoll{1,2});
    REQUIRE(g.current_player()==a);
    return g;
}
void land(GameState& g,PlayerId actor,unsigned n) {
    REQUIRE(g.phase()==P::awaiting_roll);
    REQUIRE(g.current_player()==actor);
    g.advanced_relocate(actor,at((n+37U)%40U));
    REQUIRE(g.roll_movement(actor,DiceRoll{1,2}).outcome==MoveOutcome::landed);
    REQUIRE(g.pending_landing()->space==at(n));
}
void park(GameState& g,PlayerId actor){land(g,actor,20);g.resolve_no_action_landing(actor);}
void buy(GameState& g,PlayerId actor,unsigned n){land(g,actor,n);g.purchase_landing(actor,g.preview_purchase(actor));}
TradeTerms deal(TradeBundle give,TradeBundle take) {return {a,b,std::move(give),std::move(take),{}};}
void propose(GameState& g,const TradeTerms& t){g.propose_trade(t,g.preview_trade(t));}
DecisionAction step(GameState& g) {
    const auto chosen=step_ai_trade(g);
    REQUIRE(chosen);return *chosen;
}
GameState reciprocal(bool both_ai=true) {
    auto g=start({},both_ai,true);
    buy(g,a,16);buy(g,b,19);
    buy(g,a,18);buy(g,b,11);
    buy(g,a,13);buy(g,b,14);
    return g;
}
const TradeQuote& accept_quote(const TradeOpportunity& op) {
    const auto it=std::find_if(op.quotes.begin(),op.quotes.end(),[](const auto& q){return q.action.kind==D::trade_accept;});
    REQUIRE(it!=op.quotes.end());return *it;
}
void set_never(GameState& g,PlayerId actor,bool never=true,std::uint32_t willingness=100) {
    auto s=g.player(actor).advanced;s.never_sell=never;s.sell_willingness=willingness;
    g.advanced_set_player_settings(actor,s);
}
void check_conservation(const GameState& g) {
    if(g.bank().cash_reserve) {
        auto sum=checked_add(*g.bank().cash_reserve,g.bank().parking_escrow);
        for(const auto& p:g.players()) sum=checked_add(sum,p.cash);
        CHECK(sum==*g.rules().bank_budget);
    }
}
}

TEST_CASE("Trade AI values reciprocal completion and confirms the ordinary atomic transaction","[ai][trade]") {
    auto g=reciprocal(false);
    const auto rng=g.rng_state(),speed=g.speed_rng_state();
    const auto terms=deal({0,{at(13)},{}},{0,{at(19)},{}});
    propose(g,terms);
    const auto bytes=serialize_game(g);
    const auto op=trade_opportunity(g);REQUIRE(op);
    CHECK(serialize_game(g)==bytes);
    const auto& q=accept_quote(*op);
    CHECK(q.actor.player==b);
    CHECK(q.actor.after.groups[2].owned==3U);
    CHECK(q.peer.after.groups[3].owned==3U);
    CHECK(q.preview==g.pending_trade()->preview);
    // B receives a cheaper deed, but a full developable group in exchange.
    CHECK(evaluate_trade(q,*g.player(b).personality,g.player(b).advanced).acceptable);
    auto restored=deserialize_game(bytes);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(step(restored).kind==D::trade_accept);
    CHECK(serialize_game(g)==serialize_game(restored));
    CHECK(g.property(at(13)).owner==b);
    CHECK(g.property(at(19)).owner==a);
    CHECK(g.rng_state()==rng);CHECK(g.speed_rng_state()==speed);
    CHECK(g.phase()==P::awaiting_roll);
}

TEST_CASE("Automated offers include multi-deed bundles and legal cash adjustments deterministically","[ai][trade]") {
    auto g=reciprocal();
    auto op=trade_opportunity(g);REQUIRE(op);
    CHECK(op->quotes.size()<=ai_trade_preview_limit_per_peer);
    CHECK(std::any_of(op->quotes.begin(),op->quotes.end(),[](const auto& q){
        const auto& t=q.preview.terms;
        return (t.offered.deeds.size()>1U && t.requested.deeds.size()==1U) ||
               (t.requested.deeds.size()>1U && t.offered.deeds.size()==1U);
    }));
    CHECK(std::any_of(op->quotes.begin(),op->quotes.end(),[](const auto& q){
        return q.preview.terms.offered.cash!=q.preview.terms.requested.cash &&
            !q.preview.terms.offered.deeds.empty() && !q.preview.terms.requested.deeds.empty();
    }));
    const auto bytes=serialize_game(g);const auto actions=trade_actions(*op);
    CHECK(serialize_game(g)==bytes);
    auto restored=deserialize_game(bytes);
    CHECK(trade_actions(*trade_opportunity(restored))==actions);
    const auto selected=step(g);REQUIRE(selected.kind==D::trade_propose);
    CHECK(step(restored)==selected);
    CHECK(serialize_game(g)==serialize_game(restored));
    REQUIRE(g.pending_trade());
    CHECK(g.pending_trade()->preview.terms==*selected.trade_terms);
    CHECK(g.pending_trade()->preview==g.preview_trade(*selected.trade_terms));
}

TEST_CASE("Never Sell rejects even a rich cash sale but still permits property exchanges","[ai][trade]") {
    auto g=start({},false,true);
    buy(g,a,13);buy(g,b,16);
    set_never(g,b);
    const auto cash=g.player(b).cash;
    propose(g,deal({1000,{},{}},{0,{at(16)},{}}));
    CHECK(step(g).kind==D::trade_reject);
    CHECK(g.property(at(16)).owner==b);CHECK(g.player(b).cash==cash);
    auto swap=deal({300,{at(13)},{}},{0,{at(16)},{}});
    propose(g,swap);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(g.property(at(16)).owner==a);CHECK(g.property(at(13)).owner==b);
}

TEST_CASE("Zero live sell willingness refuses outright property sales and Stupid is exempt","[ai][trade]") {
    auto g=start({},false,true);
    park(g,a);buy(g,b,16);
    set_never(g,b,false,0);
    const auto terms=deal({1000,{},{}},{0,{at(16)},{}});
    propose(g,terms);CHECK(step(g).kind==D::trade_reject);
    auto settings=g.player(b).advanced;settings.stupid=true;g.advanced_set_player_settings(b,settings);
    propose(g,terms);CHECK(step(g).kind==D::trade_accept);
}

TEST_CASE("Trade AI protects its sole finished group against sale","[ai][trade]") {
    auto g=start({},false,true);
    park(g,a);buy(g,b,1);park(g,a);buy(g,b,3);
    propose(g,deal({1000,{},{}},{0,{at(1)},{}}));
    CHECK(step(g).kind==D::trade_reject);
    CHECK(g.property(at(1)).owner==b);CHECK(g.property(at(3)).owner==b);
}

TEST_CASE("Lowball offer receives a revised cash counter and expired automated negotiation rejects","[ai][trade]") {
    auto g=start({},false,true);
    buy(g,a,31);buy(g,b,32);
    const auto cheap=deal({1,{},{}},{0,{at(32)},{}});propose(g,cheap);
    const auto offer=g.pending_trade()->id;
    auto saved=serialize_game(g);
    auto copy=deserialize_game(saved);
    std::optional<TradeReason> reason;
    const auto actual=step_ai_trade(g,&reason);REQUIRE(actual);
    const auto move=*actual;REQUIRE(move.kind==D::trade_counter);
    CHECK(reason==TradeReason::unacceptable);
    CHECK(step(copy)==move);
    CHECK(serialize_game(g)==serialize_game(copy));
    REQUIRE(g.pending_trade());
    CHECK(g.pending_trade()->id>offer);CHECK(g.pending_trade()->round==2U);
    CHECK(g.pending_trade()->preview.terms.proposer==b);
    CHECK(g.pending_trade()->preview.terms.requested.cash>1);
    CHECK(g.property(at(32)).owner==b);
    CHECK_FALSE(step_ai_trade(g)); // only human A can now act
    // Force legal human-written unreasonable counteroffers to the automation cap.
    g.counter_trade(a,g.pending_trade()->id,cheap,g.preview_trade(cheap));
    REQUIRE(g.pending_trade()->round==3U);
    const auto reversed=g.pending_trade()->preview.terms;
    // At round three the AI may negotiate once more.
    CHECK(step(g).kind==D::trade_counter);
    CHECK(g.pending_trade()->round==ai_trade_round_limit);
    // A separate round-four incoming AI offer, using an ordinary manual
    // counter to simulate an AI recipient who has reached the cap.
    auto capped=deserialize_game(saved);
    auto t=TradeTerms{b,a,{0,{at(32)},{}},{300,{},{}},{}};
    capped.counter_trade(b,capped.pending_trade()->id,t,capped.preview_trade(t));
    capped.counter_trade(a,capped.pending_trade()->id,cheap,capped.preview_trade(cheap));
    capped.counter_trade(b,capped.pending_trade()->id,t,capped.preview_trade(t));
    // round four recipient human; round five is allowed by the human engine
    capped.counter_trade(a,capped.pending_trade()->id,reversed,capped.preview_trade(reversed));
    CHECK(step(capped).kind==D::trade_reject);
    CHECK_FALSE(capped.pending_trade());
}

TEST_CASE("AI initiation limit persists through rejection and restore, across all peers","[ai][trade][save]") {
    auto g=start({},true,false,true);
    buy(g,a,16);park(g,b);park(g,c);
    CHECK(g.can_ai_propose_trade(a,b));CHECK(g.can_ai_propose_trade(a,c));
    const auto first=deal({0,{at(16)},{}},{200,{},{}});
    g.propose_ai_trade(first,g.preview_trade(first));
    auto pending=deserialize_game(serialize_game(g));
    pending.reject_trade(b,pending.pending_trade()->id);
    g.reject_trade(b,g.pending_trade()->id);
    CHECK(serialize_game(pending)==serialize_game(g));
    CHECK_FALSE(g.can_ai_propose_trade(a,b));CHECK_FALSE(g.can_ai_propose_trade(a,c));
    CHECK_THROWS_AS(g.propose_ai_trade(first,g.preview_trade(first)),std::logic_error);
    auto second=first;second.recipient=c;
    CHECK_THROWS_AS(g.propose_ai_trade(second,g.preview_trade(second)),std::logic_error);
    auto restored=deserialize_game(serialize_game(g));
    CHECK_FALSE(restored.can_ai_propose_trade(a,b));CHECK_FALSE(restored.can_ai_propose_trade(a,c));
    CHECK_FALSE(step_ai_trade(restored));
    park(restored,a);park(restored,b);park(restored,c);
    CHECK(restored.can_ai_propose_trade(a,b));CHECK(restored.can_ai_propose_trade(a,c));
}

TEST_CASE("AI initiation limit spans pre-roll, doubles and end-turn windows","[ai][trade][save]") {
    SetupRules r;
    r.trade_timing=TransactionTiming::between_and_own_turn;
    auto g=start(r,true,false,true,make_us_board(),true);
    const auto first=deal({20,{},{}},{0,{},{}});
    g.propose_ai_trade(first,g.preview_trade(first));
    g.reject_trade(b,g.pending_trade()->id);
    g.advanced_relocate(a,at(18));
    REQUIRE(g.roll_movement(a,DiceRoll{1,1}).outcome==MoveOutcome::landed);
    g.resolve_no_action_landing(a);
    REQUIRE(g.phase()==P::awaiting_roll);
    g=deserialize_game(serialize_game(g));
    CHECK_FALSE(g.can_ai_propose_trade(a,b));
    CHECK_FALSE(g.can_ai_propose_trade(a,c));
    park(g,a);
    REQUIRE(g.phase()==P::awaiting_turn_end);
    g=deserialize_game(serialize_game(g));
    CHECK_FALSE(g.can_ai_propose_trade(a,b));
    CHECK_FALSE(g.can_ai_propose_trade(a,c));
    for(const auto actor:{b,c}) {
        g.continue_turn(*g.current_player());
        REQUIRE(g.current_player()==actor);
        REQUIRE(g.phase()==P::between_turns);
        g.continue_turn(actor);
        park(g,actor);
    }
    g.continue_turn(c);
    REQUIRE(g.phase()==P::between_turns);
    CHECK(g.can_ai_propose_trade(a,b));
    g.propose_ai_trade(first,g.preview_trade(first));
    g.accept_trade(b,g.pending_trade()->id,g.pending_trade()->preview);
    CHECK_FALSE(g.can_ai_propose_trade(a,c));
    g.continue_turn(a);
    CHECK_FALSE(g.can_ai_propose_trade(a,b));
}

TEST_CASE("Trade-assisted debt recovery precedes bankruptcy and uses actual net cash","[ai][trade][debt]") {
    SetupRules r;r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=160;r.bank_budget=5000;
    auto g=start(r,true,true);
    buy(g,a,16);park(g,b);
    g.advanced_set_cash(a,0);land(g,a,4);(void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    const auto decision=step_ai_finance(g);REQUIRE(decision);
    CHECK(decision->kind==D::trade_propose);
    REQUIRE(g.pending_trade());
    const auto& p=g.pending_trade()->preview;
    CHECK(p.accounts[0].cash_after>=160);
    CHECK(g.player(a).cash==0);CHECK(g.property(at(16)).owner==a);
    auto restored=deserialize_game(serialize_game(g));
    // Genuine negotiation remains a decision for B, not an imposed sale.
    const auto response=step(restored);
    CHECK(response.kind==D::trade_accept);
    CHECK(restored.phase()==P::awaiting_debt);
    REQUIRE(restored.pending_debt());
    CHECK(restored.property(at(16)).owner==b);
    CHECK(step_ai_finance(restored)->kind==D::debt_pay);
    CHECK_FALSE(restored.pending_debt());
    check_conservation(restored);
}

TEST_CASE("Unfundable or refused debt trade falls through to normal bankruptcy","[ai][trade][debt]") {
    SetupRules r;r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=160;r.bankruptcy_auctions_enabled=false;
    auto g=start(r,true,false);
    buy(g,a,16);park(g,b);
    set_never(g,a);
    g.advanced_set_cash(a,0);land(g,a,4);(void)g.resolve_tax_landing(a);
    REQUIRE(g.pending_debt());
    CHECK(step_ai_finance(g)->kind==D::bankruptcy);
    CHECK_FALSE(g.player(a).active);
}

TEST_CASE("Historical mortgage fee and retained debt are visible in trade valuation","[ai][trade][mortgage]") {
    SetupRules r;r.bank_budget=5000;r.mortgage_transfer_mode=MortgageTransferMode::historical_choice;
    auto g=start(r,false,true);
    buy(g,a,16);park(g,b);g.mortgage(a,at(16));
    auto terms=deal({0,{at(16)},{}},{10,{},{}});
    terms.mortgage_choices={{at(16),MortgageTransferChoice::retain}};
    propose(g,terms);
    const auto op=trade_opportunity(g);REQUIRE(op);
    const auto& quote=accept_quote(*op);
    CHECK(quote.preview.accounts[1].mortgage_fees==9);
    CHECK(quote.actor.before.cash-quote.actor.after.cash==19);
    CHECK(quote.actor.after.groups[3].mortgage_debt==99);
    CHECK(quote.actor.after.groups[3].rent==0);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(g.property(at(16)).mortgage_principal==90);
    check_conservation(g);
}

TEST_CASE("Opponent's private controls cannot influence proposed actions and a human never dispatches","[ai][trade]") {
    auto g=reciprocal();
    const auto decision=choose_ai_action(g,RuleBasedTradePolicy{});
    const auto actions=trade_actions(*trade_opportunity(g));
    auto settings=g.player(b).advanced;settings.never_sell=true;settings.stupid=true;
    settings.sell_willingness=0;settings.cheat_probability=100;
    g.advanced_set_player_settings(b,settings);
    CHECK(choose_ai_action(g,RuleBasedTradePolicy{})==decision);
    CHECK(trade_actions(*trade_opportunity(g))==actions);
    g.advanced_set_controller(a,ControllerKind::human);
    CHECK_FALSE(trade_opportunity(g));CHECK_FALSE(step_ai_trade(g));
}

TEST_CASE("Cash-only incoming gifts can be accepted while demands and reserve breaches are rejected","[ai][trade]") {
    auto g=start({},false,true);
    propose(g,deal({100,{},{}},{0,{},{}}));
    CHECK(step(g).kind==D::trade_accept);
    propose(g,deal({0,{},{}},{50,{},{}}));
    CHECK(step(g).kind==D::trade_reject);
    buy(g,a,16);park(g,b);g.advanced_set_cash(b,50);
    propose(g,deal({0,{at(16)},{}},{49,{},{}}));
    CHECK(step(g).kind!=D::trade_accept);
}

TEST_CASE("AI trade selection never consumes movement or deck random streams","[ai][trade]") {
    auto g=reciprocal();
    const auto bytes=serialize_game(g);
    auto copy=g;
    const auto before=choose_ai_action(g,RuleBasedTradePolicy{});
    const auto after=choose_ai_action(copy,RuleBasedTradePolicy{});
    CHECK(before==after);CHECK(serialize_game(g)==bytes);CHECK(serialize_game(copy)==bytes);
}

TEST_CASE("Jail cards participate in valuation and do not disguise an outright deed sale","[ai][trade][cards]") {
    SetupRules r;r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    auto g=start(r,false,true);
    land(g,a,7);(void)g.draw_card(a);buy(g,b,16);
    REQUIRE(g.player(a).jail_cards.size()==1U);
    const auto card=g.player(a).jail_cards.front();
    set_never(g,b);
    propose(g,deal({500,{}, {card}},{0,{at(16)},{}}));
    CHECK(step(g).kind==D::trade_reject);
    CHECK(g.player(a).jail_cards.size()==1U);
    CHECK(g.property(at(16)).owner==b);
    // Giving a card plus cash is a valid multi-asset transaction, not a loan.
    propose(g,deal({5,{}, {card}},{0,{},{}}));
    const auto op=trade_opportunity(g);REQUIRE(op);
    const auto& q=accept_quote(*op);
    CHECK(q.actor.after.jail_card_value==r.jail_fine);
    CHECK(q.peer.after.jail_card_value==0);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(g.player(b).jail_cards==std::vector<JailReleaseCard>{card});
    CHECK(g.player(a).jail_cards.empty());
    CHECK(serialize_game(deserialize_game(serialize_game(g)))==serialize_game(g));
}

TEST_CASE("Off-turn debtor can offer a rescue to the current human without usurping their response","[ai][trade][debt]") {
    SetupRules r;r.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test collection",CardAction::collect_each,160,0,{}}}};
    auto g=start(r,false,true);
    park(g,a);buy(g,b,16);
    g.advanced_set_cash(b,0);land(g,a,7);(void)g.draw_card(a);
    REQUIRE(g.pending_debt()->payer==b);
    CHECK(g.current_player()==a);
    REQUIRE(step_ai_finance(g)->kind==D::trade_propose);
    REQUIRE(g.pending_trade());
    CHECK(g.pending_trade()->preview.terms.proposer==b);
    CHECK(g.pending_trade()->preview.terms.recipient==a);
    CHECK_FALSE(step_ai_trade(g));
    const auto preview=g.pending_trade()->preview;
    g.accept_trade(a,g.pending_trade()->id,preview);
    CHECK(g.phase()==P::awaiting_debt);
    CHECK(step_ai_finance(g)->kind==D::debt_pay);
    CHECK_FALSE(g.pending_debt());
}

TEST_CASE("Rejected rescue proposal cannot repeat after save and falls back to bankruptcy","[ai][trade][debt][save]") {
    SetupRules r;r.income_tax_mode=IncomeTaxMode::flat;r.income_flat=160;r.bankruptcy_auctions_enabled=false;
    auto g=start(r,true,false);
    buy(g,a,16);park(g,b);g.advanced_set_cash(a,0);land(g,a,4);(void)g.resolve_tax_landing(a);
    REQUIRE(step_ai_finance(g)->kind==D::trade_propose);
    g.reject_trade(b,g.pending_trade()->id);
    auto copy=deserialize_game(serialize_game(g));
    CHECK_FALSE(copy.can_ai_propose_trade(a,b));
    CHECK(step_ai_finance(copy)->kind==D::bankruptcy);
    CHECK_FALSE(copy.player(a).active);
}

TEST_CASE("Trade quotes reflect group redistribution and retained cost basis exactly","[ai][trade][redistribution]") {
    SetupRules r;r.require_complete_group=false;r.bank_budget=5000;
    auto g=start(r,false,true);
    buy(g,a,1);buy(g,b,3);
    park(g,a);
    for(unsigned i=0;i<3U;++i) g.build(b,at(3),g.preview_build(b,at(3)));
    park(g,b);
    auto terms=deal({0,{at(1)},{}},{10,{},{}});
    propose(g,terms);
    const auto op=trade_opportunity(g);REQUIRE(op);
    const auto& q=accept_quote(*op);
    REQUIRE(q.preview.development.size()==2U);
    CHECK(q.actor.before.groups[0].development_basis==q.actor.after.groups[0].development_basis);
    CHECK(q.actor.before.groups[0].owned==1U);CHECK(q.actor.after.groups[0].owned==2U);
    CHECK(q.actor.after.groups[0].rent<q.actor.before.groups[0].rent);
    CHECK_FALSE(evaluate_trade(q,*g.player(b).personality,g.player(b).advanced).acceptable);
    CHECK(step(g).kind==D::trade_reject);
    CHECK(g.property(at(1)).owner==a);
    terms.offered.cash=300;terms.requested.cash=0;
    propose(g,terms);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(g.property(at(1)).development_costs.size()+g.property(at(3)).development_costs.size()==3U);
    check_conservation(g);
}

TEST_CASE("Unrepresentable strategic utility conservatively declines rather than wrapping","[ai][trade]") {
    TradeQuote q{};
    q.action={D::trade_accept};
    q.actor.player=b;q.peer.player=a;q.preview.terms=deal({0,{at(16)},{}},{0,{},{}});
    auto& group=q.actor.after.groups[3];
    group.group=GroupId::orange;group.owned=1;group.total=3;
    group.price=std::numeric_limits<Money>::max();group.rent=std::numeric_limits<Money>::max();
    const auto p=make_predefined_ai_profile("normal");
    CHECK_FALSE(evaluate_trade(q,p.personality,p.settings).acceptable);
}

TEST_CASE("Trade valuation increases willingness under liquidity pressure and rewards the fourth railroad","[ai][trade]") {
    const AiPersonality personality{"Neutral",AiDifficulty::normal,{GroupId::orange,GroupId::railroad}};
    AdvancedPlayerSettings settings{};settings.sell_willingness=20;
    TradeQuote q{};q.action={D::trade_accept};q.actor.player=b;q.peer.player=a;
    q.preview.terms=deal({175,{},{}},{0,{at(16)},{}});
    q.actor.before.cash=1000;q.actor.after.cash=1175;
    q.actor.before.reserve=q.actor.after.reserve=100;
    q.actor.before.groups[3]={GroupId::orange,1,3,100,0,0,10};
    q.actor.after.groups[3]={GroupId::orange,0,3,0,0,0,0};
    CHECK_FALSE(evaluate_trade(q,personality,settings).acceptable);
    q.actor.before.cash=0;q.actor.after.cash=175;
    CHECK(evaluate_trade(q,personality,settings).acceptable);
    q.actor.before.cash=1000;q.actor.after.cash=1175;
    settings.sell_willingness=100;
    CHECK(evaluate_trade(q,personality,settings).acceptable);

    TradeQuote rail{};rail.actor.player=b;rail.peer.player=a;
    rail.action={D::trade_accept};rail.preview.terms=deal({0,{at(5)},{}},{200,{},{}});
    rail.actor.before.cash=1000;rail.actor.after.cash=800;
    rail.actor.before.groups[8]={GroupId::railroad,2,4,400,0,0,100};
    rail.actor.after.groups[8]={GroupId::railroad,3,4,600,0,0,300};
    const auto third=evaluate_trade(rail,personality,settings).gain;
    rail.actor.before.groups[8]=rail.actor.after.groups[8];
    rail.actor.after.groups[8]={GroupId::railroad,4,4,800,0,0,800};
    const auto fourth=evaluate_trade(rail,personality,settings).gain;
    CHECK(fourth>third);
    // Identical public rent and asset facts at the same preference rank:
    // no railroad-only bonus beyond ordinary completion and actual rent.
    auto street=rail;
    street.actor.before.groups[8].group=GroupId::brown;
    street.actor.after.groups[8].group=GroupId::brown;
    auto equivalent=personality;
    equivalent.preferences[1]=GroupId::brown;
    CHECK(evaluate_trade(street,equivalent,settings).gain==fourth);
}

TEST_CASE("Omitted groups are not actively sought but a favorable unsolicited acquisition can be accepted","[ai][trade]") {
    SetupRules r;r.advanced_controls_enabled=true;r.go_salary=0;
    auto profile=make_predefined_ai_profile("normal");profile.personality.preferences={GroupId::orange};
    GameState g(make_us_board(),r,{{"A",ControllerKind::predefined_ai,"custom",profile},
        {"B",ControllerKind::human,{}}},913);
    g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
    buy(g,a,16);buy(g,b,1);
    const auto op=trade_opportunity(g);REQUIRE(op);
    CHECK(std::none_of(op->quotes.begin(),op->quotes.end(),[](const auto& q){
        return !q.preview.terms.requested.deeds.empty();
    }));
    park(g,a);
    TradeTerms gift{b,a,{0,{at(1)},{}},{0,{},{}},{}};
    propose(g,gift);
    CHECK(step(g).kind==D::trade_accept);
    CHECK(g.property(at(1)).owner==a);
}

TEST_CASE("Automated round four recipient can accept or decline but never issue a fifth counter","[ai][trade]") {
    auto g=start({},true,false);
    buy(g,a,16);buy(g,b,18);
    const auto first=deal({500,{},{}},{0,{at(18)},{}});
    const TradeTerms low{b,a,{1,{},{}},{0,{at(16)},{}},{}};
    propose(g,first);
    g.counter_trade(b,g.pending_trade()->id,low,g.preview_trade(low));
    g.counter_trade(a,g.pending_trade()->id,first,g.preview_trade(first));
    g.counter_trade(b,g.pending_trade()->id,low,g.preview_trade(low));
    REQUIRE(g.pending_trade()->round==ai_trade_round_limit);
    const auto op=trade_opportunity(g);REQUIRE(op);
    CHECK(std::none_of(op->quotes.begin(),op->quotes.end(),[](const auto& q){return q.action.kind==D::trade_counter;}));
    CHECK(step(g).kind==D::trade_reject);
}

TEST_CASE("Reciprocal dark-blue trade cannot extract the AI's development capital","[ai][trade][negotiation]") {
    auto g=start({},false,true);
    buy(g,a,6);buy(g,b,8);
    buy(g,a,9);buy(g,b,37);
    buy(g,a,39);park(g,b);
    g.advanced_set_cash(a,1000);g.advanced_set_cash(b,1500);
    const auto expensive=deal({0,{at(39)},{}},{750,{at(8)},{}}); // AI receives Boardwalk
    for(const auto difficulty:{AiDifficulty::normal,AiDifficulty::hard}) {
        auto next=g;next.advanced_set_ai_difficulty(b,difficulty);
        propose(next,expensive);
        const auto bytes=serialize_game(next);
        const auto op=trade_opportunity(next);REQUIRE(op);
        const auto& q=accept_quote(*op);
        const auto e=evaluate_trade(q,*next.player(b).personality,next.player(b).advanced);
        CHECK(q.actor.after.groups[7].owned==2U);
        CHECK(q.peer.after.groups[1].owned==3U);
        CHECK(q.actor.after.groups[7].development_cost_two==800);
        CHECK(q.actor.after.groups[7].development_cost_three==1200);
        CHECK(e.development_shortfall>0);
        CHECK_FALSE(e.acceptable);
        auto saved=deserialize_game(bytes);
        const auto response=step(next);
        CHECK(response==step(saved));
        CHECK(response.kind!=D::trade_accept);
        if(response.kind==D::trade_counter) {
            REQUIRE(response.trade_terms);
            const auto& counter=*response.trade_terms;
            CHECK(counter.offered.cash<750);
            const auto counter_quote=std::find_if(op->quotes.begin(),op->quotes.end(),[&](const auto& candidate){
                return candidate.action==response;
            });
            REQUIRE(counter_quote!=op->quotes.end());
            CHECK(evaluate_trade(*counter_quote,*next.player(b).personality,next.player(b).advanced).development_shortfall==0);
        }
        CHECK(next.rng_state()==g.rng_state());
    }
    // A reasonable cash-neutral swap still benefits both participants, and
    // must not be rejected just because both receive a complete set.
    for(const auto difficulty:{AiDifficulty::normal,AiDifficulty::hard}) {
        auto next=g;next.advanced_set_ai_difficulty(b,difficulty);
        propose(next,deal({0,{at(39)},{}},{0,{at(8)},{}}));
        CHECK(step(next).kind==D::trade_accept);
        CHECK(next.property(at(39)).owner==b);
        CHECK(next.property(at(8)).owner==a);
    }
    // The same swap with substantially more available cash is not vetoed
    // by the development-capital guard merely because an opponent completes.
    g.advanced_set_cash(b,5000);
    g.advanced_set_ai_difficulty(b,AiDifficulty::hard);
    propose(g,expensive);
    const auto op=trade_opportunity(g);REQUIRE(op);
    CHECK(evaluate_trade(accept_quote(*op),*g.player(b).personality,g.player(b).advanced).development_shortfall==0);
}

TEST_CASE("Trade development opportunity is progressive and limited by physical house stock","[ai][trade][negotiation]") {
    SetupRules r;r.house_limit=2;
    auto g=start(r,false,true);
    buy(g,a,39);buy(g,b,37);
    park(g,a);park(g,b);
    g.advanced_set_cash(b,1500);
    propose(g,deal({0,{at(39)},{}},{0,{},{}}));
    const auto op=trade_opportunity(g);REQUIRE(op);
    const auto& group=accept_quote(*op).actor.after.groups[7];
    CHECK(group.development_cost_two==400);
    CHECK(group.development_cost_three==400);
    CHECK(group.affordable_development_gain>0);
    CHECK(group.affordable_development_gain<1100);
    // With unlimited stock (but not enough cash for a full three-house
    // development), a quote still recognizes the first affordable houses.
    auto partial=start({},false,true);
    buy(partial,a,39);buy(partial,b,37);park(partial,a);park(partial,b);
    partial.advanced_set_cash(b,800);
    propose(partial,deal({0,{at(39)},{}},{0,{},{}}));
    const auto partial_op=trade_opportunity(partial);REQUIRE(partial_op);
    const auto& p=accept_quote(*partial_op).actor.after.groups[7];
    CHECK(p.development_cost_three==1200);
    CHECK(p.affordable_development_gain>0);
    CHECK(p.affordable_development_gain<1100);
}

TEST_CASE("Trade policy distinguishes development funding, difficulty and negotiating preferences","[ai][trade][negotiation]") {
    TradeQuote q{};q.action={D::trade_accept};q.actor.player=b;q.peer.player=a;
    q.preview.terms=deal({0,{at(39)},{}},{500,{at(8)},{}});
    q.actor.before.cash=1500;q.actor.after.cash=1000;
    q.actor.before.reserve=q.actor.after.reserve=300;
    q.actor.before.groups[7]={GroupId::dark_blue,1,2,350,0,0,35};
    q.actor.after.groups[7]={GroupId::dark_blue,2,2,750,0,0,160,450,800,1200};
    const auto easy=make_predefined_ai_profile("easy");
    const auto normal=make_predefined_ai_profile("normal");
    const auto hard=make_predefined_ai_profile("hard");
    const auto stupid=make_predefined_ai_profile("stupid");
    CHECK(evaluate_trade(q,easy.personality,easy.settings).development_shortfall==0);
    CHECK(evaluate_trade(q,stupid.personality,stupid.settings).development_shortfall==0);
    CHECK(evaluate_trade(q,normal.personality,normal.settings).development_shortfall==100);
    CHECK(evaluate_trade(q,hard.personality,hard.settings).development_shortfall==500);
    q.wealth_horizon=true;
    CHECK(evaluate_trade(q,hard.personality,hard.settings).development_shortfall==0);
    q.wealth_horizon=false;q.actor.after.cash=1500;
    const auto original=evaluate_trade(q,normal.personality,normal.settings);
    q.action={D::trade_counter};q.negotiation_value=600;q.negotiation_round=1;
    auto reluctant=normal.settings;reluctant.sell_willingness=10;
    const auto initial=evaluate_trade(q,normal.personality,normal.settings);
    CHECK(initial.margin<original.margin);
    CHECK(evaluate_trade(q,normal.personality,reluctant).margin<initial.margin);
    q.negotiation_round=3;
    CHECK(evaluate_trade(q,normal.personality,normal.settings).margin>initial.margin);
}

TEST_CASE("Early isolated deeds do not trigger speculative unsolicited trades","[ai][trade][initiative]") {
    auto g=start({},true,false);
    buy(g,a,16);buy(g,b,31);
    const auto bytes=serialize_game(g);
    const auto op=trade_opportunity(g);REQUIRE(op);
    REQUIRE_FALSE(op->quotes.empty());
    CHECK_FALSE(step_ai_trade(g));
    CHECK_FALSE(g.pending_trade());
    CHECK(serialize_game(g)==bytes);
    // A genuine reciprocal completion remains actionable immediately.
    auto strong=reciprocal();
    REQUIRE(step_ai_trade(strong));
    CHECK(strong.pending_trade());
}

TEST_CASE("Abundant bank deeds discourage marginal trades until the market tightens","[ai][trade][initiative]") {
    auto g=start({},true,false);
    buy(g,a,8);buy(g,b,6);
    buy(g,a,1);buy(g,b,37);
    buy(g,a,12);park(g,b);
    auto op=trade_opportunity(g);REQUIRE(op);
    REQUIRE_FALSE(op->quotes.empty());
    CHECK(op->bank_owned_deed_percent==82U); // five of 28 deeds purchased
    const auto bytes=serialize_game(g);
    CHECK_FALSE(step_ai_trade(g));
    CHECK(serialize_game(g)==bytes);

    // Hold the proposed transaction and both portfolios constant to isolate
    // the value of alternative acquisitions from the public bank supply.
    const auto choose=[&](const TradeOpportunity& market) {
        return RuleBasedTradePolicy{}.choose_with_trade(*g.player(a).personality,
            g.player(a).advanced,market.context,{},market);
    };
    CHECK_FALSE(choose(*op));
    CHECK(op->cheapest_bank_deed[1]==120);
    op->bank_owned_deed_percent=40;
    CHECK_FALSE(choose(*op));
    // An unaffordable bank deed cannot substitute for an exchange.
    op->cheapest_bank_deed[1]=g.player(a).cash+1;
    CHECK(choose(*op));
    // The same partial group is now blocked by rival ownership; the bank
    // no longer offers a route to it, making negotiation worthwhile.
    op->cheapest_bank_deed[1].reset();
    CHECK(choose(*op));
    op->bank_owned_deed_percent=0;
    op->cheapest_bank_deed={};
    CHECK(choose(*op));
}

TEST_CASE("Rejected AI offer is reconsidered for economic changes not elapsed moves","[ai][trade][initiative][save]") {
    auto g=reciprocal();
    const auto t=deal({0,{at(13)},{}},{0,{at(19)},{}});
    g.propose_ai_trade(t,g.preview_trade(t));
    g.reject_trade(b,g.pending_trade()->id);
    CHECK(g.repeats_rejected_ai_trade(t));
    auto restored=deserialize_game(serialize_game(g));
    CHECK(restored.repeats_rejected_ai_trade(t));
    // No salary, property or other relevant change occurs on these moves.
    park(restored,a);park(restored,b);
    CHECK(restored.can_ai_propose_trade(a,b));
    CHECK(restored.repeats_rejected_ai_trade(t));
    auto better=t;better.offered.cash=50;
    CHECK_FALSE(restored.repeats_rejected_ai_trade(better));
    const auto op=trade_opportunity(restored);REQUIRE(op);
    CHECK(std::none_of(op->quotes.begin(),op->quotes.end(),[&](const auto& q) {
        return q.action.trade_terms==t;
    }));
    // Changing the cash balance while still solvent is not a reason to
    // bombard the same recipient with alternate compensation bundles.
    restored.advanced_set_cash(b,restored.player(b).cash+100);
    CHECK(restored.repeats_rejected_ai_trade(t));
    auto alternative=t;alternative.offered.deeds={at(16)};
    CHECK(restored.repeats_rejected_ai_trade(alternative));
    restored.mortgage(a,at(16)); // affected orange group changes
    CHECK_FALSE(restored.repeats_rejected_ai_trade(t));
}
