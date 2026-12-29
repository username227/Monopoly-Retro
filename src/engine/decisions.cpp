#include "property_game/decisions.hpp"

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
    const auto id=ctx->actor;
    std::vector<DecisionAction> result;
    const auto add=[&](D kind){result.push_back({kind});};
    switch(ctx->phase) {
    case P::awaiting_start_order: add(D::roll_order); break;
    case P::awaiting_roll: add(D::roll_movement); break;
    case P::awaiting_speed_choice:
        for(const auto s:g.speed_destinations()) result.push_back({D::choose_speed_destination,s});
        break;
    case P::awaiting_landing: {
        const auto& space=g.board().by_id(g.pending_landing()->space);
        if(space.deed) {
            if(g.property(space.id).owner) add(D::resolve_owned);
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
    case P::awaiting_card_choice: add(D::card_pay); add(D::card_draw_chance); break;
    case P::awaiting_auction: {
        add(D::auction_pass);
        const auto minimum=g.minimum_bid();
        if(minimum && available([&]{(void)g.preview_bid(id,*minimum);}))
            result.push_back({D::auction_minimum_bid,{},minimum});
        break;
    }
    case P::awaiting_building_auction: {
        add(D::building_pass);
        const auto minimum=g.minimum_building_bid();
        if(minimum && available([&]{(void)g.preview_building_bid(id,*minimum);}))
            result.push_back({D::building_minimum_bid,{},minimum});
        break;
    }
    case P::awaiting_trade:
        add(D::trade_reject);
        if(available([&]{(void)g.preview_trade(g.pending_trade()->preview.terms);})) add(D::trade_accept);
        break;
    case P::awaiting_debt: case P::awaiting_jail_fine:
        if(g.player(id).cash>=g.pending_debt()->amount) add(D::debt_pay);
        if(available([&]{if(g.preview_liquidate_all(id).changes.empty()) throw std::logic_error("No development");})) add(D::debt_liquidate);
        for(const auto& space:g.board().spaces()) {
            if(!space.deed || g.property(space.id).owner!=id || g.property(space.id).mortgage_principal) continue;
            if(available([&]{auto copy=g;copy.mortgage(id,space.id);}))
                result.push_back({D::debt_mortgage,space.id});
        }
        if(available([&]{(void)g.preview_bankruptcy(id);})) add(D::bankruptcy);
        break;
    case P::awaiting_bankruptcy_mortgages: add(D::mortgage_retain_all); break;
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

std::optional<DecisionAction> choose_ai_action(const GameState& g,const AiPolicy& policy) {
    const auto context=decision_context(g);
    if(!context || g.player(context->actor).setup.controller==ControllerKind::human) return std::nullopt;
    const auto& p=g.player(context->actor);
    if(!p.personality) throw std::logic_error("AI seat has no personality");
    const auto actions=decision_actions(g);
    const auto selected=policy.choose_with_acquisition(*p.personality,p.advanced,*context,actions,acquisition_opportunity(g));
    if(selected && std::find(actions.begin(),actions.end(),*selected)==actions.end())
        throw std::logic_error("AI policy selected an unavailable action");
    return selected;
}
} // namespace property_game
