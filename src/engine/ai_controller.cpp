#include "property_game/ai_controller.hpp"
#include "property_game/acquisition_ai.hpp"
#include "property_game/finance_ai.hpp"
#include "property_game/trade_ai.hpp"
#include "ai_strategy.hpp"

#include <algorithm>
#include <stdexcept>
#include <limits>

namespace property_game {
namespace {
using P=TurnPhase;
using D=DecisionKind;

// Public immediate tax amounts: percentage rounds down. Overflow of gross
// worth cannot justify choosing an unrepresentable amount over a valid flat fee.
Money income_tax(const GameState& g,PlayerId id) {
    const auto taxes=effective_tax_rules(g.rules(),g.board().taxes());
    if(g.rules().income_tax_mode==IncomeTaxMode::flat) return taxes.income_flat;
    try {
        const auto gross=g.wealth(id).gross_tax_worth;
        const auto percent=static_cast<Money>(taxes.income_percent);
        const auto amount=checked_add((gross/100)*percent,(gross%100)*percent/100);
        if(g.rules().income_tax_mode==IncomeTaxMode::percentage) return amount;
        return std::min(taxes.income_flat,amount);
    } catch(const std::overflow_error&) {return taxes.income_flat;}
}

Money score_add(Money a,Money b) {
    try {return checked_add(a,b);}
    catch(const std::overflow_error&) {return b>0?std::numeric_limits<Money>::max():std::numeric_limits<Money>::min();}
}

bool leave_jail(const GameState& g,PlayerId actor) {
    const auto& player=g.player(actor);
    const auto tuning=detail::strategy(player.personality->difficulty,player.advanced.stupid);
    std::size_t unowned=0;
    Money peak=0;
    for(const auto& space:g.board().spaces()) {
        if(!space.deed) continue;
        const auto owner=g.property(space.id).owner;
        if(!owner) ++unowned;
        else if(*owner!=actor) {
            try {peak=std::max(peak,g.quote_ordinary_rent(space.id,2U*g.rules().dice_sides));}
            catch(const std::overflow_error&) {peak=std::numeric_limits<Money>::max();}
        }
    }
    if(tuning.style==detail::AiStyle::stupid) return unowned<=5;
    if(tuning.style==detail::AiStyle::easy) return true;
    if(!g.rules().jailed_receive_rent) return true;
    if(tuning.style==detail::AiStyle::hard && peak>player.cash && unowned<12) return false;
    return unowned>=4 || peak<=g.rules().go_salary/2;
}

SpaceId speed_destination(const GameState& g,PlayerId actor) {
    const auto choices=g.speed_destinations();
    if(choices.empty()) throw std::logic_error("No legal speed destination");
    const auto& p=g.player(actor);
    const auto taxes=effective_tax_rules(g.rules(),g.board().taxes());
    const auto score=[&](SpaceId id) {
        const auto& s=g.board().by_id(id);
        // Saturation at pathological custom values preserves deterministic
        // cross-platform integral ordering; ordinary values are exact.
        Money value=0;
        if(g.board().position_of(id)<g.board().position_of(p.location) && s.kind!=SpaceKind::go_to_jail)
            value=score_add(value,g.rules().go_salary);
        if(s.deed) {
            const auto owner=g.property(id).owner;
            if(owner && *owner!=actor) {
                const auto roll=*g.speed_roll();
                const auto bonus=roll.face<=SpeedFace::three?static_cast<std::uint32_t>(roll.face):0U;
                const auto total=s.kind==SpaceKind::utility && g.rules().utility_roll_mode==UtilityRollMode::fresh?
                    g.rules().dice_sides+1U:roll.dice.total()+bonus;
                try {value=score_add(value,-g.quote_ordinary_rent(id,total));}
                catch(const std::overflow_error&) {value=std::numeric_limits<Money>::min();}
            }
            else if(!owner && p.cash>=s.deed->price)
                value=score_add(value,s.deed->price/5);
        } else if(s.kind==SpaceKind::income_tax) value=score_add(value,-income_tax(g,actor));
        else if(s.kind==SpaceKind::luxury_tax) value=score_add(value,-taxes.luxury_tax);
        else if(s.kind==SpaceKind::go_to_jail) value=score_add(value,-g.rules().go_salary);
        else if(s.kind==SpaceKind::free_parking)
            value=score_add(score_add(value,g.rules().free_parking_fixed_reward.value_or(0)),g.bank().parking_escrow);
        return value;
    };
    return *std::max_element(choices.begin(),choices.end(),[&](auto a,auto b){return score(a)<score(b);});
}
}

std::optional<DecisionAction> step_ai(GameState& g, AiStepPresentation* presentation) {
    if (presentation) *presentation = {};
    const auto context=decision_context(g);
    if(!context || g.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    const auto id=context->actor;
    switch(context->phase) {
    case P::awaiting_start_order: {
        const auto order = g.roll_for_order(id);
        if (presentation) presentation->dice = order.dice;
        return DecisionAction{D::roll_order};
    }
    case P::awaiting_roll: {
        if(g.player(id).jailed && leave_jail(g,id)) {
            if(!g.player(id).jail_cards.empty()) {
                const auto card=g.player(id).jail_cards.front();
                g.use_jail_card(id,card);return DecisionAction{D::use_jail_card};
            }
            if(g.player(id).cash>=g.rules().jail_fine &&
                (!g.bank().cash_reserve || *g.bank().cash_reserve<=
                    std::numeric_limits<Money>::max()-g.rules().jail_fine)) {
                (void)g.pay_jail_fine(id);return DecisionAction{D::pay_jail_fine};
            }
        }
        if(const auto finance=step_ai_finance(g)) return finance;
        if(const auto trade=step_ai_trade(g,presentation?&presentation->trade_reason:nullptr)) return trade;
        const auto movement = g.roll_movement(id);
        if (presentation) { presentation->dice = movement.dice; presentation->movement = movement; }
        return DecisionAction{D::roll_movement};
    }
    case P::awaiting_turn_end: case P::between_turns:
        if(const auto finance=step_ai_finance(g)) return finance;
        if(const auto trade=step_ai_trade(g,presentation?&presentation->trade_reason:nullptr)) return trade;
        g.continue_turn(id);return DecisionAction{D::continue_turn};
    case P::awaiting_auction:
        if(const auto a=step_ai_acquisition(g)) return a;
        break;
    case P::awaiting_trade:
        if(const auto a=step_ai_trade(g,presentation?&presentation->trade_reason:nullptr)) return a;
        break;
    case P::awaiting_debt: case P::awaiting_jail_fine:
    case P::awaiting_building_auction: case P::awaiting_bankruptcy_mortgages:
        if(const auto a=step_ai_finance(g)) return a;
        break;
    case P::awaiting_speed_choice: {
        const auto dest=speed_destination(g,id);
        const auto movement = g.choose_speed_destination(id,dest);
        if (presentation) presentation->movement = movement;
        return DecisionAction{D::choose_speed_destination,dest};
    }
    case P::awaiting_landing: {
        const auto& square=g.board().by_id(g.pending_landing()->space);
        if(square.deed) {
            if(g.property(square.id).owner) {
                (void)g.resolve_owned_landing(id);return DecisionAction{D::resolve_owned};
            }
            if(const auto a=step_ai_acquisition(g)) return a;
            break;
        }
        if(square.kind==SpaceKind::chance || square.kind==SpaceKind::community_chest) {
            (void)g.draw_card(id);return DecisionAction{D::draw_card};
        }
        if(square.kind==SpaceKind::income_tax || square.kind==SpaceKind::luxury_tax) {
            if(square.kind==SpaceKind::income_tax && g.rules().income_tax_mode==IncomeTaxMode::choice) {
                const auto flat=effective_tax_rules(g.rules(),g.board().taxes()).income_flat;
                const bool cheaper=income_tax(g,id)<flat;
                (void)g.resolve_tax_landing(id,cheaper?TaxChoice::percentage:TaxChoice::flat);
                return DecisionAction{cheaper?D::tax_percentage:D::tax_flat};
            }
            (void)g.resolve_tax_landing(id);return DecisionAction{D::resolve_tax};
        }
        (void)g.resolve_no_action_landing(id);return DecisionAction{D::resolve_space};
    }
    case P::awaiting_card_choice:
        // No hidden deck order; take the open card alternative rather than
        // committing to a discretionary fixed payment.
        g.choose_card_action(id,CardChoice::draw_chance);return DecisionAction{D::card_draw_chance};
    case P::awaiting_stalemate_confirmation:
        g.decide_stalemate(g.pending_stalemate()->id,true);return DecisionAction{D::intervention_accept};
    case P::awaiting_rent_challenge:
        // A pending timed challenge only ever belongs to a human owner.
        throw std::logic_error("Unexpected AI rent challenge");
    case P::finished: return std::nullopt;
    }
    throw std::logic_error("No AI action for mandatory decision phase");
}
} // namespace property_game
