#include "property_game/game_state.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game {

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
