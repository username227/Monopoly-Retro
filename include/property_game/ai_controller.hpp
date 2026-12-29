#pragma once
#include "property_game/decisions.hpp"

namespace property_game {

// Execute exactly one legal decision for the actual computer-controlled actor.
// Returns no action at a human decision or finished game; does not advance
// host time, sleep, or bypass any human confirmation. No new session state.
[[nodiscard]] std::optional<DecisionAction> step_ai(GameState& game);

} // namespace property_game
