#include "property_game/decisions.hpp"
#include "property_game/finance_ai.hpp"
#include "property_game/acquisition_ai.hpp"
#include "property_game/trade_ai.hpp"

#include <algorithm>
#include <stdexcept>

namespace property_game {
namespace {
template<class F> bool available(F&& f) {
    try { f(); return true; }
    catch(const std::logic_error&) { return false; }
    catch(const std::overflow_error&) { return false; }
}
}

std::optional<DecisionContext> decision_context(const GameState& g) {
    using P=TurnPhase;
    std::optional<PlayerId> actor;
    switch(g.phase()) {
    case P::finished: return std::nullopt;
    case P::awaiting_start_order: actor=g.next_order_player(); break;
    case P::awaiting_auction: actor=g.auction()->next_bidder; break;
    case P::awaiting_building_auction: actor=g.building_auction()->next_bidder; break;
    case P::awaiting_rent_challenge: actor=g.pending_rent_challenge()->obligation.recipient; break;
    case P::awaiting_trade: actor=g.pending_trade()->preview.terms.recipient; break;
    case P::awaiting_bankruptcy_mortgages: actor=g.bankruptcy_context()->mortgage_recipient; break;
    case P::awaiting_debt: case P::awaiting_jail_fine: actor=g.pending_debt()->payer; break;
    default: actor=g.current_player(); break;
    }
    if(!actor) throw std::logic_error("Decision phase has no acting player");
    return DecisionContext{*actor,g.phase(),g.completed_moves()};
}

std::vector<DecisionAction> decision_actions(const GameState& g) {
    using P=TurnPhase;
    using D=DecisionKind;
    const auto ctx=decision_context(g);
    if(!ctx) return {};
    if(const auto finance=financial_opportunity(g)) {
        auto actions=financial_actions(*finance);
        if(ctx->phase==P::awaiting_roll && g.player(ctx->actor).jailed) {
            if(!g.player(ctx->actor).jail_cards.empty()) actions.push_back({D::use_jail_card});
            if(g.player(ctx->actor).cash>=g.rules().jail_fine &&
                available([&]{auto copy=g;(void)copy.pay_jail_fine(ctx->actor);}))
                actions.push_back({D::pay_jail_fine});
        }
        return actions;
    }
    const auto id=ctx->actor;
    std::vector<DecisionAction> result;
    const auto add=[&](D kind){result.push_back({kind});};
    switch(ctx->phase) {
    case P::awaiting_start_order: add(D::roll_order); break;
    case P::awaiting_roll: add(D::roll_movement); break;
    case P::awaiting_turn_end: case P::between_turns: add(D::continue_turn); break;
    case P::awaiting_speed_choice:
        for(const auto s:g.speed_destinations()) result.push_back({D::choose_speed_destination,s});
        break;
    case P::awaiting_landing: {
        const auto& space=g.board().by_id(g.pending_landing()->space);
        if(space.deed) {
            if(g.property(space.id).owner) {
                add(D::resolve_owned);
                if (g.can_attempt_rent_cheat(id)) add(D::attempt_rent_cheat);
            }
            else {
                add(D::decline_purchase);
                if(g.can_purchase_landing(id)) add(D::purchase);
            }
        } else if(space.kind==SpaceKind::chance || space.kind==SpaceKind::community_chest) add(D::draw_card);
        else if(space.kind==SpaceKind::income_tax && g.rules().income_tax_mode==IncomeTaxMode::choice) {
            add(D::tax_flat); add(D::tax_percentage);
        } else if(space.kind==SpaceKind::income_tax || space.kind==SpaceKind::luxury_tax) add(D::resolve_tax);
        else add(D::resolve_space);
        break;
    }
    case P::awaiting_rent_challenge:
        if (g.can_challenge_rent_cheat(id)) add(D::challenge_rent_cheat);
        break;
    case P::awaiting_card_choice: add(D::card_pay); add(D::card_draw_chance); break;
    case P::awaiting_auction: {
        add(D::auction_pass);
        const auto minimum=g.minimum_bid();
        if(minimum && available([&]{(void)g.preview_bid(id,*minimum);}))
            result.push_back({D::auction_minimum_bid,{},minimum});
        break;
    }
    case P::awaiting_building_auction: break; // handled by financial_opportunity
    case P::awaiting_trade:
        add(D::trade_reject);
        if(available([&]{(void)g.preview_trade(g.pending_trade()->preview.terms);})) add(D::trade_accept);
        break;
    case P::awaiting_debt: case P::awaiting_jail_fine:
    case P::awaiting_bankruptcy_mortgages: break; // handled by financial_opportunity
    case P::awaiting_stalemate_confirmation: add(D::intervention_cancel); add(D::intervention_accept); break;
    case P::finished: break;
    }
    return result;
}
std::optional<DecisionAction> AiPolicy::choose_with_acquisition(
    const AiPersonality& personality, const AdvancedPlayerSettings& settings,
    const DecisionContext& context, const std::vector<DecisionAction>& actions,
    const std::optional<AcquisitionOpportunity>&) const {
    return choose(personality,settings,context,actions);
}

std::optional<DecisionAction> AiPolicy::choose_with_finance(
    const AiPersonality& personality, const AdvancedPlayerSettings& settings,
    const DecisionContext& context, const std::vector<DecisionAction>& actions,
    const FinancialOpportunity&) const {
    return choose_with_acquisition(personality,settings,context,actions,std::nullopt);
}

std::optional<DecisionAction> AiPolicy::choose_with_trade(
    const AiPersonality& personality,const AdvancedPlayerSettings& settings,
    const DecisionContext& context,const std::vector<DecisionAction>& actions,
    const TradeOpportunity&) const {
    return choose(personality,settings,context,actions);
}

std::optional<DecisionAction> choose_ai_action(const GameState& g,const AiPolicy& policy) {
    const auto context=decision_context(g);
    if(!context || g.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    const auto& p=g.player(context->actor);
    if(!p.personality) throw std::logic_error("AI seat has no personality");
    if(policy.considers_trades()) {
        const auto opportunity=trade_opportunity(g);
        if(!opportunity) return std::nullopt;
        const auto actions=trade_actions(*opportunity);
        const auto selected=policy.choose_with_trade(*p.personality,p.advanced,*context,actions,*opportunity);
        if(selected && std::find(actions.begin(),actions.end(),*selected)==actions.end())
            throw std::logic_error("AI policy selected an unavailable trade action");
        return selected;
    }
    const auto finance=financial_opportunity(g);
    auto actions=finance?financial_actions(*finance):decision_actions(g);
    const auto acquisition=acquisition_opportunity(g);
    if(g.auction()&&g.auction()->leader&&acquisition&&acquisition->offered_price) {
        const auto e=evaluate_acquisition(*acquisition,*p.personality,p.advanced);
        const auto minimum=*acquisition->offered_price;
        if(e.acceptable&&e.maximum_price>minimum) {
            // A modest jump after a rival bid reflects the remaining valuation
            // surplus; never spend the whole ceiling just to save bid rounds.
            const auto surplus=e.maximum_price-minimum;
            const auto jump=std::min(surplus/4,std::max<Money>(1,acquisition->list_price/10));
            if(jump>0) {
                const auto amount=minimum+jump;
                try {
                    const auto preview=g.preview_bid(context->actor,amount);
                    if(preview.cash_after>=e.cash_reserve&&preview.development.changes.empty())
                        actions.push_back({DecisionKind::auction_minimum_bid,{},amount});
                } catch(const std::logic_error&) {} catch(const std::overflow_error&) {}
            }
        }
    }
    const auto selected=finance?policy.choose_with_finance(*p.personality,p.advanced,*context,actions,*finance):
        policy.choose_with_acquisition(*p.personality,p.advanced,*context,actions,acquisition);
    if(selected && std::find(actions.begin(),actions.end(),*selected)==actions.end())
        throw std::logic_error("AI policy selected an unavailable action");
    return selected;
}
} // namespace property_game
