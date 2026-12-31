#include "property_game/game_state.hpp"

#include <algorithm>
#include <stdexcept>

namespace property_game {
namespace {

// The configured percentage is the ceiling, except 100 is an explicit
// always-attempt override. Modest random personalities conserve scarce
// attempts for meaningful rent or a threatened cash position. This uses
// only current amounts and the owner's observation setting, not future RNG.
std::uint64_t attempt_basis_points(const AdvancedPlayerSettings& settings,
    Money cash, Money rent, Money salary, const PlayerState& owner) {
    const auto probability=static_cast<std::uint64_t>(settings.cheat_probability);
    if (probability==0 || probability==100) return probability*100U;
    const auto importance=[&](Money reference) -> std::uint64_t {
        if (reference<=0 || rent>=reference/4) return 100;
        if (rent>=reference/10) return 75;
        if (rent>=reference/20) return 50;
        return 25;
    };
    // Relative liquidity and absolute economic scale both matter. A large
    // rent is important even for a cash-rich player; an illiquid payer can
    // treat a smaller bill as critical.
    const auto cash_weight=importance(cash);
    std::uint64_t salary_weight=25;
    if (salary>0) {
        if (rent>=salary) salary_weight=100;
        else if (rent>=salary/2) salary_weight=75;
        else if (rent>=salary/4) salary_weight=50;
    }
    const auto stakes=std::max(cash_weight,salary_weight);
    const std::uint64_t scarcity=stakes>=75 || settings.cheats_left>2 ? 100 :
        settings.cheats_left==2 ? 75 : 50;
    // A human's actual noticing is not randomized and not knowable; use a
    // neutral risk estimate only for the AI's decision to spend its attempt.
    const std::uint64_t detection=owner.setup.controller==ControllerKind::human ?
        50 : owner.advanced.observant;
    return probability*100U*stakes*scarcity*(100U-detection)/1000000U;
}
}

bool GameState::can_attempt_rent_cheat(PlayerId id) const {
    if (!rules_.cheating_enabled || phase_ != TurnPhase::awaiting_landing ||
        current_player_ != id || !pending_landing_) return false;
    const auto& payer = player(id);
    if (payer.setup.controller != ControllerKind::human || payer.advanced.cheats_left == 0)
        return false;
    const auto& space = board_.by_id(pending_landing_->space);
    if (!space.deed) return false;
    const auto& deed = property(space.id);
    if (!deed.owner || deed.owner == id || deed.mortgage_principal ||
        (!rules_.jailed_receive_rent && player(*deed.owner).jailed)) return false;
    // A fresh utility roll is strictly positive, but custom multipliers
    // and street rents can be zero; use the actual ordinary quote otherwise.
    auto total = pending_landing_->dice.total() + speed_rent_bonus();
    if (space.kind == SpaceKind::utility &&
        (rules_.utility_roll_mode == UtilityRollMode::fresh || pending_landing_->card_rent_multiplier != 0))
        total = 2U;
    return (space.kind == SpaceKind::utility && pending_landing_->card_rent_multiplier != 0) ||
        calculate_rent(space.id,total) > 0;
}

std::optional<CashObligation> GameState::try_rent_cheat(PlayerId payer, PlayerId owner, Money amount, bool deliberate, std::optional<CashObligation> prepared) {
    auto& p = mutable_player(payer);
    if (!rules_.cheating_enabled || p.advanced.cheats_left == 0) return std::nullopt;
    if (p.setup.controller == ControllerKind::human) {
        if (!deliberate) return std::nullopt;
    } else {
        const auto chance=attempt_basis_points(p.advanced,p.cash,amount,rules_.go_salary,player(owner));
        if (chance==0 || cheating_rng_.uniform_below(10000U)>=chance) return std::nullopt;
    }
    const auto obligation = prepared?*prepared:new_obligation(payer,owner,amount,PaymentCause::rent);
    --p.advanced.cheats_left;
    audit(AuditKind::cheating,payer,"rent_cheat.attempt",std::to_string(obligation.id),
        std::to_string(p.advanced.cheats_left));
    if (player(owner).setup.controller == ControllerKind::human) {
        pending_rent_challenge_ = PendingRentChallenge{obligation,0};
        phase_ = TurnPhase::awaiting_rent_challenge;
    } else {
        const auto observant = player(owner).advanced.observant;
        const bool caught = observant != 0 && cheating_rng_.uniform_below(100U) < observant;
        finish_rent_cheat(obligation,caught);
    }
    return obligation;
}

void GameState::finish_rent_cheat(const CashObligation& obligation, bool caught) {
    pending_rent_challenge_.reset();
    audit(AuditKind::cheating,obligation.payer,"rent_cheat.outcome",
        std::to_string(obligation.id),caught ? "caught" : "evaded");
    if (caught) {
        settle_landing_obligation(obligation);
    } else {
        // Keep the ledger and ownership-period accounting consistent. No cash
        // moves, no debt remains, and the unpaid rent is recorded as written off.
        record_settlement(obligation,0);
        finish_move(pending_landing_->extra_roll);
    }
}

bool GameState::can_challenge_rent_cheat(PlayerId owner) const noexcept {
    return pending_rent_challenge_ && pending_rent_challenge_->obligation.recipient == owner &&
        pending_rent_challenge_->elapsed_ms < rent_challenge_deadline_ms;
}

void GameState::challenge_rent_cheat(PlayerId owner, std::uint64_t obligation_id) {
    if (!can_challenge_rent_cheat(owner) || pending_rent_challenge_->obligation.id != obligation_id)
        throw std::logic_error("No current challenge available for this owner");
    auto next = *this;
    const auto obligation = next.pending_rent_challenge_->obligation;
    next.finish_rent_cheat(obligation,true);
    *this = std::move(next);
}

void GameState::advance_rent_challenge(std::uint64_t elapsed_ms) {
    if(pending_rent_decision_) {
        auto& decision=*pending_rent_decision_;
        decision.elapsed_ms+=std::min(elapsed_ms,rent_decision_deadline_ms-decision.elapsed_ms);
        if(decision.elapsed_ms==rent_decision_deadline_ms) {
            const auto payer=decision.obligation.payer;
            (void)resolve_owned_landing(payer);
        }
        return;
    }
    if (!pending_rent_challenge_) return;
    auto& challenge = *pending_rent_challenge_;
    challenge.elapsed_ms += std::min(elapsed_ms,rent_challenge_deadline_ms-challenge.elapsed_ms);
    if (challenge.elapsed_ms == rent_challenge_deadline_ms) {
        const auto obligation = challenge.obligation;
        finish_rent_cheat(obligation,false);
    }
}

} // namespace property_game
