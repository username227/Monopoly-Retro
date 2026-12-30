#pragma once

#include "property_game/cards.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace property_game {

enum class MortgageTransferMode { historical_choice, immediate_redemption, defer };
enum class IncomeTaxMode { choice, flat, percentage, lower };
enum class UtilityRollMode { movement, fresh };
enum class TransactionTiming { before_roll, own_turn, between_and_own_turn };
enum class VictoryMode { last_survivor, first_bankruptcy, timed };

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
    bool require_complete_group{true};
    bool require_even_building{true};
    std::uint32_t houses_before_hotel{4}; // three in the short-game variant
    bool jailed_can_build_sell{true};
    bool jailed_can_mortgage_redeem{true};
    std::uint32_t mortgage_interest_percent{10};
    MortgageTransferMode mortgage_transfer_mode{MortgageTransferMode::historical_choice};
    bool jailed_can_trade{true};
    bool bankruptcy_auctions_enabled{true};
    bool continue_with_sole_survivor{false};
    bool advanced_controls_enabled{false}; // setup-only; no runtime setter
    bool first_stalemate_enabled{false};
    bool second_stalemate_enabled{false};
    bool diagnostic_log_enabled{false};
    DeckSetup chance_deck;
    DeckSetup community_chest_deck;
    std::optional<Money> free_parking_fixed_reward;
    bool free_parking_tax_jackpot{false};
    bool go_landing_bonus{false};
    std::optional<Money> snake_eyes_reward;
    std::uint32_t starting_deeds_per_player{};
    bool starting_deeds_paid{false};
    VictoryMode victory_mode{VictoryMode::last_survivor};
    std::uint64_t time_limit_ms{}; // positive only for timed mode
    bool speed_die_enabled{false};
    Money speed_die_extra_cash{1000};
    bool cheating_enabled{false}; // setup-only opt-in, at most one human seat
    TransactionTiming construction_timing{TransactionTiming::between_and_own_turn};
    TransactionTiming trade_timing{TransactionTiming::between_and_own_turn};
    std::uint64_t max_cheat_attempts{5}; // finite per-seat lifetime budget
};

// Compound setup helpers; their fields remain individually editable before start.
[[nodiscard]] SetupRules short_game_rules(SetupRules base = {});
[[nodiscard]] SetupRules timed_game_rules(std::uint64_t limit_ms, SetupRules base = {});
void validate_starting_distribution(const BoardDefinition& board, const SetupRules& rules,
                                    std::size_t player_count);

// A convenience control over the existing independent jail permissions.
// Mixed is a display state, not an additional stored setting.
enum class JailPermissionsState { all_allowed, all_denied, mixed };
[[nodiscard]] JailPermissionsState jail_permissions_state(const SetupRules& rules) noexcept;
void set_all_jail_permissions(SetupRules& rules, bool allowed) noexcept;

struct EffectiveTaxRules {
    Money income_flat{};
    std::uint32_t income_percent{};
    Money luxury_tax{};
    bool operator==(const EffectiveTaxRules&) const = default;
};
// Resolves setup values against the selected board independently of player wealth.
[[nodiscard]] EffectiveTaxRules effective_tax_rules(const SetupRules& rules,
                                                     const TaxDefaults& defaults) noexcept;

inline constexpr std::size_t minimum_game_players = 2;
inline constexpr std::size_t maximum_game_players = 6;

// Configuration validation is independent of the live game. The scalar
// validator deliberately does not assume a new game: an opted-in advanced
// edit can change an existing bank budget below the original starting total.
void validate_rule_values(const SetupRules& rules);

[[nodiscard]] Money effective_starting_cash(const SetupRules& rules);

struct InitialFunding {
    Money distributed_cash{};
    std::optional<Money> bank_reserve;
    bool operator==(const InitialFunding&) const = default;
};
[[nodiscard]] InitialFunding initial_funding(const SetupRules& rules, std::size_t player_count);
// Full preflight for a rule editor before creating a game. Validates custom
// deck targets against the selected board without consuming any live RNG.
[[nodiscard]] InitialFunding validate_new_game_rules(const BoardDefinition& board,
    const SetupRules& rules, std::size_t player_count);

// Stable identifiers, not translated labels or positional menu indexes.
// The live rule transaction service enforces safe boundaries, state checks,
// audit history and setup locks using these stable identifiers.
enum class RuleId {
    starting_cash,
    go_salary,
    jail_fine,
    jail_attempt_limit,
    dice_sides,
    house_limit,
    hotel_limit,
    bank_budget,
    auctions_enabled,
    auction_opening,
    auction_increment,
    first_circuit_required,
    jailed_can_auction,
    jailed_receive_rent,
    group_bonus_includes_mortgages,
    utility_roll_mode,
    income_tax_mode,
    income_flat,
    income_percent,
    modern_luxury_tax,
    luxury_tax,
    require_complete_group,
    require_even_building,
    houses_before_hotel,
    jailed_can_build_sell,
    jailed_can_mortgage_redeem,
    mortgage_interest_percent,
    mortgage_transfer_mode,
    jailed_can_trade,
    bankruptcy_auctions_enabled,
    continue_with_sole_survivor,
    advanced_controls_enabled,
    first_stalemate_enabled,
    second_stalemate_enabled,
    diagnostic_log_enabled,
    chance_deck,
    community_chest_deck,
    free_parking_fixed_reward,
    free_parking_tax_jackpot,
    go_landing_bonus,
    snake_eyes_reward,
    starting_deeds_per_player,
    starting_deeds_paid,
    victory_mode,
    time_limit_ms,
    speed_die_enabled,
    speed_die_extra_cash,
    cheating_enabled,
    max_cheat_attempts,
    construction_timing,
    trade_timing,
    count
};
enum class RuleChangePolicy {
    setup_only, prospective, state_validated, advanced_only
};
struct RuleDescriptor {
    RuleId id{};
    std::string_view key;
    RuleChangePolicy policy{};
};
[[nodiscard]] std::span<const RuleDescriptor> rule_catalog() noexcept;
[[nodiscard]] std::vector<RuleId> changed_rules(const SetupRules& before, const SetupRules& after);
struct RuleValueChange {
    RuleId id{};
    std::string before;
    std::string after;
    bool operator==(const RuleValueChange&) const = default;
};
[[nodiscard]] std::vector<RuleValueChange> describe_rule_changes(const SetupRules& before, const SetupRules& after);

} // namespace property_game
