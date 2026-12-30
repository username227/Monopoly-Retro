#pragma once

#include "property_game/decisions.hpp"

namespace property_game {

// Public portfolio summaries from the actual staged transaction, not guessed
// transfer costs. The policy has no mutable state, private rival settings or
// random/deck information.
struct TradeGroupFacts {
    GroupId group{};
    std::size_t owned{};
    std::size_t total{};
    Money price{};
    Money mortgage_debt{};
    Money development_basis{};
    Money rent{};
    Money affordable_development_gain{}; // estimated rent growth from immediately fundable houses
    Money development_cost_two{}; // remaining feasible investment up to two houses per street
    Money development_cost_three{}; // same through three houses
};
struct TradePortfolio {
    Money cash{};
    Money reserve{};
    Money jail_card_value{};
    std::array<TradeGroupFacts,10> groups{};
    Money book_net_worth{}; // evaluated only for short timed horizon
};
struct TradeSideFacts {
    PlayerId player{};
    TradePortfolio before;
    TradePortfolio after;
    std::optional<Money> debt;
};
struct TradeQuote {
    DecisionAction action;
    TradePreview preview;
    TradeSideFacts actor;
    TradeSideFacts peer;
    bool wealth_horizon{};
    Money negotiation_value{}; // public asset face value, not private willingness to pay
    std::uint32_t negotiation_round{};
};
struct TradeOpportunity {
    DecisionContext context;
    std::vector<TradeQuote> quotes;
    unsigned bank_owned_deed_percent{}; // public supply of unpurchased deeds
    std::array<std::optional<Money>,10> cheapest_bank_deed{}; // public asking price by canonical group
};

inline constexpr std::uint32_t ai_trade_round_limit=4;
inline constexpr std::size_t ai_trade_preview_limit_per_peer=384;

struct TradeEvaluation {
    Money gain{}; // cash plus preference-weighted portfolio value change
    Money margin{}; // gain less strategic transaction premium
    bool acceptable{};
    bool debt_funded{};
    Money development_shortfall{}; // additional cash needed to retain planned construction capital
};

// Scoring is advisory; extreme unrepresentable portfolios are declined rather
// than permitting wrapped or falsely favorable utility.
[[nodiscard]] TradeEvaluation evaluate_trade(const TradeQuote&, const AiPersonality&,
    const AdvancedPlayerSettings&);
[[nodiscard]] std::optional<TradeOpportunity> trade_opportunity(const GameState&);
[[nodiscard]] std::vector<DecisionAction> trade_actions(const TradeOpportunity&);

class RuleBasedTradePolicy final : public AiPolicy {
public:
    [[nodiscard]] bool considers_trades() const noexcept override { return true; }
    [[nodiscard]] std::optional<DecisionAction> choose(const AiPersonality&,const AdvancedPlayerSettings&,
        const DecisionContext&,const std::vector<DecisionAction>&) const override;
    [[nodiscard]] std::optional<DecisionAction> choose_with_trade(const AiPersonality&,const AdvancedPlayerSettings&,
        const DecisionContext&,const std::vector<DecisionAction>&,const TradeOpportunity&) const override;
};

// Executes one offer, response or counter, never advancing movement and never
// acting on behalf of a human. A null result at a safe boundary means continue
// with other decisions; a pending AI response always terminates or negotiates.
// Coarse actual policy outcomes only; no scores or private thresholds.
enum class TradeReason { acceptable, completes_group, funds_debt, development_capital, unacceptable, unavailable };
[[nodiscard]] std::optional<DecisionAction> step_ai_trade(GameState&,std::optional<TradeReason>* reason=nullptr);

} // namespace property_game
