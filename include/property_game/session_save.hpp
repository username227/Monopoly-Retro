#pragma once
#include "property_game/save_game.hpp"
#include <array>

namespace property_game {
// Versioned graphical session envelope around a native engine save. No
// interface preferences, animation timers, or transient transaction drafts.
struct SessionPresentation {
    std::array<std::uint8_t,6> colors{0,1,2,3,4,5}, shapes{0,1,2,3,4,5};
    std::uint64_t elapsed_ms{};
    std::optional<std::uint64_t> competitive_elapsed_ms;
    bool victory_acknowledged{};
    std::optional<PlayerId> end_ack;
    bool operator==(const SessionPresentation&) const=default;
};
struct SavedSession {
    GameState game;
    SessionPresentation presentation;
};
void save_session(const SavedSession& session,const std::filesystem::path& file);
[[nodiscard]] SavedSession load_session(const std::filesystem::path& file);
} // namespace property_game
