#pragma once
#include <SDL3/SDL.h>
#include "property_game/application.hpp"
#include <array>
#include <filesystem>
#include <string>
#include <string_view>

namespace retro {
enum class Command : std::size_t { advance,cancel,menu,new_game,load,save,save_as,quick_save,quick_load,fullscreen,help,pause,fast_mode,count };
inline constexpr auto command_count=static_cast<std::size_t>(Command::count);
struct Chord {
    SDL_Keycode key{};
    unsigned modifiers{};
    bool operator==(const Chord&) const =default;
};
std::array<Chord,command_count> default_shortcuts();
std::string_view command_name(Command command);
Chord chord(const SDL_KeyboardEvent& event);
std::string chord_name(Chord shortcut);
struct Settings {
    int width{1280}, height{768}, x{0}, y{0}, scale{100};
    bool positioned{}, fullscreen{}, maximized{}, pinned_menu{};
    bool autosave{true};
    bool automatic_updates{true};
    property_game::app::Preferences gameplay{property_game::app::Speed::normal,true,true,1000,true,true,1000};
    std::array<Chord,command_count> shortcuts{default_shortcuts()};
    bool bind(Command command,Chord shortcut);
    // Returns true when the current geometry is safe to save as the normal window.
    bool remember_window_mode(SDL_WindowFlags flags);
};
Settings load_settings(const std::filesystem::path& path);
bool save_settings(const std::filesystem::path& path,const Settings& settings);
} // namespace retro
