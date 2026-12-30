#include "property_game/finance_ai.hpp"
#include "property_game/trade_ai.hpp"
#include "property_game/acquisition_ai.hpp"
#include "finance_math.hpp"
#include "ai_strategy.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace property_game {
namespace {
using D=DecisionKind;
using P=TurnPhase;
constexpr Money max_money=std::numeric_limits<Money>::max();

Money difference(Money a,Money b) { return a>b?a-b:0; }
Money sat_add(Money a,Money b) { return a>max_money-b?max_money:a+b; }
Money percent(Money a,std::uint32_t p) {
    const auto whole=a/100;
    if(p!=0U && whole>max_money/p) return max_money;
    return sat_add(whole*p,(a%100)*p/100);
}

// Exact fraction comparison, without multiplying wide monetary values or
// depending on floating-point rounding across compiler/platform combinations.
bool greater_ratio(Money a,Money b,Money c,Money d) {
    bool reverse=false;
    for(;;) {
        const auto q1=a/b,q2=c/d;
        if(q1!=q2) return reverse?q1<q2:q1>q2;
        const auto r1=a%b,r2=c%d;
        if(r1==0 || r2==0) return reverse?r1<r2:r1>r2;
        a=b;b=r1;c=d;d=r2;reverse=!reverse;
    }
}

template<class F> std::optional<GameState> stage(const GameState& game,F&& apply) {
    try {
        auto next=game;
        apply(next);
        return next;
    } catch(const std::logic_error&) {
        return std::nullopt;
    } catch(const std::overflow_error&) {
        return std::nullopt;
    }
}

bool complete(const GameState& game,PlayerId id,GroupId group) {
    return std::all_of(game.board().spaces().begin(),game.board().spaces().end(),[&](const auto& space){
        return !space.deed || space.deed->group!=group || game.property(space.id).owner==id;
    });
}

Money rent(const GameState& game,SpaceId space) {
    try {return game.quote_ordinary_rent(space,game.rules().dice_sides+1U);}
    catch(const std::overflow_error&) {return max_money;}
}

FinanceQuote basic_quote(DecisionAction action,Money cash) {
    FinanceQuote quote{};
    quote.action=action;
    quote.cash_after=cash;
    return quote;
}

// Approximate a complete group's development to its efficient three-house
// target (or the smaller configured limit). The policy still executes only
// the next independently verified engine transaction.
void development_goal(const GameState& after,PlayerId actor,FinanceQuote& quote) {
    if(!quote.group || !quote.complete_group ||
        (after.player(actor).jailed && !after.rules().jailed_can_build_sell)) return;
    Money cost=0,gain=0;
    std::size_t pieces=0;
    const auto target=std::min<std::size_t>(3,after.rules().houses_before_hotel);
    for(const auto& space:after.board().spaces()) {
        if(!space.deed || space.deed->group!=*quote.group) continue;
        const auto& site=after.property(space.id);
        if(space.kind!=SpaceKind::street || site.owner!=actor || site.mortgage_principal) return;
        if(site.development_costs.size()>=target) continue;
        const auto& schedule=std::get<StreetRents>(space.deed->rents);
        const auto current=site.development_costs.size();
        for(auto level=current;level<target;++level) cost=sat_add(cost,schedule.house_cost);
        gain=sat_add(gain,difference(schedule.by_level[target],rent(after,space.id)));
        pieces+=target-current;
    }
    if(after.bank().houses_available && pieces>*after.bank().houses_available) return;
    quote.milestone_remaining_cost=cost;
    quote.milestone_remaining_gain=gain;
}

bool scarce_release(const GameState& before,PlayerId actor) {
    if(!before.bank().houses_available || *before.bank().houses_available>3U) return false;
    for(const auto& space:before.board().spaces()) {
        if(space.kind!=SpaceKind::street) continue;
        const auto& site=before.property(space.id);
        if(!site.owner || *site.owner==actor || site.mortgage_principal ||
            site.development_costs.size()>=before.rules().houses_before_hotel) continue;
        const auto& peer=before.player(*site.owner);
        if(!peer.active || (peer.jailed && !before.rules().jailed_can_build_sell) ||
            peer.cash<std::get<StreetRents>(space.deed->rents).house_cost) continue;
        if(before.rules().require_complete_group && !complete(before,peer.id,space.deed->group)) continue;
        const bool clear=std::none_of(before.board().spaces().begin(),before.board().spaces().end(),[&](const auto& member) {
            return member.deed && member.deed->group==space.deed->group &&
                before.property(member.id).owner==peer.id && before.property(member.id).mortgage_principal;
        });
        if(clear) return true;
    }
    return false;
}

FinanceQuote staged_quote(const GameState& before,const GameState& after,PlayerId actor,DecisionAction action) {
    auto quote=basic_quote(action,after.player(actor).cash);
    if(action.space) {
        quote.group=before.board().by_id(*action.space).deed->group;
        quote.complete_group=complete(before,actor,*quote.group);
    }
    Money uncovered_basis=0;
    Money refund=difference(quote.cash_after,before.player(actor).cash);
    for(const auto& space:before.board().spaces()) {
        if(!space.deed || before.property(space.id).owner!=actor) continue;
        const auto& old=before.property(space.id);
        const auto& now=after.property(space.id);
        const auto old_rent=rent(before,space.id),new_rent=rent(after,space.id);
        if(old_rent!=new_rent) quote.rent_changes.push_back({space.deed->group,
            complete(before,actor,space.deed->group),difference(new_rent,old_rent),difference(old_rent,new_rent)});
        for(auto i=now.development_costs.size();i<old.development_costs.size();++i) {
            const auto covered=std::min(refund,old.development_costs[i].cost);
            refund-=covered;
            uncovered_basis=sat_add(uncovered_basis,old.development_costs[i].cost-covered);
            ++quote.units_removed;
        }
    }
    if(action.kind==D::build || action.kind==D::funded_build || action.kind==D::redeem) {
        if(detail::short_wealth_horizon(before)) {
            try {quote.timed_wealth_loss=after.book_net_worth(actor)<before.book_net_worth(actor);}
            catch(const std::overflow_error&) {quote.timed_wealth_loss=true;}
        }
        development_goal(after,actor,quote);
        if(before.bank().houses_available && after.bank().houses_available &&
            *after.bank().houses_available>*before.bank().houses_available)
            quote.releases_scarce_houses=scarce_release(before,actor);
    }
    switch(action.kind) {
    case D::build: case D::redeem:
        quote.investment_cost=difference(before.player(actor).cash,quote.cash_after);
        break;
    case D::funded_build: {
        const auto& funding=after.property(*action.funding_space);
        quote.funding_group=before.board().by_id(*action.funding_space).deed->group;
        quote.funding_complete=complete(before,actor,*quote.funding_group);
        quote.financing_cost=funding.mortgage_interest_due;
        quote.investment_cost=sat_add((*action.amount),quote.financing_cost);
        break;
    }
    case D::debt_mortgage:
        quote.financing_cost=after.property(*action.space).mortgage_interest_due;
        break;
    case D::debt_sell: case D::debt_liquidate:
        quote.financing_cost=uncovered_basis;
        break;
    default: break;
    }
    if(action.kind==D::redeem) {
        // A last mortgage can unlock future construction even when the
        // currently quoted rent is low, e.g. the first house of a cheap set.
        const auto group=*quote.group;
        const auto group_clear=std::none_of(after.board().spaces().begin(),after.board().spaces().end(),[&](const auto& space){
            return space.deed && space.deed->group==group && after.property(space.id).owner==actor &&
                after.property(space.id).mortgage_principal.has_value();
        });
        const auto can_develop=std::any_of(after.board().spaces().begin(),after.board().spaces().end(),[&](const auto& space){
            return space.kind==SpaceKind::street && space.deed->group==group &&
                after.property(space.id).owner==actor &&
                after.property(space.id).development_costs.size()<=after.rules().houses_before_hotel;
        });
        quote.unlocks_construction=group_clear && can_develop &&
            (quote.complete_group || !after.rules().require_complete_group) &&
            (!after.player(actor).jailed || after.rules().jailed_can_build_sell);
    }
    return quote;
}

void apply_funding(GameState& game,PlayerId actor,const DecisionAction& action) {
    switch(action.kind) {
    case D::debt_mortgage: game.mortgage(actor,*action.space);break;
    case D::debt_sell: game.sell(actor,*action.space,game.preview_sell(actor,*action.space));break;
    case D::debt_liquidate: game.liquidate_all(actor,game.preview_liquidate_all(actor));break;
    default: throw std::logic_error("Not a funding action");
    }
}

struct FundingCandidate {
    DecisionAction action;
    GameState next;
};

// This list is monotonic: a positive mortgage or at least one removed
// development unit. Even a zero-refund sale can release a mortgageable set.
std::vector<FundingCandidate> funding_candidates(const GameState& game,PlayerId id,bool include_sales) {
    std::vector<FundingCandidate> result;
    bool has_development=false;
    for(const auto& space:game.board().spaces()) {
        if(!space.deed || game.property(space.id).owner!=id) continue;
        const auto& property=game.property(space.id);
        if(!property.mortgage_principal && space.deed->mortgage_value>0) {
            const DecisionAction a{D::debt_mortgage,space.id};
            if(auto next=stage(game,[&](auto& copy){apply_funding(copy,id,a);}))
                result.push_back({a,std::move(*next)});
        }
        if(!property.development_costs.empty()) {
            has_development=true;
            if(include_sales) {
                const DecisionAction a{D::debt_sell,space.id};
                if(auto next=stage(game,[&](auto& copy){apply_funding(copy,id,a);}))
                    result.push_back({a,std::move(*next)});
            }
        }
    }
    if(include_sales && has_development) {
        const DecisionAction a{D::debt_liquidate};
        if(auto next=stage(game,[&](auto& copy){apply_funding(copy,id,a);}))
            result.push_back({a,std::move(*next)});
    }
    return result;
}

bool mortgage_cover(const GameState& game,PlayerId actor,Money amount) {
    const auto need=difference(amount,game.player(actor).cash);
    if(need==0) return true;
    if(game.bank().cash_reserve && *game.bank().cash_reserve<need) return false;
    std::vector<Money> advances;
    for(const auto& c:funding_candidates(game,actor,false))
        advances.push_back(c.next.player(actor).cash-game.player(actor).cash);
    // Also respect the representable player balance if unlimited cash
    // would overflow on an otherwise attainable sum of whole mortgages.
    const auto capacity=max_money-game.player(actor).cash;
    auto limit=game.bank().cash_reserve;
    if(limit) limit=std::min(*limit,capacity);
    else {
        Money remaining=capacity;
        for(const auto advance:advances) {
            if(advance>remaining) {limit=capacity;break;}
            remaining-=advance;
        }
    }
    return detail::mortgage_subset_can_cover(advances,need,limit);
}

RecoveryStatus quick_recovery(const GameState& game,PlayerId actor,Money debt) {
    if(mortgage_cover(game,actor,debt)) return RecoveryStatus::possible;
    if(game.bank().cash_reserve && *game.bank().cash_reserve<difference(debt,game.player(actor).cash))
        return RecoveryStatus::impossible;
    if(std::none_of(game.board().spaces().begin(),game.board().spaces().end(),[&](const auto& space){
        return space.deed && game.property(space.id).owner==actor && !game.property(space.id).development_costs.empty();
    })) return RecoveryStatus::impossible;
    // Liquidation rounds aggregate cost before dividing, and unlocks every
    // eligible mortgage. Test that path without mutating the live game.
    if(const auto next=stage(game,[&](auto& copy){apply_funding(copy,actor,{D::debt_liquidate});})) {
        if(mortgage_cover(*next,actor,debt)) return RecoveryStatus::possible;
        if(!game.bank().cash_reserve) return RecoveryStatus::impossible;
    }
    return RecoveryStatus::unproven;
}

// Finite-bank mixed funding may require a mortgage before a sale (or vice
// versa). Explore only legal monotonic moves, with a deterministic shared
// expansion budget. An exhausted search is not evidence of insolvency.
RecoveryStatus search_recovery(const GameState& game,PlayerId actor,Money debt,std::size_t& budget) {
    const auto quick=quick_recovery(game,actor,debt);
    if(quick!=RecoveryStatus::unproven) return quick;
    if(budget==0) return RecoveryStatus::unproven;
    --budget;
    const auto candidates=funding_candidates(game,actor,true);
    bool incomplete=false;
    for(const auto& candidate:candidates) {
        if(budget==0) return RecoveryStatus::unproven;
        const auto s=search_recovery(candidate.next,actor,debt,budget);
        if(s==RecoveryStatus::possible) return s;
        incomplete=incomplete || s==RecoveryStatus::unproven;
    }
    return incomplete?RecoveryStatus::unproven:RecoveryStatus::impossible;
}

void debt_quotes(const GameState& game,PlayerId actor,FinancialOpportunity& facts) {
    facts.debt=game.pending_debt()->amount;
    const auto funded=facts.cash>=*facts.debt;
    if(funded) facts.quotes.push_back(basic_quote({D::debt_pay},facts.cash-*facts.debt));
    const auto first_quote=facts.quotes.size();
    auto candidates=funding_candidates(game,actor,true);
    bool proven=false;
    for(const auto& candidate:candidates) {
        auto quote=staged_quote(game,candidate.next,actor,candidate.action);
        quote.recovery=quick_recovery(candidate.next,actor,*facts.debt);
        proven=proven || quote.recovery==RecoveryStatus::possible;
        facts.quotes.push_back(std::move(quote));
    }
    if(!proven) {
        std::size_t budget=96;
        for(std::size_t i=0;i<candidates.size() && budget!=0;++i) {
            auto& quote=facts.quotes[first_quote+i];
            if(quote.recovery!=RecoveryStatus::unproven) continue;
            quote.recovery=search_recovery(candidates[i].next,actor,*facts.debt,budget);
            if(quote.recovery==RecoveryStatus::possible) break;
        }
    }
    // Bankruptcy preview is the engine's final authority, not our heuristic.
    if(funded) return;
    try {
        (void)game.preview_bankruptcy(actor);
        facts.quotes.push_back(basic_quote({D::bankruptcy},0));
    } catch(const std::logic_error&) {
    } catch(const std::overflow_error&) {
    }
}

Money construction_price(const GameState& game,const SpaceDefinition& space) {
    const auto& rents=std::get<StreetRents>(space.deed->rents);
    return game.property(space.id).development_costs.size()==game.rules().houses_before_hotel?
        rents.hotel_cost:rents.house_cost;
}

// At most four direct follow-up previews in the affected group, even on
// custom boards with larger street groups. This is a local same-turn
// portfolio plan, not a future-turn simulation.
// Only Hard asks the adapter for these facts; no mutation escapes staging.
void investment_continuations(const GameState& game,PlayerId actor,FinanceQuote& first) {
    constexpr std::size_t preview_limit=4;
    std::size_t attempts=0;
    for(const auto& space:game.board().spaces()) {
        if(attempts==preview_limit) break;
        if(!space.deed || !first.group || space.deed->group!=*first.group || game.property(space.id).owner!=actor) continue;
        const auto& property=game.property(space.id);
        DecisionAction action{};
        std::optional<GameState> after;
        if(property.mortgage_principal) {
            ++attempts;
            action={D::redeem,space.id};
            after=stage(game,[&](auto& next){next.redeem(actor,space.id);});
        } else if(space.kind==SpaceKind::street &&
                  property.development_costs.size()<=game.rules().houses_before_hotel) {
            ++attempts;
            action={D::build,space.id,construction_price(game,space)};
            after=stage(game,[&](auto& next){next.build(actor,space.id,next.preview_build(actor,space.id));});
        }
        if(!after) continue;
        auto quote=staged_quote(game,*after,actor,action);
        if(quote.releases_scarce_houses || quote.timed_wealth_loss) continue;
        first.continuations.push_back({quote.action,quote.cash_after,quote.investment_cost,
            std::move(quote.rent_changes),quote.complete_group});
    }
}

void investment_quotes(const GameState& game,PlayerId actor,FinancialOpportunity& facts) {
    facts.quotes.push_back(basic_quote({game.phase()==P::awaiting_roll?D::roll_movement:D::continue_turn},facts.cash));
    // Funding loans are probed only once; only use them for an immediately
    // executed construction which cannot be funded while preserving reserve.
    std::vector<FundingCandidate> funding;
    bool funding_generated=false;
    const auto& seat=game.player(actor);
    const bool plan=seat.personality &&
        detail::strategy(seat.personality->difficulty,seat.advanced.stupid).style==detail::AiStyle::hard;
    const auto direct=[&](const GameState& next,DecisionAction action) {
        auto quote=staged_quote(game,next,actor,action);
        if(plan) investment_continuations(next,actor,quote);
        facts.quotes.push_back(std::move(quote));
    };
    for(const auto& space:game.board().spaces()) {
        if(!space.deed || game.property(space.id).owner!=actor) continue;
        const auto& property=game.property(space.id);
        if(property.mortgage_principal) {
            if(const auto next=stage(game,[&](auto& copy){copy.redeem(actor,space.id);}))
                direct(*next,{D::redeem,space.id});
            continue;
        }
        if(space.kind!=SpaceKind::street ||
            property.development_costs.size()>game.rules().houses_before_hotel) continue;
        const auto price=construction_price(game,space);
        const auto build=[&](auto& copy){copy.build(actor,space.id,copy.preview_build(actor,space.id));};
        const auto next=stage(game,build);
        if(next) direct(*next,{D::build,space.id,price});
        if(price==0 || price<=difference(facts.cash,facts.reserve)) continue;
        if(!funding_generated) {
            funding=funding_candidates(game,actor,false);
            funding_generated=true;
        }
        for(const auto& candidate:funding) {
            const auto source=*candidate.action.space;
            if(game.board().by_id(source).deed->group==space.deed->group ||
                price>difference(candidate.next.player(actor).cash,facts.reserve)) continue;
            if(const auto built=stage(candidate.next,build))
                facts.quotes.push_back(staged_quote(game,*built,actor,{D::funded_build,space.id,price,source}));
        }
    }
}

void building_bid_quotes(const GameState& game,PlayerId actor,FinancialOpportunity& facts) {
    facts.quotes.push_back(basic_quote({D::building_pass},facts.cash));
    const auto amount=game.minimum_building_bid();
    if(!amount) return;
    try {
        const auto plan=game.preview_building_bid(actor,*amount);
        auto quote=basic_quote({D::building_minimum_bid,{},amount},facts.cash-plan.charge);
        quote.investment_cost=plan.charge;
        for(const auto& change:plan.changes) {
            const auto& space=game.board().by_id(change.space);
            const auto& schedule=std::get<StreetRents>(space.deed->rents);
            const auto n=change.after.size();
            if(n==game.rules().houses_before_hotel+1U)
                quote.releases_scarce_houses=scarce_release(game,actor);
            const auto level=n==game.rules().houses_before_hotel+1U?5U:n;
            const auto before=rent(game,space.id);
            const auto after=(!game.rules().jailed_receive_rent && game.player(actor).jailed)?
                0:schedule.by_level.at(level);
            quote.group=space.deed->group;
            quote.complete_group=complete(game,actor,*quote.group);
            quote.rent_changes.push_back({*quote.group,quote.complete_group,
                difference(after,before),difference(before,after)});
        }
        facts.quotes.push_back(std::move(quote));
    } catch(const std::logic_error&) {
    } catch(const std::overflow_error&) {
    }
}

std::uint32_t preference(GroupId group,const AiPersonality& personality,const AdvancedPlayerSettings& settings) {
    if(settings.stupid) return 100;
    const auto at=std::find(personality.preferences.begin(),personality.preferences.end(),group);
    if(at==personality.preferences.end()) return 75;
    const auto rank=static_cast<std::uint32_t>(at-personality.preferences.begin());
    return 120U-2U*std::min(rank,9U);
}

template<class Quote> Money weighted_rent(const Quote& q,const AiPersonality& p,const AdvancedPlayerSettings& s,bool gain) {
    Money result=0;
    for(const auto& change:q.rent_changes) {
        const auto factor=preference(change.group,p,s)+(change.complete_group && !s.stupid?20U:0U);
        result=sat_add(result,percent(gain?change.gain:change.loss,factor));
    }
    return result;
}

Money disposal_loss(const FinanceQuote& q,const AiPersonality& p,const AdvancedPlayerSettings& s,Money raised) {
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    auto value=sat_add(q.financing_cost,percent(weighted_rent(q,p,s,false),tuning.debt_rent_weight));
    // Preserve improvements and important income-bearing sets when cash and
    // rent are otherwise tied; zero-value sales remain possible in emergencies.
    value=sat_add(value,static_cast<Money>(q.units_removed));
    if(q.action.kind==D::debt_mortgage && q.group) {
        value=sat_add(value,static_cast<Money>(preference(*q.group,p,s)+(q.complete_group?20U:0U))/10);
        // Mortgaging a completed set also loses its future construction
        // option; Hard assigns a modest cost independently of current rent.
        if(tuning.style==detail::AiStyle::hard && q.complete_group)
            value=sat_add(value,percent(raised,10));
    }
    return value;
}

std::optional<DecisionAction> choose_debt(const FinancialOpportunity& f,const AiPersonality& p,
                                         const AdvancedPlayerSettings& s) {
    const FinanceQuote* best=nullptr;
    const FinanceQuote* full=nullptr;
    std::optional<DecisionAction> bankruptcy;
    // A known feasible path outranks uncertain recovery; if all financing
    // paths are proven impossible, use the engine-approved bankruptcy rather
    // than gratuitous mortgages or piecemeal liquidation.
    RecoveryStatus highest=RecoveryStatus::impossible;
    for(const auto& q:f.quotes) {
        if(q.action.kind==D::debt_pay) return q.action;
        if(q.action.kind==D::bankruptcy) bankruptcy=q.action;
        else highest=std::max(highest,q.recovery);
    }
    if(highest==RecoveryStatus::impossible && bankruptcy) return bankruptcy;
    const auto need=difference(*f.debt,f.cash);
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    const auto raised=[&](const FinanceQuote& q){return difference(q.cash_after,f.cash);};
    const auto useful=[&](const FinanceQuote& q){return std::max(Money{1},std::min(need,raised(q)));};
    for(const auto& q:f.quotes) {
        if(q.action.kind==D::bankruptcy || q.recovery!=highest) continue;
        if(q.action.kind==D::debt_liquidate) {
            full=&q;
            continue;
        }
        if(!best) { best=&q; continue; }
        // Every personality first preserves proven solvency. Easy chooses
        // immediate liquidity; Stupid takes the first monotonic alternative.
        // Normal and Hard compare strategic loss per useful amount raised.
        if(tuning.style==detail::AiStyle::stupid) continue;
        if(tuning.style==detail::AiStyle::easy) {
            if(raised(q)>raised(*best)) best=&q;
        } else if(greater_ratio(disposal_loss(*best,p,s,raised(*best)),useful(*best),
                               disposal_loss(q,p,s,raised(q)),useful(q))) best=&q;
    }
    // Keep partial transactions when they preserve a known solution;
    // aggregate liquidation is needed for some odd-cost/shortage cases.
    if(best) return best->action;
    if(full) return full->action;
    return bankruptcy;
}

bool preserves_reserve(Money before,Money after,Money cost,Money reserve) {
    return after>=reserve || (after>=before && cost==0);
}

std::optional<DecisionAction> choose_investment(const FinancialOpportunity& f,const AiPersonality& p,
                                               const AdvancedPlayerSettings& s) {
    const auto tuning=detail::strategy(p.difficulty,s.stupid);
    const bool hard=tuning.style==detail::AiStyle::hard;
    const bool simple=tuning.style==detail::AiStyle::easy || tuning.style==detail::AiStyle::stupid;
    const auto threshold=[&](bool redeem){return redeem?tuning.redeem_threshold:tuning.build_threshold;};
    const FinanceQuote* best=nullptr;
    Money best_value=0,best_cost=1;
    std::optional<DecisionAction> pass;
    for(const auto& q:f.quotes) {
        if(q.action.kind==D::roll_movement || q.action.kind==D::continue_turn || q.action.kind==D::building_pass) {
            pass=q.action;
            continue;
        }
        if(!q.group || !preserves_reserve(f.cash,q.cash_after,q.investment_cost,f.reserve)) continue;
        if(hard && q.releases_scarce_houses) continue;
        if(!simple && q.timed_wealth_loss) continue;
        const bool redeem=q.action.kind==D::redeem;
        if(redeem && !s.unmortgage && !q.complete_group) continue;
        if(q.funding_group && (simple || (q.funding_complete && !q.complete_group) ||
            (q.funding_complete==q.complete_group &&
                preference(*q.funding_group,p,s)>=preference(*q.group,p,s)))) continue;

        const auto gains=weighted_rent(q,p,s,true);
        const auto losses=weighted_rent(q,p,s,false);
        auto benefit=difference(gains,losses);
        // Retain the Normal/Easy abstract option premium. Hard instead
        // values a concrete executable same-group continuation; Stupid
        // sees immediate rent only.
        if(redeem && q.unlocks_construction && !hard && !s.stupid)
            benefit=sat_add(benefit,percent(q.investment_cost,10));
        Money cost=q.investment_cost;
        bool qualifies=benefit>0 && benefit>=percent(cost,threshold(redeem));
        if(hard) {
            if(q.milestone_remaining_gain>0 &&
                q.milestone_remaining_cost<=difference(q.cash_after,f.reserve)) {
                const auto total_cost=sat_add(cost,q.milestone_remaining_cost);
                const auto goal_gain=percent(q.milestone_remaining_gain,preference(*q.group,p,s)+20U);
                const auto total_gain=difference(sat_add(gains,goal_gain),losses);
                if(total_gain>0 && total_gain>=percent(total_cost,tuning.build_threshold) &&
                    (!qualifies || greater_ratio(total_gain,std::max(Money{1},total_cost),
                                                 benefit,std::max(Money{1},cost)))) {
                    cost=total_cost;benefit=total_gain;qualifies=true;
                }
            }
            for(const auto& follow:q.continuations) {
                const bool next_redeem=follow.action.kind==D::redeem;
                if(next_redeem && !s.unmortgage && !follow.complete_group) continue;
                if(!preserves_reserve(q.cash_after,follow.cash_after,follow.investment_cost,f.reserve)) continue;
                const auto combined_gain=difference(sat_add(gains,weighted_rent(follow,p,s,true)),
                    sat_add(losses,weighted_rent(follow,p,s,false)));
                const auto combined_cost=sat_add(q.investment_cost,follow.investment_cost);
                const auto required=sat_add(percent(q.investment_cost,threshold(redeem)),
                    percent(follow.investment_cost,threshold(next_redeem)));
                if(combined_gain==0 || combined_gain<required) continue;
                if(!qualifies || greater_ratio(combined_gain,std::max(Money{1},combined_cost),
                                               benefit,std::max(Money{1},cost))) {
                    benefit=combined_gain;cost=combined_cost;qualifies=true;
                }
            }
        }
        if(!qualifies) continue;
        // Respect live redemption settings at every level. Stupid does not
        // recognize completed-group priority, but cannot violate the setting.
        // Stupid prefers clearing a debt even when building would yield far
        // more. Otherwise it confuses investment size with quality.
        const bool priority=redeem && (q.complete_group || s.stupid);
        const bool best_priority=best && best->action.kind==D::redeem && (best->complete_group || s.stupid);
        const bool better=s.stupid ? cost>best_cost : simple ? benefit>best_value :
            greater_ratio(benefit,std::max(Money{1},cost),best_value,best_cost);
        if(!best || (priority && !best_priority) || (priority==best_priority && better)) {
            best=&q;best_value=benefit;best_cost=std::max(Money{1},cost);
        }
    }
    if(best) return best->action;
    return pass;
}
} // namespace

std::optional<FinancialOpportunity> financial_opportunity(const GameState& game) {
    const auto context=decision_context(game);
    if(!context) return std::nullopt;
    if(!transaction_boundary(context->phase) && context->phase!=P::awaiting_debt &&
        context->phase!=P::awaiting_jail_fine && context->phase!=P::awaiting_building_auction &&
        context->phase!=P::awaiting_bankruptcy_mortgages) return std::nullopt;
    const auto actor=context->actor;
    const auto& player=game.player(actor);
    FinancialOpportunity facts{};
    facts.context=*context;
    facts.cash=player.cash;
    const auto difficulty=player.personality?player.personality->difficulty:AiDifficulty::normal;
    switch(context->phase) {
    case P::awaiting_roll: case P::awaiting_turn_end: case P::between_turns:
        facts.reserve=estimate_ai_cash_reserve(game,actor,difficulty,player.personality && player.advanced.stupid);
        investment_quotes(game,actor,facts);
        break;
    case P::awaiting_building_auction:
        facts.reserve=estimate_ai_cash_reserve(game,actor,difficulty,player.personality && player.advanced.stupid);
        building_bid_quotes(game,actor,facts);
        break;
    case P::awaiting_debt: case P::awaiting_jail_fine:
        debt_quotes(game,actor,facts);break;
    case P::awaiting_bankruptcy_mortgages:
        // Retain safely at transfer; ordinary redemption is evaluated by
        // the investment policy at the next opportunity.
        facts.quotes.push_back(basic_quote({D::mortgage_retain_all},facts.cash));
        break;
    default: break;
    }
    return facts;
}

std::vector<DecisionAction> financial_actions(const FinancialOpportunity& opportunity) {
    std::vector<DecisionAction> result;
    for(const auto& quote:opportunity.quotes) result.push_back(quote.action);
    return result;
}

std::optional<DecisionAction> RuleBasedFinancePolicy::choose(const AiPersonality&,
    const AdvancedPlayerSettings&,const DecisionContext&,const std::vector<DecisionAction>&) const {
    return std::nullopt;
}

std::optional<DecisionAction> RuleBasedFinancePolicy::choose_with_finance(const AiPersonality& personality,
    const AdvancedPlayerSettings& settings,const DecisionContext& context,const std::vector<DecisionAction>& actions,
    const FinancialOpportunity& opportunity) const {
    if(context!=opportunity.context) throw std::logic_error("Mismatched financial actor");
    std::optional<DecisionAction> selected;
    if(opportunity.debt) selected=choose_debt(opportunity,personality,settings);
    else if(context.phase==P::awaiting_bankruptcy_mortgages) selected=DecisionAction{D::mortgage_retain_all};
    else selected=choose_investment(opportunity,personality,settings);
    if(selected && std::find(actions.begin(),actions.end(),*selected)==actions.end())
        throw std::logic_error("Financial action not offered");
    return selected;
}

std::optional<DecisionAction> step_ai_finance(GameState& game) {
    const auto context=decision_context(game);
    if(!context || game.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    if(!transaction_boundary(context->phase) && context->phase!=P::awaiting_debt &&
        context->phase!=P::awaiting_jail_fine && context->phase!=P::awaiting_building_auction &&
        context->phase!=P::awaiting_bankruptcy_mortgages) return std::nullopt;
    const auto choice=choose_ai_action(game,RuleBasedFinancePolicy{});
    if(!choice || choice->kind==D::roll_movement || choice->kind==D::continue_turn) return std::nullopt;
    const auto id=context->actor;
    // Exhaust safe engine funding first; before otherwise declaring bankruptcy,
    // give a legal bounded, fully funded voluntary rescue offer a chance.
    if(choice->kind==D::bankruptcy) {
        if(const auto trade=step_ai_trade(game)) return trade;
    }
    switch(choice->kind) {
    case D::build: game.build(id,*choice->space,game.preview_build(id,*choice->space));break;
    case D::redeem: game.redeem(id,*choice->space);break;
    case D::funded_build: {
        auto next=game;
        next.mortgage(id,*choice->funding_space);
        next.build(id,*choice->space,next.preview_build(id,*choice->space));
        game=std::move(next);
        break;
    }
    case D::debt_mortgage: case D::debt_sell: case D::debt_liquidate: apply_funding(game,id,*choice);break;
    case D::debt_pay: game.pay_pending_debt(id);break;
    case D::bankruptcy: game.declare_bankruptcy(id,game.preview_bankruptcy(id));break;
    case D::building_minimum_bid: game.bid_building(id,*choice->amount,game.preview_building_bid(id,*choice->amount));break;
    case D::building_pass: game.pass_building(id);break;
    case D::mortgage_retain_all: {
        std::vector<MortgageDecision> choices;
        for(const auto space:game.bankruptcy_context()->inherited_mortgages)
            choices.push_back({space,MortgageTransferChoice::retain});
        game.choose_bankruptcy_mortgages(id,choices);
        break;
    }
    default: throw std::logic_error("Not a financial action");
    }
    return choice;
}
} // namespace property_game
