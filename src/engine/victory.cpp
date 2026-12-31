#include "property_game/game_state.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game {

void GameState::capture_competitive_result(bool exact) {
    if(competitive_result_ || victory_.kind==VictoryKind::none) return;
    CompetitiveResult result;
    result.outcome=victory_;result.completed_moves=completed_moves_;
    result.elapsed_ms=timer_.elapsed_ms;result.audit_entries=audit_history_.size();result.exact=exact;
    for(const auto& p:players_) result.seats.push_back({p.id,p.setup.name,p.setup.human_profile_id,
        p.setup.controller,p.controller_type_changed,p.active,p.cash,book_net_worth(p.id),player_statistics(p.id),p.setup.personality_id,p.personality,p.custom_ai,p.activity});
    result.squares=square_stats_;
    competitive_result_=std::move(result);
}

bool GameState::can_continue_solo() const noexcept {
    return rules_.victory_mode==VictoryMode::last_survivor && victory_.kind==VictoryKind::winner &&
        victory_.reason==VictoryReason::last_survivor && victory_.winner &&
        std::count_if(players_.begin(),players_.end(),[](const auto& p){return p.active;})==1 &&
        (phase_==TurnPhase::finished || phase_==TurnPhase::awaiting_roll);
}
bool GameState::solo_playing() const noexcept {
    return competitive_result_ && competitive_result_->outcome.kind==VictoryKind::winner &&
        competitive_result_->outcome.reason==VictoryReason::last_survivor &&
        rules_.continue_with_sole_survivor && phase_!=TurnPhase::finished;
}
void GameState::continue_solo() {
    if(!can_continue_solo()) throw std::logic_error("Solo play requires a settled last-survivor victory");
    if(solo_playing()) return;
    auto next=*this;
    next.capture_competitive_result();
    next.rules_.continue_with_sole_survivor=true;
    next.current_player_=next.victory_.winner;
    next.consecutive_doubles_=0;next.phase_=TurnPhase::awaiting_roll;
    *this=std::move(next);
}
void GameState::end_solo() {
    if(!solo_playing() || phase_!=TurnPhase::awaiting_roll)
        throw std::logic_error("End solo play at a safe pre-roll boundary");
    auto next=*this;
    next.rules_.continue_with_sole_survivor=false;
    next.current_player_.reset();next.consecutive_doubles_=0;next.phase_=TurnPhase::finished;
    *this=std::move(next);
}

bool GameState::check_alternative_victory() {
    // Only called at fully settled action boundaries, never during a payment,
    // bidding process, chained card, inheritance, trade, or intervention.
    const bool first = rules_.victory_mode == VictoryMode::first_bankruptcy &&
        std::any_of(players_.begin(),players_.end(),[](const auto& p){return !p.active;});
    const bool expired = rules_.victory_mode == VictoryMode::timed &&
        timer_.elapsed_ms >= rules_.time_limit_ms;
    if (!first && !expired) return false;
    const auto ranking = wealth_ranking();
    VictoryState result{};
    result.reason=first ? VictoryReason::first_bankruptcy : VictoryReason::time_limit;
    for (const auto& entry : ranking) {
        if (entry.rank != 1U) break;
        result.shared_winners.push_back(entry.player);
    }
    if (result.shared_winners.empty()) result.kind=VictoryKind::draw;
    else if (result.shared_winners.size()==1U) {
        result.kind=VictoryKind::winner;
        result.winner=result.shared_winners.front();
        result.shared_winners.clear();
    } else result.kind=VictoryKind::shared;
    victory_=std::move(result);
    capture_competitive_result();
    phase_=TurnPhase::finished;
    current_player_.reset();
    consecutive_doubles_=0;
    timer_.paused=false;
    stalemate_counters_.second_due=false;
    diagnose("Alternative victory: " + std::to_string(static_cast<unsigned>(victory_.reason)));
    return true;
}

void GameState::advance_clock(std::uint64_t elapsed_ms) {
    if (timer_.paused || phase_ == TurnPhase::awaiting_start_order ||
        phase_ == TurnPhase::finished || elapsed_ms == 0) return;
    if (rules_.victory_mode != VictoryMode::timed && !pending_rent_challenge_ && !pending_rent_decision_) return;
    auto next=*this;
    if (rules_.victory_mode == VictoryMode::timed)
        next.timer_.elapsed_ms += std::min(elapsed_ms,rules_.time_limit_ms-timer_.elapsed_ms);
    next.advance_rent_challenge(elapsed_ms);
    if (transaction_boundary(next.phase_)) (void)next.check_alternative_victory();
    *this=std::move(next);
}

void GameState::set_timer_paused(bool paused) {
    if (rules_.victory_mode != VictoryMode::timed || phase_==TurnPhase::awaiting_start_order ||
        phase_==TurnPhase::finished)
        throw std::logic_error("Timer pause requires an ongoing timed game");
    timer_.paused=paused;
}

} // namespace property_game
