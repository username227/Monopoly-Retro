#pragma once
#include <SDL3/SDL.h>
#include "property_game/application.hpp"
#include <array>
#include <string_view>

namespace retro {
enum class Cue : unsigned { dice, step, go, purchase, receive, pay, build, bid, gavel, jail, finish, count };
inline constexpr std::array<std::string_view,static_cast<unsigned>(Cue::count)> cue_names{
    "Dice", "Token steps", "Passing GO", "Purchases", "Receiving money", "Paying money",
    "Construction", "Auction bids", "Auction completion", "Jail", "Bankruptcy / victory"
};
class Effects {
public:
    Effects()=default;
    ~Effects();
    Effects(const Effects&)=delete;
    Effects& operator=(const Effects&)=delete;
    void play(Cue cue,const property_game::app::Preferences& settings,bool victory=false);
    void configure(const property_game::app::Preferences& settings);
private:
    SDL_AudioStream* stream_{};
    bool attempted_{};
    Uint64 go_priority_until_{};
    unsigned volume_{75},mask_{0x7ffU};
    bool enabled_{true};
};
} // namespace retro
