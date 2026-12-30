#pragma once

#include "property_game/game_state.hpp"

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
    std::uint32_t development_capital, rival_development, counter_margin;
};

inline Strategy strategy(AiDifficulty difficulty,bool stupid=false) {
    if(difficulty!=AiDifficulty::easy && difficulty!=AiDifficulty::normal && difficulty!=AiDifficulty::hard)
        throw std::invalid_argument("Invalid AI difficulty");
    // The trait overrides strategic sophistication, not the saved difficulty
    // or live independent controls. Turning it off restores those choices.
    if(stupid) return {AiStyle::stupid,{100,100,0,0,0,25,5,10,0,0},
        2,2,0,0,0,0,0,0,0,45,96,0,0,0};
    switch(difficulty) {
    case AiDifficulty::easy: return {AiStyle::easy,{100,85,5,25,10,25,25,50,100,0},
        8,5,0,10,35,15,200,5,0,0,128,0,0,0};
    case AiDifficulty::normal: return {AiStyle::normal,{105,80,10,45,20,20,20,75,160,0},
        6,8,400,10,50,15,200,10,0,0,384,50,8,4};
    case AiDifficulty::hard: return {AiStyle::hard,{110,85,15,75,35,15,25,100,200,50},
        8,9,600,10,65,15,200,20,15,0,384,75,20,7};
    }
    throw std::invalid_argument("Invalid AI difficulty");
}
// Near a timed game's end, book wealth rather than long-term rent decides
// victory. This is an explicit public clock horizon, not a roll prediction.
inline bool short_wealth_horizon(const GameState& game) noexcept {
    return game.rules().victory_mode==VictoryMode::timed &&
        game.rules().time_limit_ms-game.timer().elapsed_ms<=120000U;
}
// Stupid mistakes prestige (and the promise of dice-multiplied utilities)
// for long-term value. No random draw or hidden penalty is involved.
inline std::uint32_t prestige(GroupId group) noexcept {
    switch(group) {
    case GroupId::brown: return 35;
    case GroupId::light_blue: return 55;
    case GroupId::pink: return 75;
    case GroupId::orange: return 70;
    case GroupId::red: return 100;
    case GroupId::yellow: return 125;
    case GroupId::green: return 155;
    case GroupId::dark_blue: return 175;
    case GroupId::railroad: return 55;
    case GroupId::utility: return 135;
    }
    return 100;
}
} // namespace property_game::detail
