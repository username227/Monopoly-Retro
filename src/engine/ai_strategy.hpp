#pragma once

#include "property_game/personality.hpp"

#include <cstddef>
#include <stdexcept>

namespace property_game::detail {

// One source of truth for cross-policy strategy tuning. These are advisory
// coefficients, not game-rule values or random probabilities.
enum class AiStyle { easy, normal, hard, stupid };
struct AcquisitionWeights {
    std::uint32_t preferred_base, omitted_base, progress, complete, block;
    std::uint32_t reserve, peak, expected, yield, reachable_peak;
};
struct Strategy {
    AiStyle style;
    AcquisitionWeights acquisition;
    std::uint32_t build_threshold, redeem_threshold, debt_rent_weight;
    std::uint32_t trade_partial, trade_complete, trade_railroad, trade_rent;
    std::uint32_t rival_completion, rival_gain, adverse_trade_allowance;
    std::size_t voluntary_trade_previews;
};

inline Strategy strategy(AiDifficulty difficulty,bool stupid=false) {
    if(difficulty!=AiDifficulty::easy && difficulty!=AiDifficulty::normal && difficulty!=AiDifficulty::hard)
        throw std::invalid_argument("Invalid AI difficulty");
    // The trait overrides strategic sophistication, not the saved difficulty
    // or live independent controls. Turning it off restores those choices.
    if(stupid) return {AiStyle::stupid,{130,130,0,0,0,10,10,25,0,0},
        2,2,0,0,0,0,100,0,0,20,96};
    switch(difficulty) {
    case AiDifficulty::easy: return {AiStyle::easy,{105,85,5,25,10,25,25,50,100,0},
        8,5,0,10,35,15,200,5,0,0,128};
    case AiDifficulty::normal: return {AiStyle::normal,{100,75,10,50,20,50,50,100,200,0},
        10,7,400,10,50,15,200,10,0,0,384};
    case AiDifficulty::hard: return {AiStyle::hard,{100,70,15,70,35,75,75,150,300,100},
        12,9,600,10,65,15,200,20,15,0,384};
    }
    throw std::invalid_argument("Invalid AI difficulty");
}
} // namespace property_game::detail
