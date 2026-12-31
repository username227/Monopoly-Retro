#include "property_game/acquisition_ai.hpp"
#include "ai_strategy.hpp"
#include "finance_math.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace property_game {
namespace {
constexpr Money money_max=std::numeric_limits<Money>::max();

// Valuation is advisory, not an accounting transaction. Saturate heuristic
// quantities for extreme custom boards; real transactions use checked engine math.
Money sat_add(Money a,Money b) noexcept {
    return a>money_max-b?money_max:a+b;
}
Money sat_multiply(Money amount,std::uint32_t factor) noexcept {
    return factor!=0U && amount>money_max/factor?money_max:amount*factor;
}
Money percentage(Money amount,std::uint32_t percent) noexcept {
    return sat_add(sat_multiply(amount/100,percent),
        (amount%100)*percent/100);
}
Money positive_difference(Money a,Money b) noexcept { return a>b?a-b:0; }

Money standalone_rent(const DeedDefinition& deed,std::uint32_t mean_dice) {
    if(const auto* s=std::get_if<StreetRents>(&deed.rents)) return s->by_level[0];
    if(const auto* r=std::get_if<RailroadRents>(&deed.rents)) return r->by_count[0];
    return sat_multiply(static_cast<Money>(mean_dice),std::get<UtilityRents>(deed.rents).dice_multiplier[0]);
}

Money opposing_rent(const GameState& game,PlayerId actor,const SpaceDefinition& space,std::uint32_t dice) {
    if(!space.deed) return 0;
    const auto& property=game.property(space.id);
    if(!property.owner || *property.owner==actor) return 0;
    try {return game.quote_ordinary_rent(space.id,dice);}
    catch(const std::overflow_error&) {return money_max;}
}

void risk_facts(const GameState& game,PlayerId actor,AcquisitionOpportunity& facts) {
    const auto sides=game.rules().dice_sides;
    const auto speed_bonus=game.speed_die_active(actor)?3U:0U;
    for(const auto& space:game.board().spaces()) {
        const auto utility_bonus=game.rules().utility_roll_mode==UtilityRollMode::fresh?0U:speed_bonus;
        facts.peak_opponent_rent=std::max(facts.peak_opponent_rent,
            opposing_rent(game,actor,space,2U*sides+utility_bonus));
    }
    // Exact ordered-pair weights for a hypothetical next regular roll from
    // the actor's public square. No card chains, jail timing, Speed Die
    // follow-ups or future development are simulated. Fresh utilities use
    // mean dice separately, not a random supplementary roll.
    const auto position=game.board().position_of(game.player(actor).location);
    const auto count=game.board().spaces().size();
    const auto denominator=static_cast<Money>(sides)*sides;
    Money whole=0,remainder=0;
    for(std::uint32_t total=2;total<=2U*sides;++total) {
        const auto weight=static_cast<Money>(total<=sides+1U?total-1U:2U*sides+1U-total);
        const auto& space=game.board().at_position((position+total)%count);
        const auto dice=space.kind==SpaceKind::utility &&
            game.rules().utility_roll_mode==UtilityRollMode::fresh?sides+1U:total;
        const auto rent=opposing_rent(game,actor,space,dice);
        // A fresh utility roll can reach its own full legal total. This is
        // still public hypothetical exposure, not a sample of future dice.
        const auto immediate=space.kind==SpaceKind::utility &&
            game.rules().utility_roll_mode==UtilityRollMode::fresh?
                opposing_rent(game,actor,space,2U*sides):rent;
        facts.reachable_peak_rent=std::max(facts.reachable_peak_rent,immediate);
        whole=sat_add(whole,(rent/denominator)*weight);
        remainder+=(rent%denominator)*weight;
    }
    facts.expected_next_roll_rent=sat_add(whole,remainder/denominator);
}

// Match development serials across all changed sites rather than charging for
// moved units. Subtract actual capped refund before saturating remaining cost.
Money redistribution_loss(const DevelopmentPlan& plan) {
    Money refund=plan.refund_paid;
    Money loss=0;
    for(const auto& change:plan.changes) {
        for(const auto& unit:change.before) {
            const auto retained=std::any_of(plan.changes.begin(),plan.changes.end(),[&](const auto& candidate){
                return std::any_of(candidate.after.begin(),candidate.after.end(),
                    [&](const auto& after){return after.serial==unit.serial;});
            });
            if(retained) continue;
            const auto covered=std::min(refund,unit.cost);
            refund-=covered;
            loss=sat_add(loss,unit.cost-covered);
        }
    }
    return loss;
}

Money reserve_from_facts(const AcquisitionOpportunity& f, const detail::Strategy& strategy) {
    const auto& w=strategy.acquisition;
    const auto floor=std::max(percentage(f.go_salary,w.reserve),percentage(f.tax_and_jail_buffer,w.reserve));
    const auto risk=std::max({percentage(f.peak_opponent_rent,w.peak),
        percentage(f.expected_next_roll_rent,w.expected),percentage(f.reachable_peak_rent,w.reachable_peak)});
    // Collateral is a liquidity buffer, not cash or permission to spend it.
    // Normal/Hard count at most a quarter of the risk reserve against it.
    const auto discount=strategy.style==detail::AiStyle::normal || strategy.style==detail::AiStyle::hard?
        std::min(percentage(risk,25),percentage(f.liquid_collateral,25)):0;
    return std::max(floor,risk-discount);
}

void populate_risk_facts(const GameState& game, PlayerId actor, AcquisitionOpportunity& facts) {
    facts.go_salary=game.rules().go_salary;
    const auto tax=effective_tax_rules(game.rules(),game.board().taxes());
    // Percentage-only tax depends on wealth; this is deliberately a fixed-
    // expense reserve proxy, not a tax bill or debt calculation.
    facts.tax_and_jail_buffer=std::max(tax.luxury_tax,game.rules().jail_fine);
    if(game.rules().income_tax_mode!=IncomeTaxMode::percentage)
        facts.tax_and_jail_buffer=std::max(facts.tax_and_jail_buffer,tax.income_flat);
    risk_facts(game,actor,facts);
    for(const auto& space:game.board().spaces()) {
        if(!space.deed || game.property(space.id).owner!=actor || game.property(space.id).mortgage_principal)
            continue;
        const bool developed=std::any_of(game.board().spaces().begin(),game.board().spaces().end(),[&](const auto& member){
            return member.deed && member.deed->group==space.deed->group &&
                game.property(member.id).owner==actor && !game.property(member.id).development_costs.empty();
        });
        if(!developed) facts.liquid_collateral=sat_add(facts.liquid_collateral,space.deed->mortgage_value);
    }
    if(game.bank().cash_reserve) facts.liquid_collateral=std::min(facts.liquid_collateral,*game.bank().cash_reserve);
}

// A public, hypothetical rival purchase, not a prediction of their dice or
// private strategy. Sum the incremental rent on the streets then estimate
// exposure per circuit using the ordinary mean movement distance.
void blocking_facts(const GameState& game,PlayerId rival,const SpaceDefinition& target,
                    Money price,AcquisitionOpportunity& facts) {
    if(target.kind!=SpaceKind::street) return;
    const auto& rules=game.rules();
    const auto& seat=game.player(rival);
    const auto mean=rules.dice_sides+1U;
    Money base=0,redemption=0,development=0;
    bool mortgaged=false;
    struct Step {std::size_t level;Money cost,gain;};
    std::vector<Step> steps;
    for(const auto& space:game.board().spaces()) {
        if(!space.deed || space.deed->group!=target.deed->group) continue;
        const auto& state=game.property(space.id);
        const auto& rents=std::get<StreetRents>(space.deed->rents);
        if(state.mortgage_principal) {
            mortgaged=true;
            redemption=sat_add(redemption,sat_add(*state.mortgage_principal,state.mortgage_interest_due));
        }
        Money old=0;
        if(state.owner) {
            try {old=game.quote_ordinary_rent(space.id,mean);}
            catch(const std::overflow_error&) {old=money_max;}
        }
        const auto complete=state.development_costs.empty()?sat_multiply(rents.by_level[0],2U):old;
        if(!state.mortgage_principal) base=sat_add(base,positive_difference(complete,old));
        auto prior=complete;
        for(std::size_t level=state.development_costs.size();
            level<std::min<std::size_t>(3,rules.houses_before_hotel);++level) {
            const auto rent=rents.by_level[level+1U];
            steps.push_back({level+1U,rents.house_cost,positive_difference(rent,prior)});
            prior=rent;
        }
    }
    // When mortgages invalidate the group bonus, count only the target's
    // standalone rent until redemption takes place.
    if(mortgaged&&!rules.group_bonus_includes_mortgages)
        base=std::get<StreetRents>(target.deed->rents).by_level[0];
    facts.blocking_base_rent=base/static_cast<Money>(mean);
    if(!rules.require_complete_group || (seat.jailed&&!rules.jailed_can_build_sell) ||
        (mortgaged&&seat.jailed&&!rules.jailed_can_mortgage_redeem) || seat.cash<price) return;
    auto budget=seat.cash-price;
    if(redemption>budget) return;
    budget-=redemption;
    // Model even building in successive levels, choosing higher marginal
    // rent first within each level. Never count unavailable houses.
    std::stable_sort(steps.begin(),steps.end(),[](const auto& a,const auto& b) {
        return a.level!=b.level?a.level<b.level:a.gain>b.gain;
    });
    const auto limit=game.bank().houses_available?
        std::min(steps.size(),static_cast<std::size_t>(*game.bank().houses_available)):steps.size();
    for(std::size_t i=0;i<limit;++i) {
        if(steps[i].cost>budget) break;
        budget-=steps[i].cost;
        development=sat_add(development,steps[i].gain);
    }
    facts.blocking_development_rent=development/static_cast<Money>(mean);
}

void validate_facts(const AcquisitionOpportunity& f) {
    const auto nonnegative=[](Money value){return value>=0;};
    if(!nonnegative(f.list_price) || !nonnegative(f.cash) || !nonnegative(f.standalone_rent) ||
        !nonnegative(f.go_salary) || !nonnegative(f.tax_and_jail_buffer) ||
        !nonnegative(f.peak_opponent_rent) || !nonnegative(f.expected_next_roll_rent) ||
        !nonnegative(f.redistribution_loss) || !nonnegative(f.reachable_peak_rent) || !nonnegative(f.liquid_collateral) ||
        !nonnegative(f.blocking_base_rent) || !nonnegative(f.blocking_development_rent) ||
        (f.offered_price && !nonnegative(*f.offered_price)) ||
        (f.cash_after && (!f.offered_price || !nonnegative(*f.cash_after))) ||
        f.group_size==0U || f.group_size>BoardDefinition::space_count ||
        f.own_group_count>=f.group_size || f.largest_opponent_group_count>=f.group_size ||
        f.own_group_count+f.largest_opponent_group_count>=f.group_size)
        throw std::invalid_argument("Invalid AI acquisition facts");
}
}

std::optional<AcquisitionOpportunity> acquisition_opportunity(const GameState& game) {
    const auto context=decision_context(game);
    if(!context) return std::nullopt;
    const auto actor=context->actor;
    std::optional<SpaceId> target;
    std::optional<Money> price;
    if(context->phase==TurnPhase::awaiting_landing) {
        const auto& space=game.board().by_id(game.pending_landing()->space);
        if(!space.deed || game.property(space.id).owner) return std::nullopt;
        target=space.id;
        price=space.deed->price;
    } else if(context->phase==TurnPhase::awaiting_auction) {
        target=game.auction()->space;
        price=game.minimum_bid();
    } else return std::nullopt;
    const auto& deed=game.board().by_id(*target).deed.value();
    AcquisitionOpportunity facts{};
    facts.space=*target;
    facts.group=deed.group;
    facts.list_price=deed.price;
    facts.cash=game.player(actor).cash;
    facts.standalone_rent=standalone_rent(deed,game.rules().dice_sides+1U);
    populate_risk_facts(game,actor,facts);
    for(const auto& space:game.board().spaces()) {
        if(space.deed && space.deed->group==deed.group) {
            ++facts.group_size;
            if(game.property(space.id).owner==actor) ++facts.own_group_count;
        }
    }
    for(const auto& p:game.players()) {
        if(!p.active || p.id==actor) continue;
        std::uint32_t owned=0;
        for(const auto& space:game.board().spaces()) {
            if(space.deed && space.deed->group==deed.group && game.property(space.id).owner==p.id) ++owned;
        }
        facts.largest_opponent_group_count=std::max(facts.largest_opponent_group_count,owned);
        if(owned!=0U&&owned+1U==facts.group_size&&price)
            blocking_facts(game,p.id,game.board().by_id(*target),*price,facts);
    }
    facts.wealth_horizon=detail::short_wealth_horizon(game);
    facts.offered_price=price;
    if(price) {
        try {
            const auto preview=context->phase==TurnPhase::awaiting_landing?
                game.preview_purchase(actor):game.preview_bid(actor,*price);
            facts.cash_after=preview.cash_after;
            facts.redistribution_loss=redistribution_loss(preview.development);
        } catch(const std::logic_error&) {
            // Not a legal/funded acquisition. Pass/decline remains available.
        } catch(const std::overflow_error&) {
            // A real engine transaction cannot represent this quote.
        }
    }
    return facts;
}

AcquisitionEvaluation evaluate_acquisition(const AcquisitionOpportunity& f,
    const AiPersonality& personality,const AdvancedPlayerSettings& settings) {
    validate_facts(f);
    const auto tuning=detail::strategy(personality.difficulty,settings.stupid);
    const auto& w=tuning.acquisition;
    const auto preference=settings.stupid?personality.preferences.end():
        std::find(personality.preferences.begin(),personality.preferences.end(),f.group);
    const auto preferred=preference!=personality.preferences.end();
    const auto rank=preferred?static_cast<std::uint32_t>(preference-personality.preferences.begin()):0U;
    // An omitted group receives no preference premium and is an opportunistic
    // bargain/defensive target, not something the AI actively pursues.
    std::uint32_t factor=settings.stupid?detail::prestige(f.group):
        preferred?w.preferred_base+20U-2U*std::min(rank,9U):w.omitted_base;
    factor+=w.progress*std::min(f.own_group_count,3U);
    if(f.own_group_count!=0U && f.own_group_count+1U==f.group_size) factor+=w.complete;
    const bool blocking=f.largest_opponent_group_count!=0U && f.largest_opponent_group_count+1U==f.group_size;
    if(blocking) factor+=w.block;
    const auto yield=std::min(percentage(f.list_price,20U),percentage(f.standalone_rent,w.yield));
    auto value=sat_add(percentage(f.list_price,factor),yield);
    // Existing denial premium remains even when the opponent lacks cash.
    // Strategic seats also price projected avoidable rent over a modest
    // number of circuits; Hard looks farther ahead than Normal or Easy.
    const auto circuits=tuning.style==detail::AiStyle::hard?3U:tuning.style==detail::AiStyle::normal?2U:
        tuning.style==detail::AiStyle::easy?1U:0U;
    const auto defense=blocking&&!f.wealth_horizon?sat_multiply(
        sat_add(f.blocking_base_rent,f.blocking_development_rent),circuits):0;
    value=sat_add(value,defense);
    if(f.wealth_horizon && (tuning.style==detail::AiStyle::normal || tuning.style==detail::AiStyle::hard))
        value=std::min(value,f.list_price);
    auto reserve=reserve_from_facts(f,tuning);
    if(defense>0&&(tuning.style==detail::AiStyle::normal||tuning.style==detail::AiStyle::hard)) {
        // Exchange some discretionary liquidity for proven defensive value,
        // but never remove the near-term rent buffer or all fixed-expense cash.
        const auto immediate=std::max({percentage(f.expected_next_roll_rent,w.expected),
            percentage(f.reachable_peak_rent,w.reachable_peak),
            positive_difference(f.reachable_peak_rent,f.liquid_collateral)});
        const auto minimum=std::max(immediate,percentage(f.tax_and_jail_buffer,w.reserve/2U));
        reserve=std::min(reserve,std::max(minimum,positive_difference(reserve,defense)));
    }
    // Do not count speculative collateral or future development refunds as cash.
    // The funding planner evaluates actual staged mortgages before committing.
    const auto ceiling=std::min(positive_difference(value,f.redistribution_loss),
        positive_difference(f.cash,reserve));
    const bool acceptable=f.offered_price && f.cash_after && value>=f.redistribution_loss &&
        *f.offered_price<=ceiling && *f.offered_price<=f.cash &&
        (*f.cash_after>=reserve || (*f.offered_price==0 && *f.cash_after>=f.cash));
    return {value,reserve,ceiling,acceptable};
}

Money estimate_ai_cash_reserve(const GameState& game, PlayerId actor, AiDifficulty difficulty,bool stupid) {
    AcquisitionOpportunity facts{};
    populate_risk_facts(game,actor,facts);
    return reserve_from_facts(facts,detail::strategy(difficulty,stupid));
}

std::optional<DecisionAction> RuleBasedAcquisitionPolicy::choose(
    const AiPersonality&,const AdvancedPlayerSettings&,const DecisionContext&,
    const std::vector<DecisionAction>&) const {
    return std::nullopt; // No strategic policy outside acquisition in 4.2.
}

std::optional<DecisionAction> RuleBasedAcquisitionPolicy::choose_with_acquisition(
    const AiPersonality& personality,const AdvancedPlayerSettings& settings,const DecisionContext& context,
    const std::vector<DecisionAction>& actions,const std::optional<AcquisitionOpportunity>& opportunity) const {
    if(!opportunity) return std::nullopt;
    const auto e=evaluate_acquisition(*opportunity,personality,settings);
    const auto find=[&](DecisionKind kind)->std::optional<DecisionAction> {
        const auto action=std::find_if(actions.begin(),actions.end(),[kind](const auto& a){return a.kind==kind;});
        if(action==actions.end()) return std::nullopt;
        return *action;
    };
    if(context.phase==TurnPhase::awaiting_auction) {
        if(e.acceptable) {
            const auto bid=find(DecisionKind::auction_minimum_bid);
            if(bid && bid->amount==opportunity->offered_price) {
                auto best=*bid;
                for(const auto& action:actions) if(action.kind==DecisionKind::auction_minimum_bid&&
                    action.amount&&*action.amount<=e.maximum_price&&*action.amount>*best.amount) best=action;
                return best;
            }
        }
        return find(DecisionKind::auction_pass);
    }
    if(context.phase==TurnPhase::awaiting_landing) {
        if(e.acceptable) {
            if(const auto purchase=find(DecisionKind::purchase)) return purchase;
        }
        return find(DecisionKind::decline_purchase);
    }
    return std::nullopt;
}

namespace {
// Cost of interrupting existing income and delaying development. Use the
// actual portfolio rent change, including the other railroads/utilities,
// rather than ranking collateral solely by its face value.
Money mortgage_cost(const GameState& before,const GameState& after,PlayerId actor,
                    const SpaceDefinition& source,const AcquisitionOpportunity& target) {
    auto cost=after.property(source.id).mortgage_interest_due;
    const auto group=source.deed->group;
    const auto dice=before.rules().dice_sides+1U;
    unsigned owned=0,total=0;
    for(const auto& member:before.board().spaces()) {
        if(!member.deed || member.deed->group!=group) continue;
        ++total;
        if(before.property(member.id).owner!=actor) continue;
        ++owned;
        cost=sat_add(cost,positive_difference(before.quote_ordinary_rent(member.id,dice),
            after.quote_ordinary_rent(member.id,dice)));
    }
    // A mortgage on a complete street group (or on the group this purchase
    // completes) also blocks construction until redeemed. Preserve that
    // development option unless the new acquisition is worth the sacrifice.
    if(source.kind==SpaceKind::street && (owned==total ||
       (group==target.group && target.own_group_count+1U==target.group_size)))
        cost=sat_add(cost,percentage(source.deed->mortgage_value,50));
    return cost;
}

struct FundedAcquisition {
    GameState next;
    DecisionAction action;
};

// Plan on copies, never mortgage merely in the hope of a future purchase.
// Try legal collateral individually, then extend the lowest-cost-per-dollar
// plan until the exact purchase/bid is viable. Stop at the first viable
// funding level; there is no random threshold or fixed number of mortgages.
std::optional<FundedAcquisition> fund_acquisition(const GameState& game,const DecisionContext& context) {
    const auto actor=context.actor;
    const auto& player=game.player(actor);
    if(!player.personality || player.advanced.stupid) return std::nullopt;
    const auto original=acquisition_opportunity(game);
    if(!original || !original->offered_price || *original->offered_price==0) return std::nullopt;
    const auto price=*original->offered_price;
    const auto valuation=evaluate_acquisition(*original,*player.personality,player.advanced);
    if(price>=valuation.strategic_value) return std::nullopt;
    const auto budget=valuation.strategic_value-price;
    auto staged=game;
    Money spent=0;
    for(;;) {
        struct Candidate { GameState next; Money cost; Money advance; };
        std::optional<Candidate> best;
        std::optional<Candidate> funded;
        for(const auto& source:game.board().spaces()) {
            if(!source.deed || staged.property(source.id).owner!=actor ||
               staged.property(source.id).mortgage_principal || !source.deed->mortgage_value) continue;
            try {
                auto next=staged;
                next.mortgage(actor,source.id);
                const auto advance=source.deed->mortgage_value;
                const auto cost=sat_add(spent,mortgage_cost(staged,next,actor,source,*original));
                if(cost>budget) continue;
                const auto opportunity=acquisition_opportunity(next);
                if(!opportunity) continue;
                auto facts=*opportunity;
                facts.redistribution_loss=sat_add(facts.redistribution_loss,cost);
                if(evaluate_acquisition(facts,*player.personality,player.advanced).acceptable) {
                    if(!funded || cost<funded->cost || (cost==funded->cost && advance<funded->advance))
                        funded=Candidate{std::move(next),cost,advance};
                    continue;
                }
                // Compare marginal cost per dollar without overflowing
                // custom-board currency values. Board order breaks ties.
                if(!best || detail::greater_ratio(best->cost-spent,best->advance,cost-spent,advance))
                    best=Candidate{std::move(next),cost,advance};
            } catch(const std::logic_error&) {} catch(const std::overflow_error&) {}
        }
        if(funded) {
            auto next=std::move(funded->next);
            if(context.phase==TurnPhase::awaiting_landing) {
                next.purchase_landing(actor,next.preview_purchase(actor));
                return FundedAcquisition{std::move(next),{DecisionKind::purchase}};
            }
            next.bid(actor,price,next.preview_bid(actor,price));
            return FundedAcquisition{std::move(next),{DecisionKind::auction_minimum_bid,{},price}};
        }
        if(!best) return std::nullopt;
        spent=best->cost;
        staged=std::move(best->next);
    }
}
}

std::optional<DecisionAction> step_ai_acquisition(GameState& game) {
    const auto context=decision_context(game);
    if(!context || (context->phase!=TurnPhase::awaiting_landing && context->phase!=TurnPhase::awaiting_auction))
        return std::nullopt;
    const auto choice=choose_ai_action(game,RuleBasedAcquisitionPolicy{});
    if(!choice) return std::nullopt;
    const auto actor=context->actor;
    if(choice->kind==DecisionKind::decline_purchase || choice->kind==DecisionKind::auction_pass) {
        if(auto funded=fund_acquisition(game,*context)) {
            game=std::move(funded->next);
            return funded->action;
        }
    }
    switch(choice->kind) {
    case DecisionKind::purchase: game.purchase_landing(actor,game.preview_purchase(actor)); break;
    case DecisionKind::decline_purchase: game.decline_landing(actor); break;
    case DecisionKind::auction_minimum_bid: game.bid(actor,*choice->amount,game.preview_bid(actor,*choice->amount)); break;
    case DecisionKind::auction_pass: game.pass_auction(actor); break;
    default: throw std::logic_error("Non-acquisition action selected");
    }
    return choice;
}
} // namespace property_game
