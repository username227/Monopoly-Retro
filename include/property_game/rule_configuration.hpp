#pragma once

#include "property_game/save_game.hpp"

namespace property_game {

enum class RulePreset { historical, modern, legacy_inspired, popular_house_rules, short_game, timed_game, speed_die };
struct RulePresetDescriptor {
    RulePreset id{};
    std::string_view name;
};
struct RuleConfiguration {
    std::string name;
    SetupRules rules;
};
inline constexpr std::uint64_t rule_configuration_version = 1;
inline constexpr std::uint64_t default_timed_game_ms = 60U * 60U * 1000U;
[[nodiscard]] std::span<const RulePresetDescriptor> rule_presets() noexcept;
[[nodiscard]] RuleConfiguration make_rule_preset(RulePreset preset,
    std::uint64_t timed_limit_ms = default_timed_game_ms);

// A configuration is a named independent snapshot, not a saved session.
// Full board/player-count validation belongs to validate_new_game_rules.
void validate_rule_configuration(const RuleConfiguration& configuration);
[[nodiscard]] SaveBytes serialize_rule_configuration(const RuleConfiguration& configuration);
[[nodiscard]] RuleConfiguration deserialize_rule_configuration(std::span<const std::uint8_t> bytes);
void save_rule_configuration(const RuleConfiguration& configuration, const std::filesystem::path& file);
[[nodiscard]] RuleConfiguration load_rule_configuration(const std::filesystem::path& file);

} // namespace property_game
