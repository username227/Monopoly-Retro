#pragma once

#include "property_game/advanced_controls.hpp"
#include "property_game/board.hpp"

#include <string_view>
#include <vector>

namespace property_game {

enum class AiDifficulty { easy, normal, hard };

// Resolved identity and ordered interests. Difficulty can be edited independently
// at an authorized safe boundary. Other live policy values reside in the existing
// player settings, so advanced edits cannot create a second policy.
struct AiPersonality {
    std::string name;
    AiDifficulty difficulty{AiDifficulty::normal};
    std::vector<GroupId> preferences;
    bool operator==(const AiPersonality&) const = default;
};

struct AiProfile {
    AiPersonality personality;
    AdvancedPlayerSettings settings;
    bool operator==(const AiProfile&) const = default;
};

[[nodiscard]] std::vector<GroupId> default_ai_preferences();
void validate_ai_personality(const AiPersonality& personality);
void validate_ai_profile(const AiProfile& profile);
[[nodiscard]] int signed_luck(const AdvancedPlayerSettings& settings) noexcept;
[[nodiscard]] AiProfile make_random_ai_profile(std::uint64_t seed,
    AiDifficulty difficulty = AiDifficulty::normal);
// Stable IDs: easy, normal, hard, stupid. Existing opaque legacy IDs retain
// their label and receive neutral normal preferences/settings.
[[nodiscard]] AiProfile make_predefined_ai_profile(std::string_view id);

} // namespace property_game
