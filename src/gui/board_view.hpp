#pragma once
#include "retro_ui.hpp"
#include "property_game/application.hpp"
#include <array>
#include <optional>

namespace retro {
struct BoardLayout {
    SDL_FRect outer{}, interior{}, players{}, center{}, detail{};
    std::array<SDL_FRect,property_game::BoardDefinition::space_count> cells{};
};
BoardLayout board_layout(Canvas canvas);
std::vector<std::string> wrap_words(std::string_view text,std::size_t columns);
void fit_text(Ui& ui,SDL_FRect rect,std::string_view value,SDL_Color color=ink,bool centered=false);
// Returns false if a long custom card needs the normal scrollable fallback.
bool fit_card_text(Ui& ui,SDL_FRect rect,std::string_view value,SDL_Color color);
struct Appearance {
    std::array<std::size_t,6> colors{0,1,2,3,4,5},shapes{0,1,2,3,4,5};
};
SDL_Color player_color(std::size_t seat);
SDL_Color player_color(std::size_t seat,const Appearance& appearance);
SDL_Color group_color(property_game::GroupId group);
// Pack upright board tokens within the reserved region, including shared spaces.
std::vector<SDL_FRect> board_token_slots(SDL_FRect area,std::size_t count);
void token(Ui& ui,SDL_FRect rect,std::size_t seat,bool jailed=false,const Appearance& appearance={});
void draw_die(Ui& ui,SDL_FRect rect,std::uint32_t value,std::optional<SDL_Color> edge={});
std::vector<std::string> deed_details(const property_game::GameState& game,property_game::SpaceId id);
std::vector<std::string> portfolio_details(const property_game::GameState& game,property_game::PlayerId id,property_game::Money withheld=0);
struct HoldingSummary {std::size_t deeds{},mortgaged{},houses{},hotels{};};
HoldingSummary holdings(const property_game::GameState& game,property_game::PlayerId id);
std::optional<property_game::SpaceId> draw_board(Ui& ui,const BoardLayout& layout,
    const property_game::GameState& game,std::optional<property_game::SpaceId> selected,
    std::optional<property_game::app::TokenPosition> moving={},const Appearance& appearance={});
std::optional<property_game::PlayerId> draw_players(Ui& ui,SDL_FRect rect,
    const property_game::GameState& game,const Appearance& appearance={},
    std::optional<property_game::app::GoCredit> pending_go={},
    std::optional<property_game::app::GoCredit> go_bill={});
std::vector<std::string> wrap_lines(const std::vector<std::string>& lines,float width);
} // namespace retro
