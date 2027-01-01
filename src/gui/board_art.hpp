#pragma once

#include "board_view.hpp"

namespace retro {
enum class BoardArt { go, jail, visiting, go_to_jail, parking, chance, chest, railroad, electric, water, tax };
void draw_board_art(Ui& ui,SDL_FRect area,BoardArt art);
[[nodiscard]] std::optional<BoardArt> board_art(const property_game::SpaceDefinition& space);
[[nodiscard]] SDL_Color card_color(property_game::DeckKind deck);
[[nodiscard]] float deed_band_size(SDL_FRect cell,bool side);
[[nodiscard]] SDL_FRect deed_art_rect(const BoardLayout& layout,std::size_t position);
struct CornerLayout {SDL_FRect art{},label{},tokens{};};
[[nodiscard]] CornerLayout corner_layout(SDL_FRect cell);

struct JailLayout {
    SDL_FRect jailed{},visiting{},jail_label{},visiting_label{},art{},visiting_art{},jailed_tokens{},visiting_tokens{};
};
[[nodiscard]] JailLayout jail_layout(SDL_FRect cell);
struct CardLayout {
    SDL_FRect dialog{},header{},player{},art{},body{},acknowledge{};
};
[[nodiscard]] CardLayout card_layout(SDL_FRect interior);
}
