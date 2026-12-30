#include "property_game/application.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game::app {
namespace {
using D = DecisionKind;
using P = TurnPhase;

std::uint64_t delay_for(Preferences preferences, bool auction) {
    if (auction) return 1000;
    if (!preferences.animations) return 0;
    switch (preferences.speed) {
    case Speed::very_fast: return 0;
    case Speed::fast: return 100;
    case Speed::normal: return 300;
    case Speed::slow: return 600;
    case Speed::very_slow: return 1200;
    }
    return 300;
}
bool auction_phase(P phase) {
    return phase == P::awaiting_auction || phase == P::awaiting_building_auction;
}

void execute(GameState& game, PlayerId id, const DecisionAction& action,
             AiStepPresentation& details) {
    switch (action.kind) {
    case D::roll_order: details.dice = game.roll_for_order(id).dice; break;
    case D::roll_movement:
        details.movement = game.roll_movement(id);
        details.dice = details.movement->dice;
        break;
    case D::choose_speed_destination:
        details.movement = game.choose_speed_destination(id, action.space.value()); break;
    case D::resolve_space: (void)game.resolve_no_action_landing(id); break;
    case D::draw_card: (void)game.draw_card(id); break;
    case D::resolve_owned: (void)game.resolve_owned_landing(id); break;
    case D::attempt_rent_cheat: (void)game.resolve_owned_landing(id, std::nullopt, true); break;
    case D::challenge_rent_cheat:
        game.challenge_rent_cheat(id, game.pending_rent_challenge()->obligation.id); break;
    case D::decline_purchase: game.decline_landing(id); break;
    case D::purchase: game.purchase_landing(id, game.preview_purchase(id)); break;
    case D::tax_flat: (void)game.resolve_tax_landing(id, TaxChoice::flat); break;
    case D::tax_percentage: (void)game.resolve_tax_landing(id, TaxChoice::percentage); break;
    case D::resolve_tax: (void)game.resolve_tax_landing(id); break;
    case D::card_pay: game.choose_card_action(id, CardChoice::pay); break;
    case D::card_draw_chance: game.choose_card_action(id, CardChoice::draw_chance); break;
    case D::auction_pass: game.pass_auction(id); break;
    case D::auction_minimum_bid:
        game.bid(id, action.amount.value(), game.preview_bid(id, action.amount.value())); break;
    case D::building_pass: game.pass_building(id); break;
    case D::building_minimum_bid:
        game.bid_building(id, action.amount.value(), game.preview_building_bid(id, action.amount.value())); break;
    case D::trade_accept:
        game.accept_trade(id, game.pending_trade()->id, game.preview_trade(game.pending_trade()->preview.terms)); break;
    case D::trade_reject: game.reject_trade(id, game.pending_trade()->id); break;
    case D::debt_pay: game.pay_pending_debt(id); break;
    case D::bankruptcy: game.declare_bankruptcy(id, game.preview_bankruptcy(id)); break;
    case D::debt_liquidate: game.liquidate_all(id, game.preview_liquidate_all(id)); break;
    case D::debt_mortgage: game.mortgage(id, action.space.value()); break;
    case D::debt_sell: game.sell(id, action.space.value(), game.preview_sell(id, action.space.value())); break;
    case D::mortgage_retain_all: {
        std::vector<MortgageDecision> choices;
        for (auto space : game.bankruptcy_context()->inherited_mortgages)
            choices.push_back({space, MortgageTransferChoice::retain});
        game.choose_bankruptcy_mortgages(id, choices);
        break;
    }
    case D::intervention_accept: case D::intervention_cancel:
        game.decide_stalemate(game.pending_stalemate()->id, action.kind == D::intervention_accept); break;
    case D::build: game.build(id, action.space.value(), game.preview_build(id, action.space.value())); break;
    case D::redeem: game.redeem(id, action.space.value()); break;
    case D::funded_build:
        game.mortgage(id, action.funding_space.value());
        game.build(id, action.space.value(), game.preview_build(id, action.space.value()));
        break;
    case D::use_jail_card: game.use_jail_card(id, game.player(id).jail_cards.front()); break;
    case D::pay_jail_fine: details.movement = game.pay_jail_fine(id); break;
    case D::continue_turn: game.continue_turn(id); break;
    case D::trade_propose: case D::trade_counter:
        throw std::logic_error("Interactive trade editor not available in checkpoint 5.1");
    }
}
} // namespace

Snapshot snapshot(const GameState& game) {
    Snapshot view;
    view.turn_player = game.current_player();
    view.completed_moves = game.completed_moves();
    view.finished = game.phase() == P::finished;
    for (const auto& p : game.players())
        view.players.push_back({p.id, p.setup.name, p.location, p.cash, p.active, p.jailed});
    for (const auto& space : game.board().spaces()) {
        if (!space.deed) continue;
        const auto& p = game.property(space.id);
        view.properties.push_back({space.id, p.owner, p.mortgage_principal.has_value(), p.development_costs.size()});
    }
    return view;
}

bool net_worth_hidden(const GameState& game, PlayerId player) noexcept {
    const auto& landing=game.pending_landing();
    return game.phase()==P::awaiting_landing && landing && landing->player==player &&
        game.rules().income_tax_mode==IncomeTaxMode::choice &&
        game.board().by_id(landing->space).kind==SpaceKind::income_tax;
}

std::optional<Money> visible_net_worth(const GameState& game, PlayerId player) {
    if(net_worth_hidden(game,player)) return std::nullopt;
    try { return game.book_net_worth(player); }
    catch(const std::overflow_error&) { return std::nullopt; }
}

Controller::Controller(GameState game, Preferences preferences)
    : game_(std::move(game)), preferences_(preferences) {}

void Controller::replace_game(GameState game) {
    game_ = std::move(game);
    events_.clear();
    delay_ms_ = 0;
}
bool Controller::ready() const noexcept { return events_.empty() && delay_ms_ == 0; }

std::vector<DecisionAction> Controller::human_actions() const {
    if (!ready()) return {};
    const auto context = decision_context(game_);
    if (!context || game_.player(context->actor).setup.controller != ControllerKind::human) return {};
    return decision_actions(game_);
}

bool Controller::submit(const DecisionContext& context, const DecisionAction& action) {
    if (!ready() || decision_context(game_) != context ||
        game_.player(context.actor).setup.controller != ControllerKind::human) return false;
    const auto actions = human_actions();
    if (std::find(actions.begin(), actions.end(), action) == actions.end()) return false;
    const auto before = snapshot(game_);
    auto next = game_; // Compound actions also remain transactional.
    AiStepPresentation details;
    execute(next, context.actor, action, details);
    game_ = std::move(next);
    record(before, context.actor, action.kind, details, auction_phase(context.phase));
    return true;
}

void Controller::record(const Snapshot& before, std::optional<PlayerId> actor,
                        std::optional<DecisionKind> action, const AiStepPresentation& details,
                        bool auction) {
    // Host-only rent challenge timing must never be announced as a cheat.
    if (action == D::attempt_rent_cheat || action == D::challenge_rent_cheat)
        action = D::resolve_owned;
    events_.push_back({actor, action, details.dice, details.movement, before, snapshot(game_)});
    delay_ms_ = delay_for(preferences_, auction);
}

void Controller::update(std::uint64_t elapsed_ms) {
    delay_ms_ -= std::min(delay_ms_, elapsed_ms);
    // Host time advances independently of animation speed and input locks.
    const auto before = snapshot(game_);
    const auto phase = game_.phase();
    game_.advance_clock(elapsed_ms);
    if (phase != game_.phase() || before != snapshot(game_)) {
        record(before, std::nullopt, std::nullopt, {}, false);
        return;
    }
    if (!ready()) return;
    const auto context = decision_context(game_);
    if (!context || game_.player(context->actor).setup.controller == ControllerKind::human) return;
    AiStepPresentation details;
    if (const auto action = step_ai(game_, &details))
        record(before, context->actor, action->kind, details, auction_phase(context->phase));
}

std::optional<Event> Controller::take_event() {
    if (events_.empty()) return std::nullopt;
    auto event = std::move(events_.front());
    events_.pop_front();
    return event;
}

} // namespace property_game::app
