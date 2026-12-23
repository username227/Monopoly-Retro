#include "property_game/money.hpp"

#include <limits>
#include <stdexcept>

namespace property_game {

Money checked_add(Money lhs, Money rhs) {
    constexpr auto min = std::numeric_limits<Money>::min();
    constexpr auto max = std::numeric_limits<Money>::max();
    if ((rhs > 0 && lhs > max - rhs) ||
        (rhs < 0 && lhs < min - rhs)) {
        throw std::overflow_error("currency addition overflow");
    }
    return lhs + rhs;
}

Money checked_subtract(Money lhs, Money rhs) {
    constexpr auto min = std::numeric_limits<Money>::min();
    constexpr auto max = std::numeric_limits<Money>::max();
    // Avoid negating rhs: -INT64_MIN itself would overflow.
    if ((rhs > 0 && lhs < min + rhs) ||
        (rhs < 0 && lhs > max + rhs)) {
        throw std::overflow_error("currency subtraction overflow");
    }
    return lhs - rhs;
}

} // namespace property_game
