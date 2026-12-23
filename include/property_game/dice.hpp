#pragma once

#include <cstdint>

namespace property_game {

struct DiceRoll {
    std::uint32_t first{};
    std::uint32_t second{};
    [[nodiscard]] constexpr std::uint32_t total() const noexcept { return first + second; }
    [[nodiscard]] constexpr bool doubles() const noexcept { return first == second; }
    bool operator==(const DiceRoll&) const = default;
};

void validate_roll(DiceRoll roll, std::uint32_t sides);
// Normal new games obtain a fresh seed; an explicit seed still replays exactly.
[[nodiscard]] std::uint64_t new_game_seed();

// Explicit, portable deterministic generator. Unsigned arithmetic intentionally
// wraps modulo 2^64; rejection sampling avoids modulo bias. Not cryptographic.
class DiceGenerator {
public:
    explicit DiceGenerator(std::uint64_t seed = 0) noexcept : state_(seed) {}
    [[nodiscard]] DiceRoll roll(std::uint32_t sides);
    [[nodiscard]] std::uint64_t uniform_below(std::uint64_t bound);
    [[nodiscard]] std::uint64_t state() const noexcept { return state_; }

private:
    [[nodiscard]] std::uint64_t next() noexcept;
    [[nodiscard]] std::uint32_t face(std::uint32_t sides) noexcept;
    std::uint64_t state_;
};

} // namespace property_game
