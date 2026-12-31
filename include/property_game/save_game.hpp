#pragma once

#include "property_game/game_state.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <vector>

namespace property_game {

class SaveError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Version 1: explicitly serialized fixed-width, little-endian fields, not
// object memory. All board/deck definitions are included. The integrity
// checksum detects accidental damage, not intentional editing.
inline constexpr std::uint64_t save_format_version = 14;
inline constexpr std::size_t maximum_save_bytes = 64U * 1024U * 1024U;
inline constexpr unsigned default_save_slots = 10;
using SaveBytes = std::vector<std::uint8_t>;

[[nodiscard]] SaveBytes serialize_game(const GameState& game);
[[nodiscard]] GameState deserialize_game(std::span<const std::uint8_t> bytes);

// Rename the fully written temporary file over the destination; no truncation
// of the previous save on failure. Load constructs a separate validated state;
// the caller replaces the live game only when this function succeeds.
void save_game(const GameState& game, const std::filesystem::path& file);
[[nodiscard]] GameState load_game(const std::filesystem::path& file);
[[nodiscard]] std::filesystem::path save_slot_path(const std::filesystem::path& directory, unsigned slot);

} // namespace property_game
