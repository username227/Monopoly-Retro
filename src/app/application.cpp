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
    : game_(std::move(game)), preferences_(preferences), flow_(flow) {
    if(game_.last_debt_settlement()) last_settlement_id_=game_.last_debt_settlement()->obligation.id;
}

void Controller::replace_game(GameState game) {
    game_ = std::move(game);
    events_.clear();go_credit_.reset();
    card_ack_=card_ack_ai_=false;last_settlement_id_.reset();
    if(game_.last_debt_settlement()) last_settlement_id_=game_.last_debt_settlement()->obligation.id;
    end_ack_.reset();close_transaction();paused_=pause_requested_=false;
    skip_delay();
}
bool Controller::persistence_ready() const {
    if(!ready()||transaction_open_||transaction_request_||
       game_.pending_rent_decision()||game_.pending_rent_challenge()) return false;
    const auto phase=game_.phase();
    if(phase==P::awaiting_roll||phase==P::awaiting_start_order||phase==P::finished||
       phase==P::awaiting_turn_end||phase==P::between_turns) return true;
    const auto context=decision_context(game_);
    if(!context||game_.player(context->actor).setup.controller!=ControllerKind::human) return false;
    // All automatic landings (including concealed rent evasion) are deferred.
    if(phase==P::awaiting_landing) {
        const auto actions=decision_actions(game_);
        return std::any_of(actions.begin(),actions.end(),[](const auto& a){
            return a.kind==D::purchase||a.kind==D::decline_purchase||
                a.kind==D::tax_flat||a.kind==D::tax_percentage;
        });
    }
    return true;
}
void Controller::restore_game(GameState game,std::optional<PlayerId> end_ack) {
    if(end_ack&&(game.phase()!=P::awaiting_roll||game.current_player()==end_ack||
       game.player(*end_ack).setup.controller!=ControllerKind::human))
        throw std::logic_error("Invalid saved turn acknowledgement");
    replace_game(std::move(game));end_ack_=end_ack;
}
void Controller::skip_delay() noexcept {
    delay_ms_=0;
    dice_remaining_ms_=0;
    travel_.reset();
}
Preferences Controller::effective_preferences() const noexcept {
    auto effective=preferences_;
    if(fast_mode_) {
        effective.speed=Speed::very_fast;
        effective.animations=effective.sound=effective.dice_animation=effective.financial_animation=false;
        effective.auction_delay_ms=effective.ai_delay_ms=0;
    }
    return effective;
}
void Controller::set_fast_mode(bool enabled) noexcept {
    fast_mode_=enabled;
    if(enabled) {
        skip_delay();
        if(card_ack_ai_) card_ack_=false;
    }
}
void Controller::set_preferences(Preferences preferences) noexcept {
    preferences_=preferences;
    if(travel_&&(!preferences.animations||movement_step_ms(preferences.speed)==0)) {
        const auto left=travel_->step_ms*(travel_->frames.size()-1)-travel_->elapsed_ms;
        delay_ms_-=std::min(delay_ms_,left);travel_.reset();
    }
    if(!preferences.dice_animation) {
        delay_ms_-=std::min(delay_ms_,dice_remaining_ms_);dice_remaining_ms_=0;
    }
}
std::optional<GoCredit> go_credit(const Event& event) noexcept {
    if(!event.path||event.path->kind!=TravelKind::forward) return std::nullopt;
    Money salary=0,bonus=0;
    if(event.movement) {salary=event.movement->salary_paid;bonus=event.movement->go_bonus.paid;}
    else if(event.card) {salary=event.card->bank_paid;bonus=event.card->go_bonus.paid;}
    if(salary==0&&bonus==0) return std::nullopt;
    return GoCredit{event.path->player,salary+bonus,salary,bonus};
}
std::optional<GoCredit> Controller::pending_go_credit() const noexcept {
    if(!go_credit_) return std::nullopt;
    if(card_ack_||dice_remaining_ms_||(travel_&&travel_->elapsed_ms/travel_->step_ms<go_frame_))
        return go_credit_;
    return std::nullopt;
}
std::optional<TokenPosition> Controller::displayed_token() const noexcept {
    if(!travel_) return std::nullopt;
    const auto index=travel_->elapsed_ms/travel_->step_ms;
    if(index>=travel_->frames.size()-1) return std::nullopt;
    return travel_->frames[static_cast<std::size_t>(index)];
}
void Controller::substitute_controller(PlayerId id,ControllerKind kind,AiDifficulty difficulty) {
    if(!ready() || end_ack_ || transaction_open_ || transaction_request_)
        throw std::logic_error("Wait for the current action to finish");
    game_.substitute_controller(id,kind,difficulty);
}
bool Controller::can_edit_rules() const noexcept {
    return ready() && !end_ack_ && !transaction_open_ && !transaction_request_ &&
        game_.phase()==P::awaiting_roll && game_.current_player().has_value();
}
RuleChangePreview Controller::preview_rule_changes(const SetupRules& desired) const {
    if(!can_edit_rules()) throw std::logic_error("Wait for a safe pre-roll boundary");
    return game_.preview_rule_changes(desired);
}
void Controller::apply_rule_changes(const SetupRules& desired,const RuleChangePreview& confirmed) {
    if(!can_edit_rules()) throw std::logic_error("Wait for a safe pre-roll boundary");
    game_.apply_rule_changes(desired,confirmed);
    if(game_.phase()==P::finished) paused_=pause_requested_=false;
}
void Controller::apply_advanced(const AdvancedEdit& edit) {
    if(!can_edit_rules()) throw std::logic_error("Wait for a safe pre-roll boundary");
    if(!game_.advanced_controls_enabled()) throw std::logic_error("Advanced Game Controls were not authorized at setup");
    switch(edit.action) {
    case AdvancedAction::cash: game_.advanced_set_cash(edit.player,edit.cash);break;
    case AdvancedAction::relocate: game_.advanced_relocate(edit.player,edit.space);break;
    case AdvancedAction::next_throw: game_.advanced_set_next_throw(edit.player,edit.roll);break;
    case AdvancedAction::luck: game_.advanced_set_luck(edit.player,edit.luck);break;
    case AdvancedAction::difficulty: game_.advanced_set_ai_difficulty(edit.player,edit.difficulty);break;
    case AdvancedAction::controller: game_.advanced_set_controller(edit.player,edit.controller,edit.personality);break;
    case AdvancedAction::settings: game_.advanced_set_player_settings(edit.player,edit.settings);break;
    case AdvancedAction::eliminate: game_.advanced_eliminate(edit.player,edit.confirmed);break;
    case AdvancedAction::first_stalemate: game_.advanced_request_first_stalemate();break;
    }
    // Do not leave a completed game blocked behind a host pause.
    if(game_.phase()==P::finished) paused_=pause_requested_=false;
}
void Controller::resign(PlayerId player,bool confirmed) {
    if(!can_edit_rules() || game_.current_player()!=player ||
        game_.player(player).setup.controller!=ControllerKind::human)
        throw std::logic_error("Only the current human player can resign before rolling");
    game_.resign(player,confirmed);
    if(game_.phase()==P::finished) paused_=pause_requested_=false;
}
void Controller::continue_solo() {
    if(!ready()||end_ack_||transaction_open_||transaction_request_) throw std::logic_error("Wait for the current action to finish");
    game_.continue_solo();paused_=pause_requested_=false;
}
void Controller::end_solo() {
    if(!ready()||end_ack_||transaction_open_||transaction_request_) throw std::logic_error("Wait for the current action to finish");
    game_.end_solo();paused_=pause_requested_=false;
}
bool Controller::ready() const noexcept { return !card_ack_ && events_.empty() && delay_ms_ == 0; }
bool Controller::acknowledge_card() noexcept {
    if(!card_ack_ || !events_.empty()) return false;
    card_ack_=card_ack_ai_=false;return true;
}
std::optional<DiceRoll> Controller::animated_dice() const noexcept {
    if(!dice_remaining_ms_) return std::nullopt;
    const auto frame=(dice_duration_ms-dice_remaining_ms_)/70U;
    const auto sides=game_.rules().dice_sides;
    return DiceRoll{static_cast<std::uint32_t>((frame*5U+1U)%sides+1U),
        static_cast<std::uint32_t>((frame*3U+frame/2U+4U)%sides+1U)};
}

std::vector<DecisionAction> Controller::human_actions() const {
    if (!ready() || paused_ || transaction_open_ || end_ack_) return {};
    const auto context = decision_context(game_);
    if (!context || game_.player(context->actor).setup.controller != ControllerKind::human) return {};
    if(flow_==TurnFlow::interactive) {
        if(context->phase==P::awaiting_rent_challenge) return {}; // never reveal an AI attempt
        if(game_.can_attempt_rent_cheat(context->actor)&&!game_.pending_rent_decision()) return {};
    }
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
    record(before, context.phase==P::awaiting_rent_challenge?before.turn_player:std::optional<PlayerId>{context.actor}, action.kind, details, auction_phase(context.phase),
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
    if (action == D::challenge_rent_cheat)
        action = D::resolve_owned;
    const auto card=action==D::draw_card||action==D::card_draw_chance?game_.last_card_draw():std::nullopt;
    std::optional<TravelPath> path;
    const auto count=game_.board().spaces().size();
    if(actor) {
        const auto old=std::find_if(before.players.begin(),before.players.end(),[&](const auto& p){return p.id==*actor;});
        const auto& player=game_.player(*actor);
        if(old!=before.players.end()) {
            if(details.movement&&details.movement->forward_distance&&*details.movement->forward_distance>0) {
                const auto& move=*details.movement;
                path=TravelPath{*actor,move.from,player.location,TravelKind::forward,*move.forward_distance,player.jailed};
            } else if(card&&card->card) {
                const auto& definition=*card->card;
                const auto from=game_.board().position_of(old->location);
                auto destination=game_.board().position_of(player.location);
                if(definition.action==CardAction::forward || definition.action==CardAction::next_railroad ||
                   definition.action==CardAction::next_utility) {
                    if(definition.target) destination=game_.board().position_of(*definition.target);
                    auto steps=(destination+count-from)%count;
                    if(!steps) steps=count;
                    path=TravelPath{*actor,old->location,player.location,TravelKind::forward,steps,player.jailed};
                } else if(definition.action==CardAction::backward) {
                    path=TravelPath{*actor,old->location,player.location,TravelKind::backward,
                        static_cast<std::size_t>(definition.amount),player.jailed};
                } else if(definition.action==CardAction::jail) {
                    path=TravelPath{*actor,old->location,player.location,TravelKind::direct,0,true};
                }
            }
            if(!path&&(old->location!=player.location||old->jailed!=player.jailed))
                path=TravelPath{*actor,old->location,player.location,TravelKind::direct,0,player.jailed};
        }
    }
    std::optional<RentPayment> payment;
    std::optional<DebtSettlement> tax_payment;
    if(const auto& settlement=game_.last_debt_settlement();settlement&&last_settlement_id_!=settlement->obligation.id) {
        last_settlement_id_=settlement->obligation.id;
        const auto& obligation=settlement->obligation;
        if(obligation.cause==PaymentCause::rent&&obligation.recipient&&settlement->paid>0)
            payment=RentPayment{obligation.payer,*obligation.recipient,settlement->paid};
        if(obligation.cause==PaymentCause::income_tax||obligation.cause==PaymentCause::luxury_tax)
            tax_payment=*settlement;
    }
    events_.push_back({actor,action,details.dice,details.movement,before,snapshot(game_),
        card,details.trade_reason,bid_amount,path,payment,tax_payment});
    go_credit_=go_credit(events_.back());
    go_frame_=go_credit_&&path?count-game_.board().position_of(path->from):0;
    card_ack_ai_=card&&card->card&&actor&&game_.player(*actor).setup.controller!=ControllerKind::human;
    card_ack_=flow_==TurnFlow::interactive&&card&&card->card&&!(fast_mode_&&card_ack_ai_);
    const auto effective=effective_preferences();
    delay_ms_=delay_for(effective,auction);
    if(flow_==TurnFlow::interactive&&!auction&&actor) {
        // Routine payments are immediate; AI deliberation has its own delay.
        const bool routine=action==D::resolve_owned||action==D::attempt_rent_cheat||action==D::resolve_tax||action==D::tax_flat||
            action==D::tax_percentage||action==D::debt_pay||action==D::continue_turn;
        if(routine) delay_ms_=0;
        else if(game_.player(*actor).setup.controller!=ControllerKind::human) delay_ms_=effective.ai_delay_ms;
        else delay_ms_=effective.animations&&effective.speed!=Speed::very_fast?300:0;
    }
    dice_remaining_ms_=details.dice&&effective.dice_animation?dice_duration_ms:0;
    delay_ms_+=dice_remaining_ms_;
    travel_.reset();
    const auto step=effective.animations?movement_step_ms(effective.speed):0;
    if(!auction&&step&&path) {
        const auto old=std::find_if(before.players.begin(),before.players.end(),[&](const auto& p){return p.id==path->player;});
        if(old!=before.players.end()) {
            Travel travel;
            travel.step_ms=step;
            travel.frames.push_back({path->player,path->from,old->jailed});
            const auto start=game_.board().position_of(path->from);
            for(std::size_t i=1;i<=path->steps;++i) {
                const auto position=path->kind==TravelKind::backward?(start+count-i%count)%count:(start+i)%count;
                const auto& cell=game_.board().at_position(position);
                travel.frames.push_back({path->player,cell.id,false,
                    i==path->steps&&path->jailed&&cell.kind==SpaceKind::go_to_jail});
            }
            if(travel.frames.back().location!=path->destination||travel.frames.back().jailed!=path->jailed)
                travel.frames.push_back({path->player,path->destination,path->jailed});
            if(travel.frames.size()>1) {
                delay_ms_+=step*(travel.frames.size()-1);
                travel_=std::move(travel);
            }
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
void Controller::pause_after_error() noexcept {
    paused_=pause_requested_=true;
    skip_delay();
    close_transaction();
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
    if(card_ack_) return acknowledge_card();
    if(paused_||transaction_open_) return false;
    if(!ready()) {
        if(!auction_phase(game_.phase())) skip_delay();
        return false;
    }
    if(end_ack_) {end_ack_.reset();settle_host_requests();return true;}
    const auto context=decision_context(game_);
    if(!context) return false;
    // A challenge is a blind, consumed Space press, never an offered action.
    if(context->phase==P::awaiting_rent_challenge&&game_.can_challenge_rent_cheat(context->actor))
        return execute_human(*context,{D::challenge_rent_cheat});
    const auto actions=human_actions();
    const auto it=std::find_if(actions.begin(),actions.end(),[](const auto& a) {
        return a.kind==D::roll_order||a.kind==D::roll_movement||a.kind==D::continue_turn||
            a.kind==D::resolve_owned;
    });
    return it!=actions.end()&&submit(*context,*it);
}

void Controller::update(std::uint64_t elapsed_ms,bool hold_pre_roll) {
    settle_host_requests();
    if(paused_||transaction_open_||card_ack_) return;
    const auto dice_elapsed=std::min(dice_remaining_ms_,elapsed_ms);
    dice_remaining_ms_-=dice_elapsed;
    delay_ms_ -= std::min(delay_ms_, elapsed_ms);
    if(travel_) {
        const auto duration=travel_->step_ms*(travel_->frames.size()-1);
        travel_->elapsed_ms+=std::min(elapsed_ms-dice_elapsed,duration-travel_->elapsed_ms);
        if(travel_->elapsed_ms==duration) travel_.reset();
    }
    // Host time advances independently of animation speed and input locks.
    const auto before = snapshot(game_);
    const auto phase = game_.phase();
    const auto rent_decision=game_.pending_rent_decision().has_value();
    game_.advance_clock(elapsed_ms);
    if (phase != game_.phase() || before != snapshot(game_)) {
        if(rent_decision) record(before,before.turn_player,D::resolve_owned,{},false);
        else record(before, std::nullopt, std::nullopt, {}, false);
        return;
    }
    if (!ready()) return;
    settle_host_requests();
    if(paused_||transaction_open_||end_ack_|| (hold_pre_roll&&game_.phase()==P::awaiting_roll)) return;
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
        if(cheat&&!game_.pending_rent_decision()) {
            game_.begin_rent_decision(context->actor);
            if(before!=snapshot(game_)) record(before,context->actor,D::resolve_owned,{},false);
            return;
        }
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
    std::optional<TradePreview> trade;
    if(const auto& pending=game_.pending_trade();pending&&
       game_.player(pending->preview.terms.proposer).setup.controller!=ControllerKind::human&&
       game_.player(pending->preview.terms.recipient).setup.controller!=ControllerKind::human)
        trade=pending->preview;
    AiStepPresentation details;
    if (const auto action = step_ai(game_, &details)) {
        record(before, context->actor, action->kind, details, auction_phase(context->phase),
            auction_phase(context->phase)?action->amount:std::nullopt);
        if(action->kind==D::trade_accept) events_.back().ai_trade_completed=std::move(trade);
    }
}

std::optional<Event> Controller::take_event() {
    if (events_.empty()) return std::nullopt;
    auto event = std::move(events_.front());
    events_.pop_front();
    return event;
}

} // namespace property_game::app
