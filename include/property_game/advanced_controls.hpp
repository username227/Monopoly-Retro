#pragma once

#include "property_game/dice.hpp"
#include "property_game/statistics.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace property_game {

enum class LuckDirection { normal, lucky, unlucky };

// Luck is exposed as one signed percentage. Direction/magnitude and the two
// reserved legacy fields retain the existing native serialization layout.
struct AdvancedPlayerSettings {
    bool never_sell{};
    std::uint32_t sell_willingness{100};
    LuckDirection luck_direction{LuckDirection::normal};
    std::uint32_t luck_probability{};
    std::optional<std::uint64_t> luck_activations_remaining;
    std::uint32_t luck_candidates{3};
    std::uint32_t observant{};
    std::uint32_t cheat_probability{};
    std::uint64_t cheats_left{3}; // legacy dormant value; enabled games use the configured setup budget
    std::uint32_t colour{}; // RGB 0xRRGGBB, presentation only
    bool stupid{};
    bool unmortgage{true};
    bool operator==(const AdvancedPlayerSettings&) const = default;
};

enum class AuditKind { advanced_edit, manual_intervention, automatic_intervention, rule_change, luck_intervention, cheating, controller_substitution };
struct AuditEntry {
    std::uint64_t sequence{};
    std::uint64_t completed_moves{};
    AuditKind kind{};
    std::optional<PlayerId> turn_player;
    std::optional<PlayerId> affected_player;
    std::string field;
    std::string before;
    std::string after;
    bool operator==(const AuditEntry&) const = default;
};

enum class StalemateKind { property_and_cash, cash_and_buildings };
struct StalemateNotice {
    std::uint64_t id{};
    StalemateKind kind{};
    bool manual{};
    std::uint32_t warning_seconds{10}; // UI hint; engine never sleeps
    bool operator==(const StalemateNotice&) const = default;
};
struct StalemateCounters {
    std::uint64_t first_moves{};
    bool first_initial_check_done{};
    std::uint64_t second_moves{};
    bool second_due{}; // evaluate after first decision at shared boundary
};

inline constexpr std::size_t diagnostic_capture_limit=4096;
inline constexpr std::size_t diagnostic_message_limit=1024;
inline constexpr char diagnostic_limit_notice[]="Diagnostic capture limit reached; further events are not retained.";

struct DiagnosticEvent {
    std::uint64_t completed_moves{};
    std::string message;
};

// Optional diagnostics are not the audit history. File IO happens explicitly
// after a committed engine command; the caller owns the append cursor.
struct DiagnosticWriteResult {
    std::size_t next_cursor{};
    std::optional<std::string> error;
};

} // namespace property_game
