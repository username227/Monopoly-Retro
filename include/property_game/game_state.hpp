#pragma once

#include "property_game/board.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace property_game {

enum class PlayerId : std::uint8_t {};
enum class ControllerKind { human, random_ai, predefined_ai };
enum class TurnPhase { awaiting_start_order };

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
    // Starting-order rolls, decks and transactions are later checkpoints.
    GameState(BoardDefinition board, SetupRules rules, std::vector<PlayerSetup> players);

    [[nodiscard]] const BoardDefinition& board() const noexcept { return board_; }
    [[nodiscard]] const SetupRules& rules() const noexcept { return rules_; }
    [[nodiscard]] const std::vector<PlayerState>& players() const noexcept { return players_; }
    [[nodiscard]] const PlayerState& player(PlayerId id) const;
    [[nodiscard]] const PropertyState& property(SpaceId id) const;
    [[nodiscard]] const BankState& bank() const noexcept { return bank_; }
    [[nodiscard]] TurnPhase phase() const noexcept { return phase_; }
    [[nodiscard]] std::optional<PlayerId> current_player() const noexcept { return current_player_; }
    [[nodiscard]] std::uint64_t completed_moves() const noexcept { return completed_moves_; }

private:
    BoardDefinition board_;
    SetupRules rules_;
    std::vector<PlayerState> players_;
    std::array<std::optional<PropertyState>, BoardDefinition::space_count> properties_{};
    BankState bank_;
    TurnPhase phase_{TurnPhase::awaiting_start_order};
    std::optional<PlayerId> current_player_;
    std::uint64_t completed_moves_{};
};

} // namespace property_game
