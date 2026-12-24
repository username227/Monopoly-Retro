#pragma once

#include <cstdint>

namespace property_game {

// Whole currency units. Negative values are valid for intermediate calculations;
// player cash and other domain balances are validated by the future game state.
using Money = std::int64_t;

struct RewardPayment {
    Money paid{};
    Money shortfall{};
    bool operator==(const RewardPayment&) const = default;
};

// Throws std::overflow_error if the exact result is not representable.
// No state mutation or silent wrapping is performed.
[[nodiscard]] Money checked_add(Money lhs, Money rhs);
[[nodiscard]] Money checked_subtract(Money lhs, Money rhs);

} // namespace property_game
