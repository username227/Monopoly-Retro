#pragma once

#include "property_game/money.hpp"
#include <algorithm>
#include <optional>
#include <vector>

namespace property_game::detail {
// Exact fraction comparison, without multiplying wide monetary values or
// depending on floating-point rounding across compiler/platform combinations.
inline bool greater_ratio(Money a,Money b,Money c,Money d) {
    bool reverse=false;
    for(;;) {
        const auto q1=a/b,q2=c/d;
        if(q1!=q2) return reverse?q1<q2:q1>q2;
        const auto r1=a%b,r2=c%d;
        if(r1==0 || r2==0) return reverse?r1<r2:r1>r2;
        a=b;b=r1;c=d;d=r2;reverse=!reverse;
    }
}

// Exact subset feasibility for up to 28 mortgage advances with a finite
// reserve, via two bounded half-lists. Unlimited bank uses a capped sum.
inline bool mortgage_subset_can_cover(const std::vector<Money>& amounts, Money need,
                               std::optional<Money> reserve) {
    if (need <= 0) {
        return true;
    }
    if (!reserve) {
        for (const auto amount : amounts) {
            if (amount >= need) {
                return true;
            }
            need -= amount;
        }
        return false;
    }
    if (*reserve < need) {
        return false;
    }
    const auto sums = [&](std::size_t begin, std::size_t end) {
        std::vector<Money> result{0};
        for (auto i = begin; i < end; ++i) {
            const auto size = result.size();
            for (std::size_t j = 0; j < size; ++j) {
                if (amounts[i] <= *reserve - result[j]) {
                    result.push_back(result[j] + amounts[i]);
                }
            }
        }
        return result;
    };
    const auto middle = amounts.size() / 2;
    const auto left = sums(0, middle);
    auto right = sums(middle, amounts.size());
    std::sort(right.begin(), right.end());
    for (const auto amount : left) {
        const auto required = amount >= need ? 0 : need - amount;
        const auto candidate = std::lower_bound(right.begin(), right.end(), required);
        if (candidate != right.end() && *candidate <= *reserve - amount) {
            return true;
        }
    }
    return false;
}

} // namespace property_game::detail
