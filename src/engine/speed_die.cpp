#include "property_game/game_state.hpp"

#include <algorithm>
#include <stdexcept>

namespace property_game {

bool GameState::speed_die_active(PlayerId id) const {
    const auto& p = player(id);
    return rules_.speed_die_enabled && p.active && p.completed_circuits > 0;
}

std::uint32_t GameState::speed_rent_bonus() const noexcept {
    if (speed_roll_ && speed_roll_->face <= SpeedFace::three)
        return static_cast<std::uint32_t>(speed_roll_->face);
    return 0;
}

std::vector<SpaceId> GameState::speed_destinations() const {
    if (phase_ != TurnPhase::awaiting_speed_choice || !speed_roll_) return {};
    const auto& s = *speed_roll_;
    std::vector<SpaceId> result;
    if (s.face == SpeedFace::bus) {
        const auto from = board_.position_of(player(s.player).location);
        for (auto distance : {s.dice.first, s.dice.second, s.dice.total()}) {
            const auto id = board_.at_position((from + distance) % board_.spaces().size()).id;
            if (std::find(result.begin(), result.end(), id) == result.end()) result.push_back(id);
        }
    } else {
        for (const auto& space : board_.spaces()) result.push_back(space.id);
    }
    return result;
}

MovementResult GameState::choose_speed_destination(PlayerId id, SpaceId destination) {
    require_current(id, TurnPhase::awaiting_speed_choice);
    const auto options = speed_destinations();
    if (std::find(options.begin(), options.end(), destination) == options.end())
        throw std::invalid_argument("Illegal speed die destination");
    auto next = *this;
    auto& p = next.mutable_player(id);
    const auto speed = *next.speed_roll_;
    const auto count = next.board_.spaces().size();
    const auto distance = (next.board_.position_of(destination) + count -
                           next.board_.position_of(p.location)) % count;
    auto result = next.move_forward(p, speed.dice, speed.extra_roll, true, distance);
    result.speed_face = speed.face;
    *this = std::move(next);
    return result;
}

bool GameState::continue_speed_move(bool extra_roll) {
    if (!speed_roll_ || !speed_roll_->express_pending || current_player_ != speed_roll_->player)
        return false;
    const auto speed = *speed_roll_;
    auto& p = mutable_player(speed.player);
    if (!p.active || p.jailed) return false;
    speed_roll_->express_pending = false;
    const auto count = board_.spaces().size();
    const auto from = board_.position_of(p.location);
    // First look for a bank-owned deed. Otherwise look for payable opposing rent.
    // The scan starts strictly after the fully resolved first landing.
    std::optional<std::size_t> target;
    for (std::size_t distance = 1; distance < count; ++distance) {
        const auto& s = board_.at_position((from + distance) % count);
        if (s.deed && !property(s.id).owner) { target = distance; break; }
    }
    if (!target) {
        for (std::size_t distance = 1; distance < count; ++distance) {
            const auto& s = board_.at_position((from + distance) % count);
            if (!s.deed) continue;
            const auto owner = property(s.id).owner;
            if (owner && *owner != p.id && calculate_rent(s.id, speed.dice.total()) > 0) {
                target = distance; break;
            }
        }
    }
    if (!target) return false;
    card_chain_count_ = 0;
    diagnose("Speed die follow-up distance=" + std::to_string(*target));
    (void)move_forward(p, speed.dice, extra_roll, false, *target);
    return true;
}

} // namespace property_game
