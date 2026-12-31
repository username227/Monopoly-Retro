#pragma once
#include <SDL3/SDL.h>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace retro {
inline constexpr SDL_Color background{0,0,0,255}, panel{12,17,23,255},
    border{111,125,139,255}, ink{230,230,224,255}, muted{137,145,153,255},
    accent{114,220,185,255}, focus_color{255,211,117,255};

// The perimeter and in-game dialogs retain the original dark palette. The
// gameplay information panels and New Game pages use the light palette.
struct Palette {
    SDL_Color surface, control, border, ink, muted, accent, focus, selected_ink, text_selection;
};
inline constexpr Palette dark_palette{background,panel,border,ink,muted,accent,focus_color,
    background,{43,79,121,255}};
inline constexpr Palette center_palette{{255,255,255,255},{242,244,246,255},{169,181,192,255},
    {0,0,0,255},{65,69,74,255},{12,94,80,255},{173,118,16,255},{0,0,0,255},{182,210,237,255}};
inline constexpr Palette chance_palette{{247,157,56,255},{255,187,105,255},{120,67,19,255},
    {20,15,10,255},{92,54,25,255},{96,48,10,255},{40,25,10,255},{20,15,10,255},{255,217,161,255}};
inline constexpr Palette chest_palette{{249,218,69,255},{255,237,132,255},{115,88,13,255},
    {20,15,10,255},{87,67,22,255},{95,68,7,255},{40,29,7,255},{20,15,10,255},{255,244,187,255}};
enum class PaletteMode { dark, light_center, chance_card, chest_card };


void require(bool ok);
bool contains(SDL_FRect rect, float x, float y);
struct Canvas { int width, height; };
Canvas logical_canvas(int width, int height, int scale_percent);

// Immediate-mode controls with stable IDs. One event is consumed at most once;
// focus order is derived from the last rendered screen.
class Ui {
public:
    explicit Ui(SDL_Renderer* renderer): renderer_(renderer) {}
    void begin(const SDL_Event* event = nullptr);
    void end();
    void reset_focus();
    bool dismiss_dropdown();
    void set_focus(std::string_view id) { focus_=id; }
    void interactive(bool value) { interactive_=value; }
    void clear();
    void set_palette(PaletteMode mode) { palette_mode_=mode; }
    [[nodiscard]] const Palette& colors() const {
        switch(palette_mode_) {
        case PaletteMode::light_center:return center_palette;
        case PaletteMode::chance_card:return chance_palette;
        case PaletteMode::chest_card:return chest_palette;
        case PaletteMode::dark:return dark_palette;
        }
        return dark_palette;
    }
    void fill(SDL_FRect rect, SDL_Color color);
    void outline(SDL_FRect rect, SDL_Color color);
    void outline(SDL_FRect rect) { outline(rect,colors().border); }
    void text(float x,float y,std::string_view value,SDL_Color color,int max_chars=0);
    void text(float x,float y,std::string_view value) { text(x,y,value,colors().ink); }
    void text_scaled(float x,float y,std::string_view value,SDL_Color color,float scale);
    // Custom-rendered controls use the same event consumption/focus system.
    bool hit(std::string_view id,SDL_FRect rect,std::string_view help={});
    void dialog(SDL_FRect rect,std::string_view title);
    bool button(std::string_view id,SDL_FRect rect,std::string_view label,
                bool enabled=true,std::string_view help={});
    bool checkbox(std::string_view id,SDL_FRect rect,std::string_view label,bool& value);
    bool list(std::string_view id,SDL_FRect rect,const std::vector<std::string>& items,
              std::size_t& selected,std::size_t& offset,bool* activated=nullptr,const std::vector<bool>* enabled=nullptr);
    bool dropdown(std::string_view id,SDL_FRect rect,const std::vector<std::string>& items,
                  std::size_t& selected);
    bool entry(std::string_view id,SDL_FRect rect,std::string& value,std::size_t maximum=32,
               std::string_view help={});
    bool cycle(std::string_view id,SDL_FRect rect,const std::vector<std::string>& items,
               std::size_t& selected,bool enabled=true);
    bool numeric(std::string_view id,SDL_FRect rect,int& value,int minimum,int maximum,int step=1);
    void progress(SDL_FRect rect,float fraction);
    void scroll_panel(std::string_view id,SDL_FRect rect,const std::vector<std::string>& lines,
                      std::size_t& offset,bool centered=false);
    [[nodiscard]] std::string_view help() const { return help_; }
    [[nodiscard]] bool consumed() const { return consumed_; }
    [[nodiscard]] bool editing() const { return !edit_id_.empty() && focus_==edit_id_; }
    [[nodiscard]] bool has_focus(std::string_view id) const { return focus_==id; }
    [[nodiscard]] bool hovered(SDL_FRect rect) const { return interactive_ && contains(rect,mouse_x_,mouse_y_); }
private:
    bool target(std::string_view id,SDL_FRect rect,bool enabled,std::string_view help);
    bool click(SDL_FRect rect);
    bool key(SDL_Keycode code);
    bool focused(std::string_view id) const { return interactive_ && focus_==id; }
    void advance_focus(bool backwards);
    bool edit(std::string_view id,SDL_FRect rect,std::string& value,std::size_t maximum,bool pressed,bool digits_only=false);
    void clear_edit();
    void background_control(std::string_view id,SDL_FRect rect,bool enabled);
    SDL_Renderer* renderer_;
    PaletteMode palette_mode_{PaletteMode::dark};
    const SDL_Event* event_{};
    bool interactive_{true}, consumed_{};
    float mouse_x_{-1},mouse_y_{-1};
    std::string focus_, help_, dropdown_, numeric_id_, numeric_buffer_;
    std::string edit_id_, edit_snapshot_;
    std::size_t caret_{}, anchor_{}, scroll_{};
    bool dragging_{}, edit_seen_{};
    struct Popup {
        SDL_FRect rect{},anchor{};
        PaletteMode palette{};
        std::vector<std::string> items;
        std::size_t selected{};
    };
    std::optional<Popup> popup_;
    bool popup_seen_{},popup_pointer_{};
    std::vector<std::string> previous_, current_;
};
} // namespace retro
