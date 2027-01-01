#pragma once
#include "property_game/decisions.hpp"
#include "property_game/trade_ai.hpp"

namespace property_game {

// Optional presentation data for a single actual AI decision. Not saved and
// never used to influence AI selection or RNG.
struct AiStepPresentation {
    std::optional<DiceRoll> dice;
    std::optional<MovementResult> movement;
    std::optional<TradeReason> trade_reason;
};

// Execute exactly one legal decision for the actual computer-controlled actor.
// Returns no action at a human decision or finished game; does not advance
// host time, sleep, or bypass any human confirmation. No new session state.
[[nodiscard]] std::optional<DecisionAction> step_ai(GameState& game, AiStepPresentation* presentation = nullptr);

} // namespace property_game
