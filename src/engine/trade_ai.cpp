#include "property_game/trade_ai.hpp"
#include "property_game/acquisition_ai.hpp"
#include "ai_strategy.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace property_game {
namespace {
using D=DecisionKind;
using P=TurnPhase;
constexpr Money maximum=std::numeric_limits<Money>::max();
constexpr Money minimum=std::numeric_limits<Money>::min();
const AiPersonality neutral{"Public estimate",AiDifficulty::normal,default_ai_preferences()};
const AdvancedPlayerSettings neutral_settings{};

bool supported_group(GroupId group) {
    return group>=GroupId::brown && group<=GroupId::utility;
}
std::size_t index(GroupId g) {
    if(!supported_group(g)) throw std::invalid_argument("Unsupported trade valuation group");
    return static_cast<std::size_t>(g)-1U;
}
Money percent(Money value,Money rate) {
    if(value<0 || rate<0) throw std::logic_error("Negative trade valuation input");
    if(rate==0) return 0;
    if(value/100>maximum/rate) throw std::overflow_error("Trade valuation overflow");
    return checked_add((value/100)*rate,(value%100)*rate/100);
}
Money add(Money a,Money b) { return checked_add(a,b); }
Money sub(Money a,Money b) { return checked_subtract(a,b); }
Money shortfall(Money cash,Money reserve) { return std::max(Money{0},reserve-cash); }
bool complete(const TradeGroupFacts& f) { return f.total>0 && f.owned==f.total; }
std::size_t sets(const TradePortfolio& p) {
    return static_cast<std::size_t>(std::count_if(p.groups.begin(),p.groups.end(),complete));
}
std::size_t newly_completed(const TradeSideFacts& side) {
    std::size_t count=0;
    for(std::size_t i=0;i<side.before.groups.size();++i)
        if(!complete(side.before.groups[i]) && complete(side.after.groups[i])) ++count;
    return count;
}
Money weight(GroupId g,const AiPersonality& p,const AdvancedPlayerSettings& s,bool public_estimate) {
    if(s.stupid) return static_cast<Money>(detail::prestige(g));
    if(public_estimate) return 100;
    const auto it=std::find(p.preferences.begin(),p.preferences.end(),g);
    if(it==p.preferences.end()) return 75;
    return 120-2*static_cast<Money>(std::distance(p.preferences.begin(),it));
}
Money group_value(const TradeGroupFacts& g,const AiPersonality& p,const AdvancedPlayerSettings& s,bool public_estimate) {
    const auto w=weight(g.group,p,s,public_estimate);
    Money base=percent(g.price,w);
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    Money premium=0;
    if(complete(g)) premium=percent(base,tuning.trade_complete);
    else if(g.owned>1) premium=percent(base,tuning.trade_partial);
    // Actual group-wide potential rent plus tracked capital basis. In
    // particular, do not conceal a redistribution rent loss behind a face cap.
    const Money rent=percent(g.rent,tuning.trade_rent);
    const Money investment=public_estimate?percent(g.affordable_development_gain,25):
        s.stupid?0:percent(g.affordable_development_gain,p.difficulty==AiDifficulty::hard?50:
                                                p.difficulty==AiDifficulty::normal?25:10);
    return sub(add(add(add(add(base,premium),percent(rent,w)),g.development_basis),investment),g.mortgage_debt);
}
Money portfolio_delta(const TradeSideFacts& f,const AiPersonality& p,const AdvancedPlayerSettings& s,bool public_estimate) {
    Money result=sub(f.after.jail_card_value,f.before.jail_card_value);
    for(std::size_t i=0;i<f.before.groups.size();++i) {
        const auto& b=f.before.groups[i];const auto& a=f.after.groups[i];
        // Unchanged large holdings do not make an otherwise small deal unscorable.
        if(b.owned==a.owned && b.price==a.price && b.mortgage_debt==a.mortgage_debt &&
            b.development_basis==a.development_basis && b.rent==a.rent &&
            b.affordable_development_gain==a.affordable_development_gain) continue;
        result=add(result,sub(group_value(a,p,s,public_estimate),group_value(b,p,s,public_estimate)));
    }
    return result;
}
bool has_assets(const TradeBundle& b) { return !b.deeds.empty() || !b.jail_cards.empty(); }
bool outright_sale(const TradeBundle& give,const TradeBundle& take) {
    return !give.deeds.empty() && take.deeds.empty();
}
const TradeBundle& gives(const TradeTerms& t,PlayerId id) { return t.proposer==id?t.offered:t.requested; }
const TradeBundle& takes(const TradeTerms& t,PlayerId id) { return t.proposer==id?t.requested:t.offered; }

// Reserve a realistic portion of cash that was available before negotiating.
// An otherwise unfundable set is not forbidden: retain a part of available
// capital rather than requiring money the player never had.
Money development_floor(const TradeSideFacts& side,const AiPersonality& p,
                        const AdvancedPlayerSettings& s,bool public_estimate) {
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    if(tuning.development_capital==0U) return 0;
    Money cost=0;
    Money preferred_cost=0;
    for(std::size_t i=0;i<side.after.groups.size();++i) {
        const auto& a=side.after.groups[i];
        if(complete(side.before.groups[i]) || !complete(a)) continue;
        const auto target=tuning.style==detail::AiStyle::hard?a.development_cost_three:a.development_cost_two;
        cost=add(cost,target);
        if(weight(a.group,p,s,public_estimate)>=110) preferred_cost=add(preferred_cost,target);
    }
    if(cost==0) return 0;
    // A preferred set merits slightly more retained development funding.
    const auto fraction=static_cast<Money>(tuning.development_capital)+(preferred_cost>0?10:0);
    const auto prior=std::max(Money{0},side.before.cash-side.before.reserve);
    const auto capital=cost<=prior?cost:percent(prior,fraction);
    return add(side.after.reserve,capital);
}
Money development_gain(const TradeSideFacts& side,bool newly_only) {
    Money best=0;
    for(std::size_t i=0;i<side.after.groups.size();++i) {
        const auto& a=side.after.groups[i];const auto& b=side.before.groups[i];
        if(newly_only && complete(b)) continue;
        // Several groups compete for the same cash and bank stock. Use the
        // largest incremental opportunity rather than double-counting cash.
        best=std::max(best,sub(a.affordable_development_gain,b.affordable_development_gain));
    }
    return best;
}
Money bargaining_margin(const TradeQuote& q,const AiPersonality& p,const AdvancedPlayerSettings& s) {
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    if(tuning.counter_margin==0U || q.negotiation_value==0) return 0;
    const auto reluctance=(100U-std::min(100U,s.sell_willingness))/20U;
    const auto rate=tuning.counter_margin+reluctance;
    const auto initial=std::max(Money{1},percent(q.negotiation_value,rate));
    return q.negotiation_round>=3U?std::max(Money{1},initial/2):initial;
}

// A completed street group offers a different strategic opportunity from
// passive railroad/utility rent: immediately fundable construction.
bool productive_completion(const TradeSideFacts& side) {
    for(std::size_t i=0;i<side.before.groups.size();++i) {
        const auto& after=side.after.groups[i];
        if(!complete(side.before.groups[i]) && complete(after) &&
           after.group!=GroupId::railroad && after.group!=GroupId::utility &&
           after.affordable_development_gain>0) return true;
    }
    return false;
}

// Initiative is more selective than responding to a genuine offer. Consider
// what the player could acquire at face value by continuing ordinary play,
// using only public unowned deeds and cash above the player's reserve.
bool worth_initiating(const TradeQuote& q, const TradeEvaluation& own,
                      const TradeEvaluation& peer, const TradeOpportunity& market) {
    if(q.action.kind!=D::trade_propose || own.debt_funded) return true;
    const auto& us=q.actor;
    const auto& them=q.peer;
    const bool completion=productive_completion(us);
    bool blocked_progress=false;
    const auto capital=std::max(Money{0},us.before.cash-us.before.reserve);
    for(std::size_t i=0;i<us.before.groups.size();++i) {
        const auto& before=us.before.groups[i];const auto& after=us.after.groups[i];
        if(after.owned<=before.owned || (before.owned==0 && !complete(after))) continue;
        // If buying an unowned deed can advance this same group while
        // preserving reserves, retain that option rather than initiating a
        // speculative exchange. A complete group cannot have this alternative.
        const auto& bank_price=market.cheapest_bank_deed[i];
        if(complete(after) || !bank_price || *bank_price>capital) blocked_progress=true;
    }
    const auto shortage=shortfall(us.before.cash,us.before.reserve);
    const auto improvement=shortage-shortfall(us.after.cash,us.after.reserve);
    try {
        const auto relief=shortage>0 && improvement>=
            std::min(shortage,std::max(Money{1},percent(q.negotiation_value,25)));
        if(!completion && !blocked_progress && !relief) return false;
        const bool reciprocal=completion && productive_completion(them);
        // When many deeds remain, acquiring them without giving a rival
        // assets is valuable. Only reciprocal fundable street completions
        // bypass the market premium; passive rent sets do not.
        const auto supply=static_cast<Money>(std::min(100U,market.bank_owned_deed_percent));
        const auto availability=supply*supply;
        const Money own_premium=reciprocal?0:((completion?12:relief?6:20)*availability)/10000;
        const Money peer_premium=reciprocal?0:((relief?4:8)*availability)/10000;
        const Money own_rate=(completion?3:relief?8:15)+own_premium;
        const Money peer_rate=(reciprocal?2:completion?4:8)+peer_premium;
        return own.margin>=std::max(Money{1},percent(q.negotiation_value,own_rate)) &&
            peer.margin>=std::max(Money{1},percent(q.negotiation_value,peer_rate));
    } catch(const std::overflow_error&) { return false; }
}

TradeEvaluation score(const TradeQuote& q,const AiPersonality& p,const AdvancedPlayerSettings& s,bool peer) {
    const auto& us=peer?q.peer:q.actor;
    const auto& them=peer?q.actor:q.peer;
    const auto& outgoing=gives(q.preview.terms,us.player);
    const auto& incoming=takes(q.preview.terms,us.player);
    TradeEvaluation e{};
    try {
        const auto tuning=detail::strategy(p.difficulty,s.stupid);
        const bool wealth=q.wealth_horizon && !s.stupid && p.difficulty!=AiDifficulty::easy;
        const auto cash=sub(us.after.cash,us.before.cash);
        const auto assets=wealth?sub(sub(us.after.book_net_worth,us.before.book_net_worth),cash):
            portfolio_delta(us,p,s,peer);
        e.gain=add(cash,assets);
        e.margin=e.gain;
        bool hard_refusal=false;
        const bool emergency=us.debt && us.before.cash<*us.debt;
        e.debt_funded=emergency && us.after.cash>=*us.debt;
        const auto own_new=newly_completed(us);
        const auto rival_new=newly_completed(them);
        if(!s.stupid && outright_sale(outgoing,incoming) && (s.never_sell || s.sell_willingness==0))
            hard_refusal=true;
        // Preserve the sole complete group except for a genuine debt rescue
        // or a reciprocal newly completed group.
        if(!s.stupid && !emergency && sets(us.before)==1U && sets(us.after)==0U) hard_refusal=true;
        if(!s.stupid && outright_sale(outgoing,incoming) && assets<0 && !emergency) {
            const auto reluctance=static_cast<Money>(100U-std::min(s.sell_willingness,100U));
            const auto rate=us.before.cash<us.before.reserve?reluctance/4:reluctance/2;
            e.margin=sub(e.margin,percent(sub(0,assets),rate));
        }
        // Initiators need an advantage rather than generating economically
        // inert proposals. A group conceded without reciprocal completion
        // requires additional compensation.
        if(!peer && q.preview.terms.proposer==us.player && q.action.kind==D::trade_propose)
            e.margin=sub(e.margin,1);
        if(!wealth && !s.stupid && rival_new>own_new && has_assets(outgoing) && !emergency) {
            const auto rival_assets=portfolio_delta(them,neutral,neutral_settings,true);
            if(rival_assets>0) {
                e.margin=sub(e.margin,percent(rival_assets,tuning.rival_completion));
            }
        }
        // Hard compares its own gain with the rival's estimated total net
        // gain even when no set changes hands. No private strategy is used.
        if(!peer && !emergency && tuning.rival_gain!=0U &&
            (has_assets(outgoing) || outgoing.cash>0)) {
            const auto rival_net=wealth?sub(them.after.book_net_worth,them.before.book_net_worth):
                add(portfolio_delta(them,neutral,neutral_settings,true),sub(them.after.cash,them.before.cash));
            if(rival_net>0) e.margin=sub(e.margin,percent(rival_net,tuning.rival_gain));
        }
        if(!wealth && !emergency && !s.stupid) {
            // The completed group should not be bought at the cost of
            // forfeiting the ability to build. This also catches transfer fees.
            if(cash<0 && own_new>0) {
                const auto floor=development_floor(us,p,s,peer);
                if(floor>0) e.development_shortfall=shortfall(us.after.cash,floor);
                if(e.development_shortfall>0) hard_refusal=true;
            }
            if(tuning.rival_development!=0U && (has_assets(outgoing) || outgoing.cash>0)) {
                const bool limited=tuning.style==detail::AiStyle::normal;
                if(!limited || rival_new>0) {
                    const auto advantage=std::max(Money{0},sub(development_gain(them,limited),development_gain(us,limited)));
                    e.margin=sub(e.margin,percent(advantage,tuning.rival_development));
                }
            }
        }
        // Counteroffers are opening/negotiating positions, not disclosure of
        // the exact reservation price. Later rounds allow some concession.
        if(!peer && !emergency && q.action.kind==D::trade_counter)
            e.margin=sub(e.margin,bargaining_margin(q,p,s));
        if(emergency) {
            // A funded escape from otherwise imminent insolvency can justify a
            // loss, but not violating Never Sell. Partial voluntary responses
            // must still increase liquidity and have nonnegative value.
            e.acceptable=!hard_refusal && cash>0 && (e.debt_funded || e.margin>=0);
            if(!peer && q.action.kind==D::trade_propose && !e.debt_funded) e.acceptable=false;
        } else {
            const auto before_short=shortfall(us.before.cash,us.before.reserve);
            const auto after_short=shortfall(us.after.cash,us.after.reserve);
            // Stupid can accept a modestly bad incoming asset deal. This is
            // bounded by its simplified net portfolio change and never
            // licenses pure cash demands, gifts of its own assets for nothing,
            // speculative emergency sales, or reserve/engine violations.
            Money allowance=0;
            if(!peer && q.action.kind==D::trade_accept && tuning.adverse_trade_allowance!=0U &&
                (has_assets(outgoing) || has_assets(incoming)) &&
                (cash>0 || has_assets(incoming))) {
                allowance=percent(assets<0?sub(0,assets):assets,tuning.adverse_trade_allowance);
            }
            e.acceptable=!hard_refusal && after_short<=before_short && e.margin>=-allowance &&
                (e.gain>0 || own_new>0 || cash>0 || (allowance>0 && has_assets(incoming)));
        }
    } catch(const std::overflow_error&) {
        return {};
    }
    return e;
}

std::optional<Money> debt_for(const GameState& g,PlayerId id) {
    if(g.pending_debt() && g.pending_debt()->payer==id) return g.pending_debt()->amount;
    return std::nullopt;
}
TradePortfolio portfolio(const GameState& g,PlayerId id,AiDifficulty difficulty,bool stupid=false) {
    TradePortfolio result{};
    const auto& seat=g.player(id);
    result.cash=seat.cash;
    if(detail::short_wealth_horizon(g)) result.book_net_worth=g.book_net_worth(id);
    result.reserve=estimate_ai_cash_reserve(g,id,difficulty,stupid);
    const Money fine=g.rules().jail_fine;
    if(!seat.jail_cards.empty()) result.jail_card_value=fine;
    if(seat.jail_cards.size()>1U) result.jail_card_value=add(result.jail_card_value,fine/2);
    struct HouseStep { std::size_t level; Money cost; Money gain; };
    std::array<std::vector<HouseStep>,10> steps;
    std::array<bool,10> blocked{};
    const auto target=std::min<std::size_t>(3,g.rules().houses_before_hotel);
    for(const auto& space:g.board().spaces()) {
        if(!space.deed) continue;
        const auto i=index(space.deed->group);
        auto& group=result.groups[i];
        group.group=space.deed->group;
        ++group.total;
        const auto& property=g.property(space.id);
        if(property.owner!=id) continue;
        ++group.owned;
        group.price=add(group.price,space.deed->price);
        if(property.mortgage_principal)
            group.mortgage_debt=add(group.mortgage_debt,add(*property.mortgage_principal,property.mortgage_interest_due));
        for(const auto& unit:property.development_costs) group.development_basis=add(group.development_basis,unit.cost);
        const auto current_rent=g.quote_ordinary_rent(space.id,g.rules().dice_sides+1U);
        group.rent=add(group.rent,current_rent);
        if(space.kind!=SpaceKind::street || property.mortgage_principal) blocked[i]=true;
        else if(property.development_costs.size()<target) {
            const auto& schedule=std::get<StreetRents>(space.deed->rents);
            auto prior_rent=current_rent;
            for(std::size_t level=property.development_costs.size();level<target;++level) {
                const auto rent=schedule.by_level[level+1U];
                steps[i].push_back({level+1U,schedule.house_cost,std::max(Money{0},sub(rent,prior_rent))});
                prior_rent=rent;
            }
        }
    }
    if(!seat.jailed || g.rules().jailed_can_build_sell) {
        for(std::size_t i=0;i<result.groups.size();++i) {
            auto& facts=result.groups[i];
            if(blocked[i] || !complete(facts)) continue;
            auto& plan=steps[i];
            // Level order enforces even construction, including on partially
            // developed groups. Within a level prefer better marginal rent.
            std::stable_sort(plan.begin(),plan.end(),[](const auto& a,const auto& b) {
                return a.level!=b.level?a.level<b.level:a.gain>b.gain;
            });
            const auto count=std::min(plan.size(),g.bank().houses_available?
                static_cast<std::size_t>(*g.bank().houses_available):plan.size());
            auto budget=std::max(Money{0},result.cash-result.reserve);
            bool affordable=true;
            for(std::size_t j=0;j<count;++j) {
                const auto& step=plan[j];
                if(step.level<=2U) facts.development_cost_two=add(facts.development_cost_two,step.cost);
                facts.development_cost_three=add(facts.development_cost_three,step.cost);
                // Do not skip prerequisite/even-building steps after a
                // budget failure. Partial development still has value.
                affordable=affordable && step.cost<=budget;
                if(affordable) {
                    budget-=step.cost;
                    facts.affordable_development_gain=add(facts.affordable_development_gain,step.gain);
                }
            }
        }
    }
    return result;
}

TradeTerms priced(TradeTerms t,Money cash_to_actor) {
    if(cash_to_actor==minimum) throw std::overflow_error("Trade cash overflow");
    t.offered.cash=cash_to_actor<0?-cash_to_actor:0;
    t.requested.cash=cash_to_actor>0?cash_to_actor:0;
    return t;
}
Money net_cash(const TradeTerms& t) { return sub(t.requested.cash,t.offered.cash); }
Money face(const GameState& g,const TradeBundle& b) {
    Money total=0;
    for(const auto id:b.deeds) {
        const auto& d=*g.board().by_id(id).deed;
        const auto& p=g.property(id);
        const auto cost=p.mortgage_principal?add(*p.mortgage_principal,p.mortgage_interest_due):0;
        total=add(total,std::max(Money{0},sub(d.price,cost)));
    }
    for(const auto& c:b.jail_cards) { (void)c;total=add(total,g.rules().jail_fine); }
    return total;
}
TradeTerms terms_for(const GameState& g,PlayerId actor,PlayerId peer,TradeBundle give,TradeBundle take) {
    TradeTerms terms{actor,peer,std::move(give),std::move(take),{}};
    if(g.rules().mortgage_transfer_mode==MortgageTransferMode::historical_choice) {
        for(const auto* bundle:{&terms.offered,&terms.requested})
            for(const auto space:bundle->deeds)
                if(g.property(space).mortgage_principal)
                    terms.mortgage_choices.push_back({space,MortgageTransferChoice::retain});
    }
    return terms;
}
bool same_economics(const TradeTerms& a,const TradeTerms& reverse) {
    return a.offered.deeds==reverse.requested.deeds && a.requested.deeds==reverse.offered.deeds &&
        a.offered.jail_cards==reverse.requested.jail_cards && a.requested.jail_cards==reverse.offered.jail_cards &&
        net_cash(a)==-net_cash(reverse) && a.mortgage_choices==reverse.mortgage_choices;
}

// Small ranked portfolios, not all subsets. Include complete missing-group
// bundles, individual deeds, mixed pairs/triples, and card combinations.
std::vector<TradeBundle> bundles(const GameState& g,PlayerId owner,PlayerId receiver,
                                const AiPersonality* interests,bool recovery) {
    std::array<std::vector<SpaceId>,10> holdings;
    std::array<std::size_t,10> owned{},size{};
    for(const auto& space:g.board().spaces()) {
        if(!space.deed) continue;
        const auto i=index(space.deed->group);
        ++size[i];
        const auto& p=g.property(space.id);
        if(p.owner==receiver) ++owned[i];
        if(p.owner==owner) holdings[i].push_back(space.id);
    }
    struct Ranked { TradeBundle bundle; int priority; };
    std::vector<Ranked> options;
    const auto priority=[&](const TradeBundle& b) {
        std::array<std::size_t,10> incoming{};
        int result=0;
        for(const auto d:b.deeds) {
            const auto group=g.board().by_id(d).deed->group;
            const auto i=index(group);++incoming[i];
            if(interests) {
                const auto pos=std::find(interests->preferences.begin(),interests->preferences.end(),group);
                if(pos==interests->preferences.end()) return -1;
                result+=20-static_cast<int>(std::distance(interests->preferences.begin(),pos));
            } else result+=10;
            result+=static_cast<int>(owned[i])*15;
        }
        for(std::size_t i=0;i<incoming.size();++i)
            if(incoming[i]>0 && owned[i]+incoming[i]==size[i]) result+=owned[i]>0?100:40;
        if(recovery) result+=static_cast<int>(b.deeds.size())*20;
        return result+static_cast<int>(b.jail_cards.size())*5;
    };
    const auto push=[&](TradeBundle b) {
        const int p=priority(b);
        if(p<0 || std::any_of(options.begin(),options.end(),[&](const auto& o){return o.bundle==b;})) return;
        options.push_back({std::move(b),p});
    };
    std::vector<SpaceId> eligible;
    for(const auto& group:holdings) {
        // Developed groups cannot be transferred without prior liquidation.
        if(std::any_of(group.begin(),group.end(),[&](auto d){return !g.property(d).development_costs.empty();})) continue;
        for(const auto id:group) {
            TradeBundle b{0,{id},{}};
            if(priority(b)>=0) eligible.push_back(id);
            push(std::move(b));
        }
        if(group.size()>1U) push({0,group,{}});
    }
    std::stable_sort(eligible.begin(),eligible.end(),[&](auto a,auto b){
        return priority({0,{a},{}})>priority({0,{b},{}});
    });
    const auto diversified=std::min(eligible.size(),std::size_t{6});
    for(std::size_t i=0;i<diversified;++i) for(std::size_t j=i+1;j<diversified;++j) {
        push({0,{eligible[i],eligible[j]},{}});
        if(recovery) for(std::size_t k=j+1;k<diversified;++k)
            push({0,{eligible[i],eligible[j],eligible[k]},{}});
    }
    const auto& cards=g.player(owner).jail_cards;
    for(const auto& card:cards) {
        push({0,{}, {card}});
        for(std::size_t i=0;i<std::min(eligible.size(),std::size_t{3});++i)
            push({0,{eligible[i]},{card}});
    }
    if(cards.size()>1U) push({0,{},cards});
    std::stable_sort(options.begin(),options.end(),[](const auto& a,const auto& b){return a.priority>b.priority;});
    // Reserve slots for individually transferable deeds and standalone cards
    // so larger bundles do not crowd all affordable alternatives out.
    std::vector<TradeBundle> result;
    const auto append=[&](const TradeBundle& b) {
        if(std::find(result.begin(),result.end(),b)==result.end()) result.push_back(b);
    };
    for(std::size_t i=0;i<std::min(options.size(),std::size_t{12});++i) append(options[i].bundle);
    for(const auto& option:options)
        if(option.bundle.deeds.size()+option.bundle.jail_cards.size()==1U && result.size()<24U) append(option.bundle);
    for(const auto& option:options)
        if(result.size()<32U) append(option.bundle);
    return result;
}
} // namespace

// Trusted bridge: stage using the very same private transaction operation as
// preview/acceptance, then discard the state after extracting public facts.
struct TradeQuoteAdapter {
    static std::optional<TradeQuote> quote(const GameState& g,PlayerId actor,TradeTerms terms,D kind,
                                          const TradePortfolio& before,const TradePortfolio& peer_before) {
        try {
            const auto peer=terms.proposer==actor?terms.recipient:terms.proposer;
            auto next=g;
            const auto preview=next.stage_trade(terms);
            next.verify_auction_reservation(g);
            const auto difficulty=g.player(actor).personality->difficulty;
            TradeQuote result{};
            result.action={kind};
            if(kind!=D::trade_accept) result.action.trade_terms=terms;
            result.preview=preview;
            result.wealth_horizon=detail::short_wealth_horizon(g);
            result.negotiation_value=add(face(g,terms.offered),face(g,terms.requested));
            result.negotiation_round=g.pending_trade()?g.pending_trade()->round:0U;
            result.actor={actor,before,portfolio(next,actor,difficulty,g.player(actor).advanced.stupid),debt_for(g,actor)};
            result.peer={peer,peer_before,portfolio(next,peer,AiDifficulty::normal),debt_for(g,peer)};
            return result;
        } catch(const std::logic_error&) { return std::nullopt; }
          catch(const std::overflow_error&) { return std::nullopt; }
    }
    static bool can_counter(const GameState& g) {
        return g.pending_trade() && g.pending_trade()->round<ai_trade_round_limit &&
            g.last_trade_id_!=std::numeric_limits<std::uint64_t>::max();
    }
};

TradeEvaluation evaluate_trade(const TradeQuote& q,const AiPersonality& p,const AdvancedPlayerSettings& s) {
    return score(q,p,s,false);
}

namespace {
struct Search {
    const GameState& game;
    TradeOpportunity& result;
    PlayerId actor;
    PlayerId peer;
    TradePortfolio before;
    TradePortfolio peer_before;
    std::size_t attempts{};
    std::vector<TradeTerms> seen;

    detail::Strategy tuning() const {
        const auto& player=game.player(actor);
        return detail::strategy(player.personality->difficulty,player.advanced.stupid);
    }
    std::size_t limit() const {
        // Do not reduce the established rescue search for weaker personalities.
        if(game.pending_debt()) return ai_trade_preview_limit_per_peer;
        return std::min(ai_trade_preview_limit_per_peer,tuning().voluntary_trade_previews);
    }

    std::optional<TradeEvaluation> try_quote(TradeTerms terms,D kind) {
        if(attempts>=limit() ||
            std::find(seen.begin(),seen.end(),terms)!=seen.end()) return std::nullopt;
        if(kind==D::trade_counter && same_economics(terms,game.pending_trade()->preview.terms)) return std::nullopt;
        if(kind==D::trade_propose && game.repeats_rejected_ai_trade(terms)) return std::nullopt;
        seen.push_back(terms);++attempts;
        const auto q=TradeQuoteAdapter::quote(game,actor,std::move(terms),kind,before,peer_before);
        if(!q) return std::nullopt;
        const auto e=evaluate_trade(*q,*game.player(actor).personality,game.player(actor).advanced);
        result.quotes.push_back(*q);
        return e;
    }
    void prices(const TradeTerms& t,D kind,std::optional<Money> initial={}) {
        try {
            const auto offered=face(game,t.offered),requested=face(game,t.requested);
            const auto fair=sub(offered,requested);
            const auto spread=std::max(Money{1},std::max(offered,requested)/4);
            std::vector<Money> prices;
            if(initial) prices.push_back(*initial);
            if(const auto debt=debt_for(game,actor);debt && before.cash<*debt) {
                const auto need=*debt-before.cash;
                prices.push_back(need);
                // Transfer fees can make the exact deficit insufficient.
                if(need<=maximum-spread) prices.push_back(need+spread);
            }
            prices.push_back(fair);
            prices.push_back(0);
            if(fair<=maximum-spread) prices.push_back(fair+spread);
            if(fair>=minimum+spread && fair-spread!=minimum) prices.push_back(fair-spread);
            for(const auto cash:prices) {
                if(cash==minimum || attempts>=limit()) continue;
                const auto e=try_quote(priced(t,cash),kind);
                if(e && (game.pending_debt() || tuning().style==detail::AiStyle::normal ||
                         tuning().style==detail::AiStyle::hard)) {
                    // Derive a mutually plausible cash interval from the real
                    // settlement. Reserve shortfalls and transfer costs are
                    // reflected in the quote, not debited a second time.
                    const auto& q=result.quotes.back();
                    const auto other=score(q,neutral,neutral_settings,true);
                    const auto required=[&](const TradeSideFacts& side,const TradeEvaluation& evaluation) {
                        const auto margin=evaluation.margin;
                        if(side.debt && side.before.cash<*side.debt)
                            return sub(*side.debt,side.after.cash);
                        const auto reserve=std::max(Money{0},
                            side.after.reserve-shortfall(side.before.cash,side.before.reserve));
                        if(margin==minimum) throw std::overflow_error("Trade price interval overflow");
                        return std::max({-margin,sub(reserve,side.after.cash),
                            evaluation.development_shortfall>0?evaluation.development_shortfall:minimum});
                    };
                    const auto low=required(q.actor,*e);
                    const auto high=sub(0,required(q.peer,other));
                    if(low<=high) {
                        // Midpoint without overflowing signed arithmetic.
                        const auto midpoint=low/2+high/2+(low%2+high%2)/2;
                        (void)try_quote(priced(t,add(cash,midpoint)),kind);
                    } else if(low>0 && cash<=maximum-low) {
                        (void)try_quote(priced(t,cash+low),kind);
                    }
                }
            }
        } catch(const std::overflow_error&) { /* unusable candidate */ }
    }
};

void generate(Search& s,bool debt) {
    const auto& g=s.game;
    const auto& personality=*g.player(s.actor).personality;
    const auto& settings=g.player(s.actor).advanced;
    const auto give=bundles(g,s.actor,s.peer,nullptr,debt);
    const auto take=bundles(g,s.peer,s.actor,settings.stupid?nullptr:&personality,false);
    const TradeBundle empty{};
    const auto quote=[&](const TradeBundle& a,const TradeBundle& b) {
        if(!settings.stupid && outright_sale(a,b) && (settings.never_sell || settings.sell_willingness==0)) return;
        s.prices(terms_for(g,s.actor,s.peer,a,b),D::trade_propose);
    };
    // Cash sales are useful for low liquidity/debt; purchases for listed
    // groups. Interleave with multi-asset swaps, guaranteeing both are searched.
    const auto count=std::max(give.size(),take.size());
    for(std::size_t i=0;i<count && i<16U;++i) {
        if(i<give.size()) quote(give[i],empty);
        if(!debt && i<take.size()) quote(empty,take[i]);
        if(s.attempts>=s.limit()/2U) break;
    }
    // Diagonal traversal favors high-ranked bundles on both sides without
    // spending the entire bound on the first seller asset.
    for(std::size_t diagonal=0;diagonal<give.size()+take.size() && s.attempts<s.limit();++diagonal)
        for(std::size_t i=0;i<give.size() && i<=diagonal && s.attempts<s.limit();++i) {
            const auto j=diagonal-i;
            if(j<take.size()) quote(give[i],take[j]);
        }
}
} // namespace

std::optional<TradeOpportunity> trade_opportunity(const GameState& g) {
    const auto context=decision_context(g);
    if(!context || g.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    const auto actor=context->actor;
    const auto& seat=g.player(actor);
    if(!seat.personality) throw std::logic_error("AI seat has no personality");
    const auto phase=context->phase;
    if(!transaction_boundary(phase) && phase!=P::awaiting_debt && phase!=P::awaiting_jail_fine &&
       phase!=P::awaiting_trade) return std::nullopt;
    TradeOpportunity result{*context,{}};
    unsigned deeds=0, bank_owned=0;
    for(const auto& space:g.board().spaces()) {
        if(!space.deed) continue;
        ++deeds;
        if(!g.property(space.id).owner) {
            ++bank_owned;
            if(supported_group(space.deed->group)) {
                auto& price=result.cheapest_bank_deed[index(space.deed->group)];
                if(!price || space.deed->price<*price) price=space.deed->price;
            }
        }
    }
    if(deeds!=0U) result.bank_owned_deed_percent=static_cast<unsigned>(
        100ULL*bank_owned/deeds);
    // The public quote schema has ten canonical group slots. Some custom
    // board definitions admit different numeric group IDs; conservatively
    // decline automated trades there instead of indexing outside that schema.
    if(std::any_of(g.board().spaces().begin(),g.board().spaces().end(),[](const auto& space){
        return space.deed && !supported_group(space.deed->group);
    })) return result;
    try {
        const auto before=portfolio(g,actor,seat.personality->difficulty,seat.advanced.stupid);
        if(phase==P::awaiting_trade) {
            const auto& incoming=g.pending_trade()->preview.terms;
            const auto peer=incoming.proposer;
            Search search{g,result,actor,peer,before,portfolio(g,peer,AiDifficulty::normal),0,{}};
            const auto original=search.try_quote(incoming,D::trade_accept);
            if(original && original->acceptable) return result;
            if(TradeQuoteAdapter::can_counter(g) && (has_assets(incoming.offered) || has_assets(incoming.requested))) {
                const TradeTerms reverse{actor,peer,incoming.requested,incoming.offered,incoming.mortgage_choices};
                const auto net=net_cash(reverse);
                // A counter must be materially different. Preserve asset
                // bundles and mortgage elections and negotiate net cash.
                search.prices(reverse,D::trade_counter,net);
                if(original && original->margin!=minimum) {
                    // A rejected offer may need both a valuation adjustment
                    // and a liquidity adjustment. Keep the counter above the
                    // private acceptance boundary for competent negotiators.
                    const auto& quote=result.quotes.front();
                    const auto pad=bargaining_margin(quote,*seat.personality,seat.advanced);
                    const auto delta=std::max(original->development_shortfall,
                        std::max(Money{0},sub(pad,original->margin)));
                    if(delta>0 && net<=maximum-delta)
                        (void)search.try_quote(priced(reverse,net+delta),D::trade_counter);
                }
            }
            return result;
        }
        const auto debt=debt_for(g,actor);
        if(debt && before.cash>=*debt) return result;
        for(const auto& peer:g.players()) {
            if(!g.can_ai_propose_trade(actor,peer.id)) continue;
            try {
                Search search{g,result,actor,peer.id,before,portfolio(g,peer.id,AiDifficulty::normal),0,{}};
                generate(search,debt.has_value());
            } catch(const std::overflow_error&) { /* unscorable peer */ }
        }
    } catch(const std::overflow_error&) { /* conservative fallback/reject */ }
    return result;
}
std::vector<DecisionAction> trade_actions(const TradeOpportunity& op) {
    std::vector<DecisionAction> actions;
    if(op.context.phase==P::awaiting_trade) actions.push_back({D::trade_reject});
    for(const auto& q:op.quotes) actions.push_back(q.action);
    return actions;
}
std::optional<DecisionAction> RuleBasedTradePolicy::choose(const AiPersonality&,
    const AdvancedPlayerSettings&,const DecisionContext&,const std::vector<DecisionAction>&) const {
    return std::nullopt;
}
std::optional<DecisionAction> RuleBasedTradePolicy::choose_with_trade(const AiPersonality& p,
    const AdvancedPlayerSettings& s,const DecisionContext& context,const std::vector<DecisionAction>&,
    const TradeOpportunity& op) const {
    if(context!=op.context) throw std::logic_error("Mismatched trade actor");
    const TradeQuote* best=nullptr;
    TradeEvaluation best_score{};
    for(const auto& q:op.quotes) {
        const auto own=evaluate_trade(q,p,s);
        if(!own.acceptable) continue;
        if(q.action.kind==D::trade_accept) return q.action;
        // Estimate counterpart from public assets/reserve, never their real
        // personality or settings. They remain free to reject or counter.
        const auto other=score(q,neutral,neutral_settings,true);
        if(!other.acceptable || !worth_initiating(q,own,other,op)) continue;
        if(!best || own.debt_funded>best_score.debt_funded ||
            (own.debt_funded==best_score.debt_funded && own.margin>best_score.margin)) {
            best=&q;best_score=own;
        }
    }
    if(best) return best->action;
    if(context.phase==P::awaiting_trade) return DecisionAction{D::trade_reject};
    return std::nullopt;
}
std::optional<DecisionAction> step_ai_trade(GameState& g,std::optional<TradeReason>* reason) {
    if(reason) reason->reset();
    const auto context=decision_context(g);
    if(!context || g.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    const auto opportunity=trade_opportunity(g);
    if(!opportunity) return std::nullopt;
    const auto actor=context->actor;
    const auto& seat=g.player(actor);
    const auto actions=trade_actions(*opportunity);
    const auto action=RuleBasedTradePolicy{}.choose_with_trade(*seat.personality,seat.advanced,*context,actions,*opportunity);
    if(!action) return std::nullopt;
    if(std::find(actions.begin(),actions.end(),*action)==actions.end())
        throw std::logic_error("AI policy selected an unavailable trade action");
    if(reason && context->phase==P::awaiting_trade) {
        const auto incoming=std::find_if(opportunity->quotes.begin(),opportunity->quotes.end(),
            [](const auto& quote){return quote.action.kind==D::trade_accept;});
        *reason=TradeReason::unavailable;
        if(incoming!=opportunity->quotes.end()) {
            const auto evaluation=evaluate_trade(*incoming,*seat.personality,seat.advanced);
            if(action->kind==D::trade_accept)
                *reason=evaluation.debt_funded?TradeReason::funds_debt:
                    newly_completed(incoming->actor)>0?TradeReason::completes_group:TradeReason::acceptable;
            else *reason=evaluation.development_shortfall>0?TradeReason::development_capital:TradeReason::unacceptable;
        }
    }
    switch(action->kind) {
    case D::trade_propose:
        g.propose_ai_trade(*action->trade_terms,g.preview_trade(*action->trade_terms));break;
    case D::trade_counter:
        g.counter_trade(actor,g.pending_trade()->id,*action->trade_terms,g.preview_trade(*action->trade_terms));break;
    case D::trade_accept:
        g.accept_trade(actor,g.pending_trade()->id,g.preview_trade(g.pending_trade()->preview.terms));break;
    case D::trade_reject:
        g.reject_trade(actor,g.pending_trade()->id);break;
    default: throw std::logic_error("Not a trade action");
    }
    return action;
}
} // namespace property_game
