#pragma once

#include "property_game/decisions.hpp"

namespace property_game {

struct AcquisitionEvaluation {
    Money strategic_value{};
    Money cash_reserve{};
    Money maximum_price{};
    bool acceptable{};
    bool operator==(const AcquisitionEvaluation&) const = default;
};

// Only public board/finance facts enter the valuation; this function does not
// inspect a GameState, its random streams, future cards, or forced throws.
[[nodiscard]] AcquisitionEvaluation evaluate_acquisition(
    const AcquisitionOpportunity& opportunity, const AiPersonality& personality,
    const AdvancedPlayerSettings& settings);

// Shared public-risk reserve: same facts and strategic weights as purchasing.
// Pass the actor's own live trait explicitly; public rival estimates leave it false.
[[nodiscard]] Money estimate_ai_cash_reserve(const GameState& game, PlayerId actor,
    AiDifficulty difficulty, bool stupid = false);

class RuleBasedAcquisitionPolicy final : public AiPolicy {
public:
    [[nodiscard]] std::optional<DecisionAction> choose(
        const AiPersonality&, const AdvancedPlayerSettings&, const DecisionContext&,
        const std::vector<DecisionAction>&) const override;
    [[nodiscard]] std::optional<DecisionAction> choose_with_acquisition(
        const AiPersonality&, const AdvancedPlayerSettings&, const DecisionContext&,
        const std::vector<DecisionAction>&, const std::optional<AcquisitionOpportunity>&) const override;
};

// Execute one synchronous AI purchase/decline or strategic bid/pass. Does not
// act for human seats, drive the turn, automate other phases or force a roll.
// A successful purchase/bid explicitly confirms the engine's live preview.
// If direct funding fails, the executor can atomically mortgage suitable
// collateral and buy/bid, returning the completed acquisition action.
[[nodiscard]] std::optional<DecisionAction> step_ai_acquisition(GameState& game);

} // namespace property_game
