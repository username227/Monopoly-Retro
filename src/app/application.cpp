#include "property_game/application.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game::app {
namespace {
using D = DecisionKind;
using P = TurnPhase;

std::uint64_t delay_for(Preferences preferences, bool auction) {
    if (auction) return preferences.auction_delay_ms;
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
        throw std::logic_error("Trade proposals require an explicit confirmed preview");
    }
}
} // namespace

std::uint64_t movement_step_ms(Speed speed) noexcept {
    switch(speed) {
    case Speed::very_fast: return 0;
    case Speed::fast: return 80;
    case Speed::normal: return 200;
    case Speed::slow: return 350;
    case Speed::very_slow: return 500;
    }
    return 200;
}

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

Controller::Controller(GameState game, Preferences preferences, TurnFlow flow)
    : game_(std::move(game)), preferences_(preferences), flow_(flow) {}

void Controller::replace_game(GameState game) {
    game_ = std::move(game);
    events_.clear();
    end_ack_.reset();close_transaction();paused_=pause_requested_=false;
    skip_delay();
}
void Controller::skip_delay() noexcept {
    delay_ms_=0;
    travel_.reset();
}
void Controller::set_preferences(Preferences preferences) noexcept {
    preferences_=preferences;
    if(travel_&&(!preferences.animations||movement_step_ms(preferences.speed)==0)) skip_delay();
}
std::optional<TokenPosition> Controller::displayed_token() const noexcept {
    if(!travel_) return std::nullopt;
    const auto index=travel_->elapsed_ms/travel_->step_ms;
    if(index>=travel_->frames.size()-1) return std::nullopt;
    return travel_->frames[static_cast<std::size_t>(index)];
}
bool Controller::ready() const noexcept { return events_.empty() && delay_ms_ == 0; }

std::vector<DecisionAction> Controller::human_actions() const {
    if (!ready() || paused_ || transaction_open_ || end_ack_) return {};
    const auto context = decision_context(game_);
    if (!context || game_.player(context->actor).setup.controller != ControllerKind::human) return {};
    return decision_actions(game_);
}

bool Controller::submit(const DecisionContext& context, const DecisionAction& action) {
    if (!ready() || decision_context(game_) != context ||
        game_.player(context.actor).setup.controller != ControllerKind::human) return false;
    const auto actions = human_actions();
    if (std::find(actions.begin(), actions.end(), action) == actions.end()) return false;
    // Human bankruptcy always requires the explicit, matching preview.
    if(action.kind==D::bankruptcy) return false;
    return execute_human(context,action);
}
bool Controller::submit_bid(const DecisionContext& context,Money amount) {
    if(!ready()||paused_||transaction_open_||end_ack_||decision_context(game_)!=context||
        game_.player(context.actor).setup.controller!=ControllerKind::human) return false;
    if(!auction_phase(context.phase)) return false;
    const auto kind=context.phase==P::awaiting_auction?D::auction_minimum_bid:D::building_minimum_bid;
    try {return execute_human(context,{kind,{},amount});}
    catch(const std::logic_error&) {return false;} catch(const std::overflow_error&) {return false;}
}
bool Controller::confirm_bankruptcy(const DecisionContext& context,const BankruptcyPreview& preview) {
    if(!ready()||paused_||transaction_open_||end_ack_||decision_context(game_)!=context||
        game_.player(context.actor).setup.controller!=ControllerKind::human||
        (context.phase!=P::awaiting_debt&&context.phase!=P::awaiting_jail_fine)) return false;
    const auto before=snapshot(game_);auto next=game_;
    try {next.declare_bankruptcy(context.actor,preview);}
    catch(const std::logic_error&) {return false;} catch(const std::overflow_error&) {return false;}
    game_=std::move(next);record(before,context.actor,D::bankruptcy,{},false);return true;
}

bool Controller::execute_human(const DecisionContext& context,const DecisionAction& action) {
    const auto before = snapshot(game_);
    auto next = game_; // Compound actions also remain transactional.
    AiStepPresentation details;
    execute(next, context.actor, action, details);
    game_ = std::move(next);
    record(before, context.actor, action.kind, details, auction_phase(context.phase),
        auction_phase(context.phase)?action.amount:std::nullopt);
    return true;
}

void Controller::record(const Snapshot& before, std::optional<PlayerId> actor,
                        std::optional<DecisionKind> action, const AiStepPresentation& details,
                        bool auction,std::optional<Money> bid_amount) {
    if(flow_==TurnFlow::interactive && game_.completed_moves()!=before.completed_moves &&
       game_.phase()==P::awaiting_roll && before.turn_player && game_.current_player()!=before.turn_player &&
       game_.player(*before.turn_player).setup.controller==ControllerKind::human)
        end_ack_=*before.turn_player;
    // Host-only rent challenge timing must never be announced as a cheat.
    if (action == D::attempt_rent_cheat || action == D::challenge_rent_cheat)
        action = D::resolve_owned;
    events_.push_back({actor, action, details.dice, details.movement, before, snapshot(game_),
        action==D::draw_card||action==D::card_draw_chance?game_.last_card_draw():std::nullopt,details.trade_reason,bid_amount});
    delay_ms_ = delay_for(preferences_, auction);
    travel_.reset();
    const auto step=preferences_.animations?movement_step_ms(preferences_.speed):0;
    if(!auction&&step&&details.movement&&details.movement->forward_distance&&*details.movement->forward_distance>0) {
        const auto& move=*details.movement;
        const auto old=std::find_if(before.players.begin(),before.players.end(),
            [&](const auto& p){return p.id==move.player;});
        if(old!=before.players.end()) {
            Travel travel;
            travel.step_ms=step;
            travel.frames.push_back({move.player,move.from,old->jailed});
            const auto start=game_.board().position_of(move.from);
            const auto count=game_.board().spaces().size();
            for(std::size_t i=1;i<=*move.forward_distance;++i)
                travel.frames.push_back({move.player,game_.board().at_position((start+i)%count).id,false});
            const auto& player=game_.player(move.player);
            if(travel.frames.back().location!=player.location||player.jailed)
                travel.frames.push_back({move.player,player.location,player.jailed});
            delay_ms_+=step*(travel.frames.size()-1);
            travel_=std::move(travel);
        }
    }
}

bool Controller::safe_boundary() const noexcept {
    return ready() && (transaction_boundary(game_.phase()) || auction_phase(game_.phase()) ||
        game_.phase()==P::awaiting_debt || game_.phase()==P::awaiting_jail_fine || game_.phase()==P::awaiting_start_order ||
        game_.phase()==P::finished);
}
void Controller::request_pause(bool value) {
    pause_requested_=value;
    if(!value) paused_=false;
    settle_host_requests();
}
void Controller::request_transaction(TransactionKind kind) {
    if(transaction_open_||game_.phase()==P::finished) return;
    transaction_request_=kind;
    settle_host_requests();
}
void Controller::close_transaction() noexcept {
    transaction_open_.reset();transaction_request_.reset();
}
std::vector<PlayerId> Controller::transaction_actors(TransactionKind kind) const {
    std::vector<PlayerId> result;
    const auto phase=game_.phase();
    const auto financier=game_.financing_player();
    const bool purchase=phase==P::awaiting_landing;
    const bool debt=phase==P::awaiting_debt||phase==P::awaiting_jail_fine;
    const bool auction=phase==P::awaiting_auction;
    const bool funding=(purchase||debt||auction)&&financier.has_value();
    if((!transaction_boundary(phase)&&!funding)||end_ack_) return result;
    for(const auto& p:game_.players()) {
        if(p.setup.controller!=ControllerKind::human || !p.active) continue;
        const bool eligible=funding?
            (p.id==financier && (!purchase||kind==TransactionKind::mortgage) &&
             (kind!=TransactionKind::trade||std::any_of(game_.players().begin(),game_.players().end(),
                 [&](const auto& peer){return game_.trade_window(p.id,peer.id);}))) :
            kind==TransactionKind::construction?game_.construction_window(p.id):
            kind==TransactionKind::mortgage?game_.mortgage_window(p.id):
            std::any_of(game_.players().begin(),game_.players().end(),
                [&](const auto& peer){return game_.trade_window(p.id,peer.id);});
        if(eligible) result.push_back(p.id);
    }
    return result;
}
void Controller::settle_host_requests() {
    if(safe_boundary() && pause_requested_) paused_=true;
    if(ready() && transaction_request_ && !transaction_open_ &&
        !transaction_actors(*transaction_request_).empty()) transaction_open_=transaction_request_;
    if(game_.phase()==P::finished) close_transaction();
}
std::optional<std::string> Controller::transaction_error(PlayerId actor,const DecisionAction& action) const {
    if(!transaction_open_ || !ready() || !action.space) return "Transaction unavailable";
    const auto actors=transaction_actors(*transaction_open_);
    if(std::find(actors.begin(),actors.end(),actor)==actors.end()) return "Player cannot transact now";
    const bool construction=*transaction_open_==TransactionKind::construction;
    const bool mortgage=*transaction_open_==TransactionKind::mortgage;
    const bool funding=!transaction_boundary(game_.phase());
    if(!(construction&&((!funding&&action.kind==D::build)||action.kind==D::debt_sell)) &&
       !(mortgage&&(action.kind==D::debt_mortgage||(action.kind==D::redeem&&!funding))))
        return "Operation unavailable in this window";
    try {
        if(game_.property(*action.space).owner!=actor) return "Not an owned property";
        auto next=game_;AiStepPresentation details;
        execute(next,actor,action,details);
        return std::nullopt;
    } catch(const std::logic_error& e) {return e.what();}
      catch(const std::overflow_error& e) {return e.what();}
}
std::vector<DecisionAction> Controller::transaction_actions(PlayerId actor) const {
    std::vector<DecisionAction> result;
    if(!transaction_open_ || *transaction_open_==TransactionKind::trade || !ready()) return result;
    for(const auto& space:game_.board().spaces()) {
        if(!space.deed || game_.property(space.id).owner!=actor) continue;
        const auto add=[&](D kind) {
            DecisionAction action{kind,space.id};
            if(!transaction_error(actor,action)) result.push_back(action);
        };
        if(*transaction_open_==TransactionKind::construction) {add(D::build);add(D::debt_sell);}
        else {add(D::debt_mortgage);add(D::redeem);}
    }
    return result;
}
bool Controller::submit_transaction(PlayerId actor,const DecisionAction& action) {
    if(transaction_error(actor,action)) return false;
    const auto before=snapshot(game_);
    auto next=game_;AiStepPresentation details;execute(next,actor,action,details);
    game_=std::move(next);record(before,actor,action.kind,details,false);
    // A modal confirmation is immediate; keep the event, not a presentation delay.
    skip_delay();
    if(game_.pending_debt()&&game_.player(game_.pending_debt()->payer).cash>=game_.pending_debt()->amount)
        close_transaction();
    return true;
}
bool Controller::submit_trade(const TradeTerms& terms,const TradePreview& confirmed) {
    if(transaction_open_!=TransactionKind::trade || !ready()) return false;
    const auto actors=transaction_actors(TransactionKind::trade);
    if(std::find(actors.begin(),actors.end(),terms.proposer)==actors.end() ||
        !game_.trade_window(terms.proposer,terms.recipient)) return false;
    const auto before=snapshot(game_);auto next=game_;
    try {next.propose_trade(terms,confirmed);}
    catch(const std::logic_error&) {return false;} catch(const std::overflow_error&) {return false;}
    game_=std::move(next);close_transaction();record(before,terms.proposer,D::trade_propose,{},false);
    return true;
}
bool Controller::submit_counter(std::uint64_t offer_id,const TradeTerms& terms,const TradePreview& confirmed) {
    if(!ready()||paused_||transaction_open_||!game_.pending_trade()||
       game_.pending_trade()->id!=offer_id||game_.pending_trade()->preview.terms.recipient!=terms.proposer||
       game_.player(terms.proposer).setup.controller!=ControllerKind::human) return false;
    const auto before=snapshot(game_);auto next=game_;
    try {next.counter_trade(terms.proposer,offer_id,terms,confirmed);}
    catch(const std::logic_error&) {return false;} catch(const std::overflow_error&) {return false;}
    game_=std::move(next);record(before,terms.proposer,D::trade_counter,{},false);return true;
}
bool Controller::respond_trade(PlayerId actor,std::uint64_t offer_id,bool accept) {
    if(!ready()||paused_||transaction_open_||!game_.pending_trade()||
       game_.pending_trade()->id!=offer_id||game_.pending_trade()->preview.terms.recipient!=actor||
       game_.player(actor).setup.controller!=ControllerKind::human) return false;
    const auto before=snapshot(game_);auto next=game_;
    try {
        if(accept) next.accept_trade(actor,offer_id,game_.pending_trade()->preview);
        else next.reject_trade(actor,offer_id);
    } catch(const std::logic_error&) {return false;} catch(const std::overflow_error&) {return false;}
    game_=std::move(next);record(before,actor,accept?D::trade_accept:D::trade_reject,{},false);return true;
}
bool Controller::advance() {
    if(paused_||transaction_open_) return false;
    if(!ready()) {
        if(!auction_phase(game_.phase())) skip_delay();
        return false;
    }
    if(end_ack_) {end_ack_.reset();settle_host_requests();return true;}
    const auto context=decision_context(game_);
    if(!context) return false;
    const auto actions=human_actions();
    const auto it=std::find_if(actions.begin(),actions.end(),[](const auto& a) {
        return a.kind==D::roll_order||a.kind==D::roll_movement||a.kind==D::continue_turn||
            a.kind==D::resolve_owned;
    });
    return it!=actions.end()&&submit(*context,*it);
}

void Controller::update(std::uint64_t elapsed_ms) {
    settle_host_requests();
    if(paused_||transaction_open_) return;
    delay_ms_ -= std::min(delay_ms_, elapsed_ms);
    if(travel_) {
        const auto duration=travel_->step_ms*(travel_->frames.size()-1);
        travel_->elapsed_ms+=std::min(elapsed_ms,duration-travel_->elapsed_ms);
        if(travel_->elapsed_ms==duration) travel_.reset();
    }
    // Host time advances independently of animation speed and input locks.
    const auto before = snapshot(game_);
    const auto phase = game_.phase();
    game_.advance_clock(elapsed_ms);
    if (phase != game_.phase() || before != snapshot(game_)) {
        record(before, std::nullopt, std::nullopt, {}, false);
        return;
    }
    if (!ready()) return;
    settle_host_requests();
    if(paused_||transaction_open_||end_ack_) return;
    const auto context = decision_context(game_);
    if (!context) return;
    if(game_.player(context->actor).setup.controller==ControllerKind::human) {
        if(flow_!=TurnFlow::interactive) return;
        // Only mandatory actions. Never auto-answer purchase, historical tax,
        // card choice, bidding, trade, destination, jail options or cheating.
        const auto decision_phase=context->phase;
        if(decision_phase!=P::awaiting_landing && decision_phase!=P::between_turns &&
           decision_phase!=P::awaiting_debt && decision_phase!=P::awaiting_jail_fine) return;
        const auto actions=decision_actions(game_);
        const bool cheat=std::any_of(actions.begin(),actions.end(),[](const auto& a){return a.kind==D::attempt_rent_cheat;});
        const auto found=std::find_if(actions.begin(),actions.end(),[&](const auto& a) {
            return a.kind==D::resolve_space||a.kind==D::draw_card||a.kind==D::resolve_tax||
                (a.kind==D::resolve_owned&&!cheat)||a.kind==D::debt_pay||
                (a.kind==D::continue_turn&&decision_phase==P::between_turns);
        });
        if(found!=actions.end()) {
            (void)execute_human(*context,*found);
            if(decision_phase==P::between_turns) skip_delay(); // no additional user press or visual delay
        }
        return;
    }
    AiStepPresentation details;
    if (const auto action = step_ai(game_, &details))
        record(before, context->actor, action->kind, details, auction_phase(context->phase),
            auction_phase(context->phase)?action->amount:std::nullopt);
}

std::optional<Event> Controller::take_event() {
    if (events_.empty()) return std::nullopt;
    auto event = std::move(events_.front());
    events_.pop_front();
    return event;
}

} // namespace property_game::app
