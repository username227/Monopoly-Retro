#pragma once

#include "property_game/board.hpp"
#include "property_game/dice.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace property_game {

enum class PlayerId : std::uint8_t {};
enum class ControllerKind { human, random_ai, predefined_ai };
enum class TurnPhase {
    awaiting_start_order, awaiting_roll, awaiting_landing, awaiting_jail_fine, awaiting_auction, awaiting_debt, finished
};

struct OrderRoll {
    PlayerId player{};
    DiceRoll dice{};
};
struct PendingLanding {
    PlayerId player{};
    SpaceId space{};
    DiceRoll dice{};
    bool extra_roll{};
};
struct PendingJailFine {
    PlayerId player{};
    Money amount{};
    DiceRoll movement_roll{}; // compulsory payment after a failed final attempt
};
enum class MoveOutcome { landed, sent_to_jail, stayed_in_jail, jail_fine_due };
struct MovementResult {
    PlayerId player{};
    DiceRoll dice{};
    SpaceId from{};
    SpaceId position{};
    MoveOutcome outcome{};
    Money salary_paid{};
    Money salary_shortfall{};
};

enum class IncomeTaxMode { choice, flat, percentage, lower };
enum class TaxChoice { flat, percentage };
enum class UtilityRollMode { movement, fresh };
enum class PaymentCause { rent, income_tax, luxury_tax };

struct CashObligation {
    std::uint64_t id{};
    PlayerId payer{};
    std::optional<PlayerId> recipient; // null = bank
    Money amount{};
    PaymentCause cause{};
    bool operator==(const CashObligation&) const = default;
};

struct AuctionState {
    SpaceId space{};
    std::vector<PlayerId> remaining; // passed bidders removed
    PlayerId next_bidder{};
    std::optional<PlayerId> leader;
    Money high_bid{};
};

struct PlayerSetup {
    std::string name;
    ControllerKind controller{ControllerKind::human};
    std::optional<std::string> personality_id;
};

struct SetupRules {
    Money starting_cash{1500};
    Money go_salary{200};
    Money jail_fine{50};
    std::uint32_t jail_attempt_limit{3};
    std::uint32_t dice_sides{6};
    std::uint32_t house_limit{32}; // zero = unlimited
    std::uint32_t hotel_limit{12}; // zero = unlimited
    std::optional<Money> bank_budget; // null = unlimited; otherwise total money supply
    bool auctions_enabled{true};
    Money auction_opening{1};
    Money auction_increment{1};
    bool first_circuit_required{false};
    bool jailed_can_auction{true};
    bool jailed_receive_rent{true};
    bool group_bonus_includes_mortgages{true};
    UtilityRollMode utility_roll_mode{UtilityRollMode::movement};
    IncomeTaxMode income_tax_mode{IncomeTaxMode::choice};
    std::optional<Money> income_flat;
    std::optional<std::uint32_t> income_percent;
    bool modern_luxury_tax{false};
    std::optional<Money> luxury_tax;
};

struct PlayerState {
    PlayerId id{};
    PlayerSetup setup;
    SpaceId location{};
    Money cash{};
    bool active{true};
    bool jailed{false};
    std::uint32_t failed_jail_rolls{};
    std::uint64_t completed_circuits{};
};

struct PropertyState {
    std::optional<PlayerId> owner; // null = bank-owned
    std::optional<Money> mortgage_principal; // null = unmortgaged
    // Cost basis per development unit (hotel includes prerequisite houses).
    std::vector<Money> development_costs;
};

struct BankState {
    std::optional<Money> cash_reserve; // null = unlimited, distinct from zero
    Money parking_escrow{};
    std::optional<std::uint32_t> houses_available;
    std::optional<std::uint32_t> hotels_available;
};

class GameState {
public:
    static constexpr std::size_t min_players = 2;
    static constexpr std::size_t max_players = 6;

    // Validates the complete setup before returning any playable state.
    // Seed is explicit; injected rolls do not advance the random generator.
    GameState(BoardDefinition board, SetupRules rules, std::vector<PlayerSetup> players,
              std::uint64_t seed = 0);

    [[nodiscard]] const BoardDefinition& board() const noexcept { return board_; }
    [[nodiscard]] const SetupRules& rules() const noexcept { return rules_; }
    [[nodiscard]] const std::vector<PlayerState>& players() const noexcept { return players_; }
    [[nodiscard]] const PlayerState& player(PlayerId id) const;
    [[nodiscard]] const PropertyState& property(SpaceId id) const;
    [[nodiscard]] const BankState& bank() const noexcept { return bank_; }
    [[nodiscard]] TurnPhase phase() const noexcept { return phase_; }
    [[nodiscard]] std::optional<PlayerId> current_player() const noexcept { return current_player_; }
    [[nodiscard]] std::uint64_t completed_moves() const noexcept { return completed_moves_; }
    [[nodiscard]] std::uint64_t rng_state() const noexcept { return dice_.state(); }
    [[nodiscard]] std::uint32_t consecutive_doubles() const noexcept { return consecutive_doubles_; }
    [[nodiscard]] const std::optional<PendingLanding>& pending_landing() const noexcept { return pending_landing_; }
    [[nodiscard]] const std::optional<PendingJailFine>& pending_jail_fine() const noexcept { return pending_jail_fine_; }
    [[nodiscard]] std::optional<PlayerId> next_order_player() const noexcept;

    // Every accepted command is atomic; forced rolls are a deterministic testing
    // hook. Player IDs and immutable state views are shared by all controllers.
    OrderRoll roll_for_order(PlayerId id, std::optional<DiceRoll> forced = std::nullopt);
    MovementResult roll_movement(PlayerId id, std::optional<DiceRoll> forced = std::nullopt);
    // Pre-roll voluntary payment releases a jailed player; forced pending payment
    // resumes its stored movement roll. Insufficient funds leave state unchanged.
    std::optional<MovementResult> pay_jail_fine(PlayerId id);
    // No-action spaces only; cards remain pending until their resolver exists.
    void resolve_no_action_landing(PlayerId id);
    [[nodiscard]] const std::optional<AuctionState>& auction() const noexcept { return auction_; }
    [[nodiscard]] const std::optional<CashObligation>& pending_debt() const noexcept { return pending_debt_; }
    [[nodiscard]] std::optional<Money> minimum_bid() const;
    [[nodiscard]] bool can_purchase_landing(PlayerId id) const;
    void purchase_landing(PlayerId id);
    void decline_landing(PlayerId id);
    void bid(PlayerId id, Money amount);
    void pass_auction(PlayerId id);
    // Resolves owned deeds only. A supplementary roll is permitted only if
    // fresh utility dice are actually required; it never affects movement.
    [[nodiscard]] std::optional<CashObligation> resolve_owned_landing(
        PlayerId id, std::optional<DiceRoll> forced_utility = std::nullopt);
    [[nodiscard]] CashObligation resolve_tax_landing(
        PlayerId id, std::optional<TaxChoice> choice = std::nullopt);
    void pay_pending_debt(PlayerId id);

private:
    BoardDefinition board_;
    SetupRules rules_;
    std::vector<PlayerState> players_;
    std::array<std::optional<PropertyState>, BoardDefinition::space_count> properties_{};
    BankState bank_;
    TurnPhase phase_{TurnPhase::awaiting_start_order};
    std::optional<PlayerId> current_player_;
    std::uint64_t completed_moves_{};
    DiceGenerator dice_;
    std::vector<PlayerId> order_candidates_;
    std::vector<OrderRoll> order_rolls_;
    std::uint32_t consecutive_doubles_{};
    std::optional<PendingLanding> pending_landing_;
    std::optional<PendingJailFine> pending_jail_fine_;
    std::optional<AuctionState> auction_;
    std::optional<CashObligation> pending_debt_;
    std::uint64_t last_obligation_id_{};

    [[nodiscard]] bool acquisition_eligible(PlayerId id) const;
    [[nodiscard]] const SpaceDefinition& landed_deed(PlayerId id) const;
    void transfer_cash(PlayerId payer, std::optional<PlayerId> recipient, Money amount);
    void acquire_deed(PlayerId id, SpaceId space, Money price);
    void advance_auction(PlayerId after);
    [[nodiscard]] Money calculate_rent(SpaceId space, std::uint32_t dice_total) const;
    [[nodiscard]] Money gross_tax(PlayerId id, std::uint32_t percent) const;
    CashObligation charge_landing(PlayerId id, std::optional<PlayerId> recipient,
                                  Money amount, PaymentCause cause);

    [[nodiscard]] PlayerState& mutable_player(PlayerId id);
    [[nodiscard]] DiceRoll take_roll(std::optional<DiceRoll> forced);
    [[nodiscard]] SpaceId jail_space() const;
    void require_current(PlayerId id, TurnPhase expected) const;
    void finish_move(bool extra_roll);
    void send_to_jail(PlayerState& player);
    void collect_fine(PlayerState& player);
    MovementResult move_forward(PlayerState& player, DiceRoll roll, bool extra_roll);
};

} // namespace property_game
