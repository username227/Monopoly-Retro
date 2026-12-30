#pragma once

#include "property_game/decisions.hpp"

namespace property_game {

// Public facts of legal, engine-validated financial alternatives. No deck or
// RNG state, advanced controls of other seats, or mutable game is exposed.
enum class RecoveryStatus { impossible, unproven, possible };
struct FinancialRentChange {
    GroupId group{};
    bool complete_group{};
    Money gain{};
    Money loss{};
};
// A single optional, legal follow-up after the first staged direct investment.
// Advisory only: not an action the policy may dispatch in advance.
struct FinanceContinuation {
    DecisionAction action;
    Money cash_after{};
    Money investment_cost{};
    std::vector<FinancialRentChange> rent_changes;
    bool complete_group{};
};
struct FinanceQuote {
    DecisionAction action;
    Money cash_after{};
    Money investment_cost{}; // full price, plus interest on a funding mortgage
    Money financing_cost{}; // interest or unrecovered building basis
    std::vector<FinancialRentChange> rent_changes;
    std::optional<GroupId> group;
    bool complete_group{};
    bool unlocks_construction{};
    std::optional<GroupId> funding_group;
    bool funding_complete{};
    std::size_t units_removed{};
    RecoveryStatus recovery{RecoveryStatus::unproven};
    std::vector<FinanceContinuation> continuations;
    Money milestone_remaining_cost{}; // public estimate of remaining cost to three houses per deed
    Money milestone_remaining_gain{}; // corresponding group-wide rent increment
    bool releases_scarce_houses{}; // hotel releases stock a rival can use
    bool timed_wealth_loss{}; // immediate book-wealth loss near timed expiry
};
struct FinancialOpportunity {
    DecisionContext context;
    Money cash{};
    Money reserve{};
    std::optional<Money> debt;
    std::vector<FinanceQuote> quotes;
};

// Offer financial actions only at the pre-roll boundary, building bid,
// mandatory debt/fine or inherited-mortgage decision. Pre-roll also offers
// ordinary movement: the financial policy does not execute it.
[[nodiscard]] std::optional<FinancialOpportunity> financial_opportunity(const GameState& game);
[[nodiscard]] std::vector<DecisionAction> financial_actions(const FinancialOpportunity& opportunity);

class RuleBasedFinancePolicy final : public AiPolicy {
public:
    [[nodiscard]] std::optional<DecisionAction> choose(
        const AiPersonality&, const AdvancedPlayerSettings&, const DecisionContext&,
        const std::vector<DecisionAction>&) const override;
    [[nodiscard]] std::optional<DecisionAction> choose_with_finance(
        const AiPersonality&, const AdvancedPlayerSettings&, const DecisionContext&,
        const std::vector<DecisionAction>&, const FinancialOpportunity&) const override;
};

// Execute one confirmed financial choice for the actual computer actor.
// No action (including ordinary roll) returns nullopt. Combined finance/build
// stages both ordinary engine commands and commits only if both succeed.
[[nodiscard]] std::optional<DecisionAction> step_ai_finance(GameState& game);

} // namespace property_game
