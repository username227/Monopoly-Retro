#pragma once
#include "property_game/game_state.hpp"

namespace property_game {

// Routing is independent of the current turn player: a bidder, trade
// recipient, debtor or mortgage recipient may be a different seat.
struct DecisionContext {
    PlayerId actor{};
    TurnPhase phase{};
    std::uint64_t completed_moves{};
    bool operator==(const DecisionContext&) const = default;
};
[[nodiscard]] std::optional<DecisionContext> decision_context(const GameState& game);

enum class DecisionKind {
    roll_order, roll_movement, choose_speed_destination, resolve_space,
    draw_card, resolve_owned, decline_purchase, purchase, tax_flat,
    tax_percentage, resolve_tax, card_pay, card_draw_chance,
    auction_pass, auction_minimum_bid, building_pass, building_minimum_bid,
    trade_accept, trade_reject, debt_pay, bankruptcy, debt_liquidate,
    debt_mortgage, mortgage_retain_all, intervention_accept, intervention_cancel,
    build, redeem, funded_build, debt_sell, trade_propose, trade_counter, attempt_rent_cheat, challenge_rent_cheat, use_jail_card, pay_jail_fine, continue_turn
};
struct DecisionAction {
    DecisionKind kind{};
    std::optional<SpaceId> space{};
    std::optional<Money> amount{};
    std::optional<SpaceId> funding_space{}; // compound mortgage + construction
    std::optional<TradeTerms> trade_terms{};
    bool operator==(const DecisionAction&) const = default;
};

// Public, read-only acquisition facts. A missing offered price means no
// representable bid; a missing cash_after means that quote is not legal.
// No complete GameState/player settings of opponents or hidden RNG are passed.
struct AcquisitionOpportunity {
    SpaceId space{};
    GroupId group{};
    Money list_price{};
    Money cash{};
    Money standalone_rent{};
    Money go_salary{};
    Money tax_and_jail_buffer{};
    Money peak_opponent_rent{};
    Money expected_next_roll_rent{};
    std::uint32_t group_size{};
    std::uint32_t own_group_count{};
    std::uint32_t largest_opponent_group_count{};
    std::optional<Money> offered_price{};
    std::optional<Money> cash_after{};
    Money redistribution_loss{};
    Money reachable_peak_rent{}; // largest immediate ordinary-roll rent
    Money liquid_collateral{}; // currently unmortgaged, unimproved titles; capped by bank supply
    bool wealth_horizon{}; // final two minutes of a timed game
    // Approximate additional rent per circuit if a single rival takes the
    // missing street, before and after affordable near-term construction.
    Money blocking_base_rent{};
    Money blocking_development_rent{};
    bool operator==(const AcquisitionOpportunity&) const = default;
};
[[nodiscard]] std::optional<AcquisitionOpportunity> acquisition_opportunity(const GameState& game);

// The finite action set includes mandatory decisions, confirmed minimum bids
// and legal financial actions at their respective safe boundaries. AI selection
// can include an additional engine-verified strategic auction quote.
[[nodiscard]] std::vector<DecisionAction> decision_actions(const GameState& game);

// Policies select from the same engine-derived alternatives as human controls.
// No random sampling, execution, deck inspection or hidden advantage is needed
// by this interface. Rich strategic inputs will be added with those policies.
struct FinancialOpportunity;
struct TradeOpportunity;

class AiPolicy {
public:
    virtual ~AiPolicy() = default;
    [[nodiscard]] virtual std::optional<DecisionAction> choose(
        const AiPersonality& personality, const AdvancedPlayerSettings& settings,
        const DecisionContext& context, const std::vector<DecisionAction>& actions) const = 0;
    // Older simple policies remain valid. Strategic policies can inspect the
    // sanitized acquisition facts rather than receiving the full game state.
    [[nodiscard]] virtual std::optional<DecisionAction> choose_with_acquisition(
        const AiPersonality& personality, const AdvancedPlayerSettings& settings,
        const DecisionContext& context, const std::vector<DecisionAction>& actions,
        const std::optional<AcquisitionOpportunity>& opportunity) const;
    // Optional, bounded trade candidate set; basic and financial policies do
    // not pay the cost of generating proposals.
    [[nodiscard]] virtual bool considers_trades() const noexcept { return false; }
    [[nodiscard]] virtual std::optional<DecisionAction> choose_with_trade(
        const AiPersonality&, const AdvancedPlayerSettings&, const DecisionContext&,
        const std::vector<DecisionAction>&, const TradeOpportunity&) const;
    [[nodiscard]] virtual std::optional<DecisionAction> choose_with_finance(
        const AiPersonality& personality, const AdvancedPlayerSettings& settings,
        const DecisionContext& context, const std::vector<DecisionAction>& actions,
        const FinancialOpportunity& opportunity) const;
};

// Invoke only for a computer-controlled acting seat; reject a policy result
// outside the finite offered set. Selection itself never executes a command.
[[nodiscard]] std::optional<DecisionAction> choose_ai_action(const GameState& game,const AiPolicy& policy);

} // namespace property_game
