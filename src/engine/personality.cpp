#include "property_game/personality.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace property_game {

std::vector<GroupId> default_ai_preferences() {
    using G=GroupId;
    return {G::pink,G::yellow,G::green,G::railroad,G::utility,G::dark_blue,
            G::orange,G::red,G::light_blue,G::brown};
}

void validate_ai_personality(const AiPersonality& p) {
    if (p.name.empty() || p.name.size()>256U ||
        std::none_of(p.name.begin(),p.name.end(),[](char c){return c!=' ';}) ||
        std::any_of(p.name.begin(),p.name.end(),[](char c){return static_cast<unsigned char>(c)<32U || c==127;}) ||
        (p.difficulty!=AiDifficulty::easy && p.difficulty!=AiDifficulty::normal && p.difficulty!=AiDifficulty::hard))
        throw std::invalid_argument("Invalid AI personality name or difficulty");
    const auto groups=default_ai_preferences();
    std::vector<GroupId> seen;
    for(const auto group:p.preferences) {
        if(std::find(groups.begin(),groups.end(),group)==groups.end() ||
           std::find(seen.begin(),seen.end(),group)!=seen.end())
            throw std::invalid_argument("Invalid or repeated AI group preference");
        seen.push_back(group);
    }
}

void validate_ai_profile(const AiProfile& profile) {
    validate_ai_personality(profile.personality);
    const auto& s=profile.settings;
    if(s.sell_willingness>100U || s.luck_probability>100U || s.observant>100U ||
       s.cheat_probability>100U || s.colour>0xffffffU ||
       s.luck_candidates<1U || s.luck_candidates>20U ||
       (s.luck_direction!=LuckDirection::normal && s.luck_direction!=LuckDirection::lucky &&
        s.luck_direction!=LuckDirection::unlucky))
        throw std::invalid_argument("Invalid AI policy settings");
}

int signed_luck(const AdvancedPlayerSettings& s) noexcept {
    const auto magnitude=static_cast<int>(std::min(s.luck_probability,100U));
    if(s.luck_direction==LuckDirection::lucky) return magnitude;
    if(s.luck_direction==LuckDirection::unlucky) return -magnitude;
    return 0;
}

AiProfile make_random_ai_profile(std::uint64_t seed,AiDifficulty difficulty) {
    DiceGenerator rng(seed);
    AiProfile p{{"Random",difficulty,default_ai_preferences()},{}};
    auto& s=p.settings;
    s.stupid=rng.uniform_below(100U)==0U;
    if(rng.uniform_below(5U)==0U) {
        auto& groups=p.personality.preferences;
        for(auto n=groups.size();n>1U;--n)
            std::swap(groups[n-1U],groups[static_cast<std::size_t>(rng.uniform_below(n))]);
    }
    s.never_sell=rng.uniform_below(15U)==0U;
    s.sell_willingness=s.never_sell?0U:static_cast<std::uint32_t>(rng.uniform_below(101U));
    if(s.sell_willingness==0U) s.never_sell=true;
    s.unmortgage=rng.uniform_below(10U)!=0U;
    if(rng.uniform_below(20U)==0U) {
        s.luck_probability=static_cast<std::uint32_t>(rng.uniform_below(20U));
        if(s.luck_probability!=0U)
            s.luck_direction=rng.uniform_below(2U)==0U?LuckDirection::lucky:LuckDirection::unlucky;
    }
    if(s.stupid) {
        p.personality.name="Stupid";
        p.personality.preferences.clear();
    } else {
        s.observant=80U+static_cast<std::uint32_t>(rng.uniform_below(20U));
        s.cheat_probability=static_cast<std::uint32_t>(rng.uniform_below(10U));
    }
    validate_ai_profile(p);
    return p;
}

AiProfile make_predefined_ai_profile(std::string_view id) {
    AiProfile p{{std::string(id),AiDifficulty::normal,default_ai_preferences()},{}};
    if(id=="easy") {p.personality.name="Easy";p.personality.difficulty=AiDifficulty::easy;}
    else if(id=="normal") p.personality.name="Normal";
    else if(id=="hard") {p.personality.name="Hard";p.personality.difficulty=AiDifficulty::hard;}
    else if(id=="stupid") {
        p.personality.name="Stupid";
        p.personality.preferences.clear();
        p.settings.stupid=true;
    }
    validate_ai_profile(p);
    return p;
}

} // namespace property_game
