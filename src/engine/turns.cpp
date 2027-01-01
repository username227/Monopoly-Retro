#include "property_game/game_state.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace property_game {
namespace {

void increment(std::uint64_t& counter) {
    if (counter == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Game counter overflow");
    }
    ++counter;
}

} // namespace

// Commands stage their changes so a failed validation, allocation or checked
// calculation cannot consume a die roll, change cash or partially advance play.
static_assert(std::is_nothrow_move_assignable_v<GameState>);

PlayerState& GameState::mutable_player(PlayerId id) {
    for (auto& p : players_) {
        if (p.id == id) {
            return p;
        }
    }
    throw std::out_of_range("Unknown player ID");
}

DiceRoll GameState::take_roll(std::optional<DiceRoll> forced) {
    if (forced) {
        validate_roll(*forced, rules_.dice_sides);
        return *forced;
    }
    return dice_.roll(rules_.dice_sides);
}

std::optional<PlayerId> GameState::next_order_player() const noexcept {
    if (phase_ != TurnPhase::awaiting_start_order ||
        order_rolls_.size() >= order_candidates_.size()) {
        return std::nullopt;
    }
    return order_candidates_[order_rolls_.size()];
}

OrderRoll GameState::roll_for_order(PlayerId id, std::optional<DiceRoll> forced) {
    if (next_order_player() != id) {
        throw std::logic_error("Not this player's starting-order roll");
    }
    auto next = *this;
    const OrderRoll result{id, next.take_roll(forced)};
    next.diagnose("Order roll player=" + std::to_string(static_cast<unsigned>(id)) +
                  " dice=" + std::to_string(result.dice.first) + "+" + std::to_string(result.dice.second));
    next.order_rolls_.push_back(result);
    if (next.order_rolls_.size() == next.order_candidates_.size()) {
        std::uint32_t highest = 0;
        for (const auto& entry : next.order_rolls_) {
            highest = std::max(highest, entry.dice.total());
        }
        next.order_candidates_.clear();
        for (const auto& entry : next.order_rolls_) {
            if (entry.dice.total() == highest) {
                next.order_candidates_.push_back(entry.player);
            }
        }
        next.order_rolls_.clear();
        if (next.order_candidates_.size() == 1) {
            next.current_player_ = next.order_candidates_.front();
            next.phase_ = TurnPhase::awaiting_roll;
        }
    }
    *this = std::move(next);
    return result;
}

void GameState::require_current(PlayerId id, TurnPhase expected) const {
    if (phase_ != expected || current_player_ != id || !player(id).active) {
        throw std::logic_error("Action not legal in the current turn phase");
    }
}

SpaceId GameState::jail_space() const {
    for (const auto& space : board_.spaces()) {
        if (space.kind == SpaceKind::jail) {
            return space.id;
        }
    }
    throw std::logic_error("Validated board has no jail");
}

void GameState::enable_transaction_windows() {
    if (phase_ != TurnPhase::awaiting_start_order || !order_rolls_.empty())
        throw std::logic_error("Transaction scheduling must be selected before starting order");
    transaction_windows_enabled_ = true;
}

bool GameState::timing_allows(TransactionTiming timing, PlayerId id, TurnPhase phase) const noexcept {
    if (phase == TurnPhase::awaiting_roll) return current_player_ == id;
    if (!transaction_windows_enabled_) return false;
    if (phase == TurnPhase::awaiting_turn_end)
        return timing != TransactionTiming::before_roll && current_player_ == id;
    return phase == TurnPhase::between_turns && timing == TransactionTiming::between_and_own_turn;
}

bool GameState::construction_window(PlayerId id) const {
    const auto& p=player(id);
    return p.active && (!p.jailed || rules_.jailed_can_build_sell) &&
        timing_allows(rules_.construction_timing,id,phase_);
}

bool GameState::mortgage_window(PlayerId id) const {
    const auto& p=player(id);
    return p.active && (!p.jailed || rules_.jailed_can_mortgage_redeem) &&
        timing_allows(TransactionTiming::before_roll,id,phase_);
}

bool GameState::trade_window(PlayerId proposer,PlayerId recipient) const {
    if(proposer==recipient) return false;
    const auto& a=player(proposer);const auto& b=player(recipient);
    if(!a.active||!b.active) return false;
    const bool debt=phase_==TurnPhase::awaiting_debt||phase_==TurnPhase::awaiting_jail_fine;
    const bool auction=phase_==TurnPhase::awaiting_auction;
    if(debt||auction) {
        if(financing_player()!=proposer||(auction&&auction_->leader==recipient)) return false;
        return rules_.jailed_can_trade||((debt||!a.jailed)&&!b.jailed);
    }
    if(!transaction_boundary(phase_)||(!rules_.jailed_can_trade&&(a.jailed||b.jailed))) return false;
    if(phase_==TurnPhase::between_turns)
        return timing_allows(rules_.trade_timing,proposer,phase_);
    if(!current_player_||!timing_allows(rules_.trade_timing,*current_player_,phase_)) return false;
    return proposer==*current_player_ ||
        (recipient==*current_player_&&transaction_windows_enabled_&&rules_.trade_timing!=TransactionTiming::before_roll);
}

void GameState::finish_transaction_window() {
    advance_after_move(false);
    if (phase_ == TurnPhase::awaiting_roll && transaction_windows_enabled_ &&
        (rules_.construction_timing == TransactionTiming::between_and_own_turn ||
         rules_.trade_timing == TransactionTiming::between_and_own_turn)) {
        phase_ = TurnPhase::between_turns;
    } else check_stalemates();
}

void GameState::continue_turn(PlayerId id) {
    if (phase_ != TurnPhase::awaiting_turn_end && phase_ != TurnPhase::between_turns)
        throw std::logic_error("No transaction window to close");
    require_current(id, phase_);
    auto next = *this;
    if (next.phase_ == TurnPhase::awaiting_turn_end) next.finish_transaction_window();
    else {
        next.phase_ = TurnPhase::awaiting_roll;
        if (!next.check_alternative_victory()) next.check_stalemates();
    }
    *this = std::move(next);
}

void GameState::finish_move(bool extra_roll) {
    if (continue_speed_move(extra_roll)) return;
    speed_roll_.reset();
    increment(completed_moves_);
    if (current_player_) {
        increment_stat_counter(mutable_player_statistics(*current_player_).completed_moves);
        if(!extra_roll) increment_stat_counter(mutable_player(*current_player_).activity.turns);
    }
    card_chain_count_ = 0;
    pending_landing_.reset();
    pending_jail_fine_.reset();
    diagnose("Move completed player=" +
             std::to_string(current_player_ ? static_cast<unsigned>(*current_player_) : 0U));
    // A doubles roll already yields a safe pre-roll boundary for the same
    // seat. Do not open a discretionary window for a bankrupt mover or
    // delay a terminal victory.
    if (transaction_windows_enabled_ && !extra_roll &&
        (rules_.construction_timing != TransactionTiming::before_roll ||
         rules_.trade_timing != TransactionTiming::before_roll)) {
        if (check_alternative_victory()) return;
        const auto survivors = std::count_if(players_.begin(), players_.end(), [](const auto& p) { return p.active; });
        if (current_player_ && player(*current_player_).active && survivors > 1) {
            consecutive_doubles_ = 0;
            phase_ = TurnPhase::awaiting_turn_end;
            return;
        }
        finish_transaction_window();
        return;
    }
    advance_after_move(extra_roll);
    check_stalemates();
}

void GameState::advance_after_move(bool extra_roll) {
    if (check_alternative_victory()) return;
    const auto active = std::count_if(players_.begin(), players_.end(), [](const auto& p) { return p.active; });
    if (active == 0) {
        victory_ = {VictoryKind::draw, std::nullopt};
        capture_competitive_result();
        timer_.paused = false;
        current_player_.reset();
        phase_ = TurnPhase::finished;
        consecutive_doubles_ = 0;
        return;
    }
    if (active == 1) {
        const auto survivor = std::find_if(players_.begin(), players_.end(), [](const auto& p) { return p.active; });
        if (victory_.kind == VictoryKind::none) {
            victory_ = {VictoryKind::winner, survivor->id};
            capture_competitive_result();
        }
        if (!rules_.continue_with_sole_survivor) {
            timer_.paused = false;
            current_player_.reset();
            phase_ = TurnPhase::finished;
            consecutive_doubles_ = 0;
            return;
        }
    }
    if (extra_roll) {
        phase_ = TurnPhase::awaiting_roll;
        return;
    }
    ai_trade_initiators_.clear();
    ai_trade_window_.reset();
    consecutive_doubles_ = 0;
    const auto it = std::find_if(players_.begin(), players_.end(), [this](const auto& p) {
        return current_player_ == p.id;
    });
    if (it == players_.end()) {
        throw std::logic_error("Turn has no current player");
    }
    const auto position = static_cast<std::size_t>(it - players_.begin());
    for (std::size_t offset = 1; offset <= players_.size(); ++offset) {
        const auto& candidate = players_[(position + offset) % players_.size()];
        if (candidate.active) {
            current_player_ = candidate.id;
            phase_ = TurnPhase::awaiting_roll;
            return;
        }
    }
    current_player_.reset();
    phase_ = TurnPhase::finished;
}

void GameState::send_to_jail(PlayerState& player_state) {
    speed_roll_.reset();
    player_state.location = jail_space();
    record_arrival(player_state.id, player_state.location);
    increment_stat_counter(player_state.activity.jail_entries);
    player_state.jailed = true;
    player_state.failed_jail_rolls = 0;
    finish_move(false);
}

void GameState::collect_fine(PlayerState& player_state) {
    if (player_state.cash < rules_.jail_fine) {
        throw std::logic_error("Jail fine requires funds before payment");
    }
    const auto obligation = pending_debt_ ? *pending_debt_ :
        new_obligation(player_state.id, std::nullopt, rules_.jail_fine, PaymentCause::jail_fine);
    if (obligation.payer != player_state.id || obligation.cause != PaymentCause::jail_fine) {
        throw std::logic_error("Unexpected jail fine obligation");
    }
    const auto balance = checked_subtract(player_state.cash, obligation.amount);
    if (bank_.cash_reserve) {
        bank_.cash_reserve = checked_add(*bank_.cash_reserve, obligation.amount);
    }
    player_state.cash = balance;
    record_settlement(obligation, obligation.amount);
    pending_debt_.reset();
    player_state.jailed = false;
    player_state.failed_jail_rolls = 0;
}

RewardPayment GameState::pay_bank_reward(PlayerId id, Money amount, Money PlayerFinanceStatistics::*category) {
    const auto paid = bank_.cash_reserve ? std::min(*bank_.cash_reserve, amount) : amount;
    auto& p = mutable_player(id);
    auto& stats = mutable_player_statistics(id);
    p.cash = checked_add(p.cash, paid);
    if (bank_.cash_reserve) *bank_.cash_reserve -= paid;
    stats.*category = checked_add(stats.*category, paid);
    stats.bank_shortfall = checked_add(stats.bank_shortfall, amount - paid);
    diagnose("Bank reward player=" + std::to_string(static_cast<unsigned>(id)) +
             " paid=" + std::to_string(paid) + " shortfall=" + std::to_string(amount - paid));
    return {paid, amount - paid};
}

MovementResult GameState::move_forward(PlayerState& p, DiceRoll roll, bool extra_roll, bool ordinary_movement,
                                       std::optional<std::size_t> distance) {
    const auto from = p.location;
    const auto steps = distance.value_or(roll.total());
    const auto total_position = board_.position_of(from) + steps;
    const auto& destination = board_.at_position(total_position % board_.spaces().size());
    Money salary_paid = 0;
    Money shortfall = 0;
    if (total_position >= board_.spaces().size()) {
        // Direct jail grants neither GO salary nor a qualifying first circuit.
        // With configurable dice a roll can wrap and land on Go To Jail.
        if (destination.kind != SpaceKind::go_to_jail) {
            increment(p.completed_circuits);
            salary_paid = bank_.cash_reserve ? std::min(*bank_.cash_reserve, rules_.go_salary)
                                            : rules_.go_salary;
            shortfall = checked_subtract(rules_.go_salary, salary_paid);
            p.cash = checked_add(p.cash, salary_paid);
            if (bank_.cash_reserve) {
                bank_.cash_reserve = checked_subtract(*bank_.cash_reserve, salary_paid);
            }
        }
    }
    diagnose("Arrival player=" + std::to_string(static_cast<unsigned>(p.id)) +
             " space=" + std::to_string(static_cast<unsigned>(destination.id)) +
             " salary=" + std::to_string(salary_paid));
    record_arrival(p.id, destination.id);
    auto& stats = mutable_player_statistics(p.id);
    stats.salary_received = checked_add(stats.salary_received, salary_paid);
    stats.bank_shortfall = checked_add(stats.bank_shortfall, shortfall);
    RewardPayment go_bonus{}, snake_eyes{};
    if (rules_.go_landing_bonus && destination.kind == SpaceKind::go &&
        total_position >= board_.spaces().size()) {
        go_bonus = pay_bank_reward(p.id, rules_.go_salary, &PlayerFinanceStatistics::go_bonus_received);
    }
    if (ordinary_movement && rules_.snake_eyes_reward && roll.first == 1 && roll.second == 1) {
        snake_eyes = pay_bank_reward(p.id, *rules_.snake_eyes_reward, &PlayerFinanceStatistics::snake_eyes_received);
    }
    if (destination.kind == SpaceKind::go_to_jail) {
        send_to_jail(p);
        return {p.id, roll, from, p.location, MoveOutcome::sent_to_jail, salary_paid, shortfall, go_bonus, snake_eyes, {}, steps};
    }
    p.location = destination.id;
    pending_landing_ = PendingLanding{p.id, p.location, roll, extra_roll};
    phase_ = TurnPhase::awaiting_landing;
    return {p.id, roll, from, p.location, MoveOutcome::landed, salary_paid, shortfall, go_bonus, snake_eyes, {}, steps};
}

MovementResult GameState::roll_movement(PlayerId id, std::optional<DiceRoll> forced,
                                        std::optional<SpeedFace> forced_speed) {
    require_current(id, TurnPhase::awaiting_roll);
    if (forced_speed && (!speed_die_active(id) || player(id).jailed ||
        *forced_speed < SpeedFace::one || *forced_speed > SpeedFace::express))
        throw std::invalid_argument("Unavailable or invalid speed die face");
    auto next = *this;
    auto& p = next.mutable_player(id);
    if (forced && p.next_throw) throw std::logic_error("Explicit test roll conflicts with queued throw");
    const bool overridden = forced.has_value() || p.next_throw.has_value() || forced_speed.has_value();
    auto roll = next.take_roll(p.next_throw ? p.next_throw : forced);
    if (p.next_throw) {
        next.audit(AuditKind::advanced_edit, id, "next_throw",
                   std::to_string(roll.first) + "+" + std::to_string(roll.second), "consumed");
        p.next_throw.reset();
    }
    std::optional<SpeedFace> speed;
    if (!p.jailed && next.speed_die_active(id)) {
        if (forced_speed) speed = forced_speed;
        else {
            const auto face = next.speed_rng_.uniform_below(6) + 1U;
            speed = static_cast<SpeedFace>(std::min(face, std::uint64_t{5}));
        }
    }
    if (!overridden) next.select_lucky_movement(id, roll, speed);
    increment_stat_counter(p.activity.dice_totals.at(roll.total()-2U));
    if(roll.doubles()) increment_stat_counter(p.activity.doubles);
    if(p.jailed) increment_stat_counter(p.activity.jail_rolls);
    next.diagnose("Movement roll player=" + std::to_string(static_cast<unsigned>(id)) +
                  " dice=" + std::to_string(roll.first) + "+" + std::to_string(roll.second));
    MovementResult result{id, roll, p.location, p.location, MoveOutcome::stayed_in_jail, 0, 0};
    if (p.jailed) {
        if (roll.doubles()) {
            p.jailed = false;
            p.failed_jail_rolls = 0;
            result = next.move_forward(p, roll, false); // no extra roll when released by doubles
        } else {
            ++p.failed_jail_rolls; // bounded by the validated attempt limit
            if (p.failed_jail_rolls == next.rules_.jail_attempt_limit) {
                if (p.cash < next.rules_.jail_fine) {
                    next.pending_jail_fine_ = PendingJailFine{id, next.rules_.jail_fine, roll};
                    next.pending_debt_ = next.new_obligation(id, std::nullopt, next.rules_.jail_fine,
                                                             PaymentCause::jail_fine);
                    next.phase_ = TurnPhase::awaiting_jail_fine;
                    result.outcome = MoveOutcome::jail_fine_due;
                } else {
                    next.collect_fine(p);
                    result = next.move_forward(p, roll, false);
                }
            } else {
                next.finish_move(false);
            }
        }
    } else {
        if (speed) {
            next.diagnose("Speed die player=" + std::to_string(static_cast<unsigned>(id)) +
                          " face=" + std::to_string(static_cast<unsigned>(*speed)));
        }
        const bool triple = speed && *speed <= SpeedFace::three && roll.doubles() &&
            roll.first == static_cast<std::uint32_t>(*speed);
        if (triple) {
            next.consecutive_doubles_ = 0;
        } else if (roll.doubles()) {
            ++next.consecutive_doubles_;
        } else {
            next.consecutive_doubles_ = 0;
        }
        if (next.consecutive_doubles_ == 3) {
            next.send_to_jail(p);
            result.position = p.location;
            result.outcome = MoveOutcome::sent_to_jail;
        } else {
            if (speed) next.speed_roll_ = SpeedRollState{id, roll, *speed, *speed == SpeedFace::express,
                                                        roll.doubles() && !triple};
            if (triple || speed == SpeedFace::bus) {
                next.phase_ = TurnPhase::awaiting_speed_choice;
                result.outcome = MoveOutcome::speed_choice;
            } else {
                const auto bonus = speed && *speed <= SpeedFace::three ? static_cast<std::uint32_t>(*speed) : 0U;
                result = next.move_forward(p, roll, roll.doubles(), true, roll.total() + bonus);
            }
        }
        result.speed_face = speed;
    }
    *this = std::move(next);
    return result;
}

std::optional<MovementResult> GameState::pay_jail_fine(PlayerId id) {
    if (phase_ != TurnPhase::awaiting_roll && phase_ != TurnPhase::awaiting_jail_fine) {
        throw std::logic_error("Jail fine cannot be paid in this phase");
    }
    require_current(id, phase_);
    auto next = *this;
    auto& p = next.mutable_player(id);
    if (!p.jailed) {
        throw std::logic_error("Player is not jailed");
    }
    next.collect_fine(p);
    std::optional<MovementResult> result;
    if (next.pending_jail_fine_) {
        const auto roll = next.pending_jail_fine_->movement_roll;
        next.pending_jail_fine_.reset();
        result = next.move_forward(p, roll, false);
    }
    *this = std::move(next);
    return result;
}

ParkingPayout GameState::resolve_no_action_landing(PlayerId id) {
    require_current(id, TurnPhase::awaiting_landing);
    if (!pending_landing_ || pending_landing_->player != id) {
        throw std::logic_error("Missing pending landing");
    }
    const auto kind = board_.by_id(pending_landing_->space).kind;
    if (kind != SpaceKind::go && kind != SpaceKind::jail && kind != SpaceKind::free_parking) {
        throw std::logic_error("Landing requires a transaction or card resolver");
    }
    auto next = *this;
    ParkingPayout payout{};
    if (kind == SpaceKind::free_parking) {
        if (next.rules_.free_parking_tax_jackpot) {
            payout.jackpot_paid = next.bank_.parking_escrow;
            auto& p = next.mutable_player(id);
            auto& stats = next.mutable_player_statistics(id);
            p.cash = checked_add(p.cash, payout.jackpot_paid);
            stats.parking_jackpot_received = checked_add(stats.parking_jackpot_received, payout.jackpot_paid);
            next.bank_.parking_escrow = 0;
            next.diagnose("Parking jackpot paid=" + std::to_string(payout.jackpot_paid));
        }
        if (next.rules_.free_parking_fixed_reward)
            payout.fixed = next.pay_bank_reward(id, *next.rules_.free_parking_fixed_reward,
                                                &PlayerFinanceStatistics::parking_fixed_received);
    }
    next.finish_move(next.pending_landing_->extra_roll);
    *this = std::move(next);
    return payout;
}

} // namespace property_game
