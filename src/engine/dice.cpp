#include "property_game/dice.hpp"

#include <stdexcept>

namespace property_game {

void validate_roll(DiceRoll roll, std::uint32_t sides) {
    if (sides < 2 || sides > 20 || roll.first == 0 || roll.second == 0 ||
        roll.first > sides || roll.second > sides) {
        throw std::invalid_argument("Dice faces must be within the configured range");
    }
}

std::uint64_t DiceGenerator::next() noexcept {
    // SplitMix64, with a single explicit state for reproducible replay.
    state_ += UINT64_C(0x9e3779b97f4a7c15);
    auto z = state_;
    z = (z ^ (z >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27U)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31U);
}

std::uint32_t DiceGenerator::face(std::uint32_t sides) noexcept {
    const auto bound = static_cast<std::uint64_t>(sides);
    const auto threshold = (std::uint64_t{0} - bound) % bound;
    std::uint64_t sample;
    do {
        sample = next();
    } while (sample < threshold);
    return static_cast<std::uint32_t>(sample % bound) + 1U;
}

DiceRoll DiceGenerator::roll(std::uint32_t sides) {
    if (sides < 2 || sides > 20) {
        throw std::invalid_argument("Dice sides must be between 2 and 20");
    }
    return {face(sides), face(sides)};
}

} // namespace property_game
