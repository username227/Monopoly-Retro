#include "property_game/application.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "retro_ui.hpp"
#include "preferences.hpp"
#include "board_view.hpp"
#include "property_game/save_game.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <cmath>
#include <optional>
#include <vector>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace property_game;
using namespace property_game::app;
using D = DecisionKind;

const char* action_name(D action) {
    switch (action) {
    case D::roll_order: return "Roll for order";
    case D::roll_movement: return "Roll dice";
    case D::choose_speed_destination: return "Choose destination";
    case D::resolve_space: return "Continue";
    case D::draw_card: return "Draw card";
    case D::resolve_owned: return "Resolve rent";
    case D::decline_purchase: return "Decline / auction";
    case D::purchase: return "Purchase";
    case D::tax_flat: return "Pay flat tax";
    case D::tax_percentage: return "Pay percentage tax";
    case D::resolve_tax: return "Pay tax";
    case D::card_pay: return "Pay card";
    case D::card_draw_chance: return "Draw Chance";
    case D::auction_pass: case D::building_pass: return "Pass";
    case D::auction_minimum_bid: case D::building_minimum_bid: return "Minimum bid";
    case D::trade_accept: return "Accept offer";
    case D::trade_reject: return "Reject offer";
    case D::debt_pay: return "Pay debt";
    case D::bankruptcy: return "Declare bankruptcy";
    case D::debt_liquidate: return "Liquidate buildings";
    case D::debt_mortgage: return "Mortgage";
    case D::mortgage_retain_all: return "Retain mortgages";
    case D::intervention_accept: return "Accept intervention";
    case D::intervention_cancel: return "Decline intervention";
    case D::build: return "Build";
    case D::redeem: return "Redeem";
    case D::funded_build: return "Mortgage and build";
    case D::debt_sell: return "Sell building";
    case D::trade_propose: case D::trade_counter: return "Trade";
    case D::attempt_rent_cheat: return "Attempt rent evasion";
    case D::challenge_rent_cheat: return "Resolve rent";
    case D::use_jail_card: return "Use jail card";
    case D::pay_jail_fine: return "Pay jail fine";
    case D::continue_turn: return "Continue turn";
    }
    return "Action";
}

using retro::require;
GameState demo_game() {
    GameState game(make_us_board(), {},
        {{"Local player", ControllerKind::human, {}},
         {"Computer", ControllerKind::predefined_ai, "normal"}});
    game.enable_transaction_windows();
    return game;
}

using retro::Command;
using retro::Settings;
using retro::Ui;
struct MenuItem { std::string_view label; std::string_view later; std::optional<Command> command{}; };
struct Menu { std::string_view label; std::vector<MenuItem> items; };
const std::array<Menu,7> menus{{
    {"Game",{{"New demo",{},Command::new_game},{"Continue",{}},{"Load","5.13",Command::load},
        {"Save","5.13",Command::save},{"Save As","5.13",Command::save_as},{"Quit",{}}}},
    {"Rules",{{"Current rules","5.4"},{"Rule configuration","5.4"},{"Presets","5.4"},{"Advanced Game Controls","5.4"}}},
    {"Players",{{"Profiles","5.11"},{"Portfolios",{}},{"AI configuration","5.4"},{"Controller substitution","5.11"}}},
    {"Property",{{"Construction","5.6"},{"Mortgages","5.6"},{"Trading","5.7"},{"Property information",{}}}},
    {"Statistics",{{"Current game","5.14"},{"Historical statistics","5.14"},{"Game history","5.14"}}},
    {"Options",{{"Display",{}},{"Sound",{}},{"Animations",{}},{"Pacing",{}},{"Shortcuts",{}}}},
    {"Help",{{"Rules","5.4"},{"Controls",{},Command::help},{"Cheating mechanics","5.10"},{"About",{}}}}
}};
enum class Modal { none,display,sound,animation,pacing,shortcuts,help,about,notice,portfolio };
struct Shell {
    SDL_Window* window;
    SDL_Renderer* renderer;
    Ui ui;
    Settings settings;
    Controller controller;
    retro::Canvas canvas{800,600};
    std::string message{"New demo game"}, notice, binding_status;
    std::optional<DiceRoll> dice;
    std::optional<SpaceId> selected_space;
    std::optional<PlayerId> portfolio_player;
    std::vector<std::string> game_log{"New demo game"};
    std::size_t detail_offset{},log_offset{},portfolio_offset{};
    bool log_follow{true};
    std::size_t selection{}, action_offset{}, help_offset{}, shortcut_index{}, shortcut_offset{};
    std::optional<std::size_t> open_menu;
    std::size_t menu_row{};
    bool menu_key{}, top_hover{}, paused{}, running{true}, capture{};
    Modal modal{Modal::none};
    std::vector<DecisionAction> actions;
    Shell(SDL_Window* w,SDL_Renderer* r,Settings s):
        window(w),renderer(r),ui(r),settings(std::move(s)),controller(demo_game(),settings.gameplay) {}
    void resize() {
        int w{},h{};require(SDL_GetRenderOutputSize(renderer,&w,&h));
        if(w<=0 || h<=0) return;
        canvas=retro::logical_canvas(w,h,settings.scale);
        require(SDL_SetRenderLogicalPresentation(renderer,canvas.width,canvas.height,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    }
    void window_state() {
        const auto flags=SDL_GetWindowFlags(window);
        if((flags&SDL_WINDOW_FULLSCREEN)!=0 || (flags&SDL_WINDOW_MINIMIZED)!=0 || (flags&SDL_WINDOW_MAXIMIZED)!=0) return;
        int w{},h{};if(SDL_GetWindowSize(window,&w,&h)) {settings.width=w;settings.height=h;}
        int x{},y{};if(SDL_GetWindowPosition(window,&x,&y)) {settings.x=x;settings.y=y;settings.positioned=true;}
    }
    void set_fullscreen() {
        if(!settings.fullscreen) window_state();
        if(SDL_SetWindowFullscreen(window,!settings.fullscreen)) settings.fullscreen=!settings.fullscreen;
        else {notice=SDL_GetError();show(Modal::notice);}
    }
    void show(Modal m) {
        modal=m;open_menu.reset();menu_key=false;capture=false;ui.reset_focus();help_offset=0;
    }
    void close() {
        if(modal!=Modal::none) show(Modal::none);
        else {open_menu.reset();menu_key=false;ui.reset_focus();}
    }
    void restart() {
        controller.replace_game(demo_game());message="New demo game";dice.reset();selected_space.reset();portfolio_player.reset();
        game_log={"New demo game"};detail_offset=log_offset=portfolio_offset=0;log_follow=true;
        selection=action_offset=0;actions.clear();paused=false;close();
    }
    void dispatch(bool safe) {
        if(!controller.ready()) {controller.skip_delay();return;}
        if(actions.empty()) return;
        auto index=std::min(selection,actions.size()-1);
        if(safe) {
            const auto found=std::find_if(actions.begin(),actions.end(),[](const auto& a) {
                return a.kind==D::roll_order||a.kind==D::roll_movement||a.kind==D::continue_turn||
                    a.kind==D::resolve_owned||a.kind==D::resolve_space||a.kind==D::draw_card||
                    a.kind==D::resolve_tax||a.kind==D::debt_pay;
            });
            if(found==actions.end()) return;
            index=static_cast<std::size_t>(found-actions.begin());
        }
        const auto context=decision_context(controller.game());
        if(context&&controller.submit(*context,actions[index])) actions.clear();
    }
    void command(Command c) {
        switch(c) {
        case Command::advance: if(modal==Modal::none&&!open_menu) dispatch(true);break;
        case Command::cancel: close();break;
        case Command::menu:
            if(modal==Modal::none) {menu_key=!menu_key;open_menu=menu_key?std::optional<std::size_t>{0}:std::nullopt;menu_row=0;ui.reset_focus();if(open_menu) ui.set_focus("menu-item0");}
            break;
        case Command::new_game: restart();break;
        case Command::fullscreen: set_fullscreen();break;
        case Command::help: show(Modal::help);break;
        case Command::pause: paused=!paused;break;
        case Command::load:case Command::save:case Command::save_as:case Command::quick_save:case Command::quick_load:
            notice="Save management will be available in checkpoint 5.13.";show(Modal::notice);break;
        case Command::count: break;
        }
    }
    void menu_action(std::size_t menu,std::size_t row) {
        const auto& item=menus[menu].items[row];
        close();
        if(!item.later.empty()) {notice=std::string(item.label)+" is planned for checkpoint "+std::string(item.later)+".";show(Modal::notice);}
        else if(item.command) command(*item.command);
        else if(menu==0 && row==5) running=false;
        else if(menu==2 && row==1) {
            portfolio_player=controller.game().current_player().value_or(controller.game().players().front().id);
            portfolio_offset=0;show(Modal::portfolio);
        } else if(menu==3 && row==3) ui.set_focus("deed-info");
        else if(menu==5) {
            constexpr std::array options{Modal::display,Modal::sound,Modal::animation,Modal::pacing,Modal::shortcuts};
            show(options[row]);
        } else if(menu==6 && row==3) show(Modal::about);
    }
    bool keyboard(const SDL_KeyboardEvent& e) {
        if(e.repeat) return true;
        if(capture) {
            const auto c=retro::chord(e);
            if(shortcut_index!=static_cast<std::size_t>(Command::cancel) &&
                c==settings.shortcuts[static_cast<std::size_t>(Command::cancel)]) {capture=false;binding_status="Shortcut change cancelled";return true;}
            if(settings.bind(static_cast<Command>(shortcut_index),c)) {binding_status="Shortcut updated";capture=false;}
            else {binding_status="Unavailable or already assigned; try another key";}
            return true;
        }
        const auto c=retro::chord(e);
        const auto matches=[&](Command cmd){return c==settings.shortcuts[static_cast<std::size_t>(cmd)];};
        if(matches(Command::cancel)) {close();return true;}
        if(matches(Command::fullscreen)) {set_fullscreen();return true;}
        if(matches(Command::menu)) {command(Command::menu);return true;}
        if(modal!=Modal::none) return false;
        if(open_menu) {
            auto m=*open_menu;
            if(e.key==SDLK_LEFT||e.key==SDLK_RIGHT) {
                open_menu=(m+(e.key==SDLK_LEFT?menus.size()-1:1))%menus.size();menu_row=0;ui.set_focus("menu-item0");return true;
            }
            const auto count=menus[m].items.size();
            for(std::size_t i=0;i<count;++i) if(ui.has_focus("menu-item"+std::to_string(i))) menu_row=i;
            if(e.key==SDLK_UP) menu_row=(menu_row+count-1)%count;
            else if(e.key==SDLK_DOWN) menu_row=(menu_row+1)%count;
            else if(e.key==SDLK_RETURN) {
                for(std::size_t i=0;i<menus.size();++i) if(ui.has_focus("menu"+std::to_string(i))) {
                    open_menu=i;menu_row=0;ui.set_focus("menu-item0");return true;
                }
                menu_action(m,menu_row);return true;
            } else return false;
            ui.set_focus("menu-item"+std::to_string(menu_row));
            return true;
        }
        if(e.key==SDLK_RETURN && ui.has_focus("actions")) {dispatch(false);return true;}
        for(std::size_t i=0;i<settings.shortcuts.size();++i) if(c==settings.shortcuts[i]) {
            command(static_cast<Command>(i));return true;
        }
        return false;
    }
    void add_log(std::string line) {
        constexpr std::size_t limit=512;
        if(game_log.size()>=limit) {game_log.erase(game_log.begin());if(log_offset>0) --log_offset;}
        game_log.push_back(std::move(line));
    }
    void tick(std::uint64_t elapsed) {
        const bool had_actions=!actions.empty();
        if(!paused && modal==Modal::none && !open_menu) controller.update(elapsed);
        while(const auto event=controller.take_event()) {
            message=event->action?action_name(*event->action):"Game clock updated";
            std::string entry=event->actor?controller.game().player(*event->actor).setup.name+": ":"";
            entry+=message;
            if(event->dice) {dice=event->dice;entry+=" ("+std::to_string(dice->first)+" + "+std::to_string(dice->second)+")";}
            if(event->movement) {
                selected_space=event->movement->position;detail_offset=0;
                entry+=" -> "+controller.game().board().by_id(event->movement->position).name;
            }
            add_log(std::move(entry));
            for(const auto& after:event->after.players) {
                const auto before=std::find_if(event->before.players.begin(),event->before.players.end(),
                    [&](const auto& p){return p.id==after.id;});
                if(before!=event->before.players.end() && before->cash!=after.cash)
                    add_log(after.name+" cash: "+controller.game().board().currency()+std::to_string(after.cash));
            }
            selection=action_offset=0;
        }
        actions=controller.human_actions();
        if(selection>=actions.size()) selection=0;
        if(!had_actions&&!actions.empty()&&modal==Modal::none&&!open_menu) ui.set_focus("actions");
    }
    void draw_main() {
        const auto layout=retro::board_layout(canvas);
        const auto& game=controller.game();
        const auto r=layout.center;
        const float x=r.x+4,y=r.y+4,width=r.w-8;
        ui.outline(r);ui.text(x,y,"TURN",retro::accent);
        const float die=std::min({54.0F,width*0.39F,r.h*0.15F});
        const float gap=8;
        const float dice_left=x+(width-2*die-gap)/2;
        retro::draw_die(ui,{dice_left,y+14,die,die},dice?dice->first:0);
        retro::draw_die(ui,{dice_left+die+gap,y+14,die,die},dice?dice->second:0);
        retro::fit_text(ui,{x,y+16+die,width,13},
            std::to_string(game.completed_moves())+" moves",retro::muted,true);
        const auto context=decision_context(game);
        std::string current=controller.displayed_token()?"Moving...":game.phase()==TurnPhase::finished?"Game finished":
            game.phase()==TurnPhase::awaiting_rent_challenge?"Resolving rent...":
            context?"Decision: "+game.player(context->actor).setup.name:"Waiting...";
        const float action_y=y+die+48;
        retro::fit_text(ui,{x,y+die+30,width,16},current,retro::ink);
        std::vector<std::string> labels;
        for(const auto& a:actions) {
            std::string label=action_name(a.kind);
            if(a.space) label+=" "+game.board().by_id(*a.space).name;
            if(a.amount) label+=" "+std::to_string(*a.amount);
            labels.push_back(std::move(label));
        }
        const float action_height=std::clamp(r.h*0.20F,40.0F,112.0F);
        if(labels.empty()) retro::fit_text(ui,{x,action_y,width,action_height},message,retro::muted);
        else (void)ui.list("actions",{x,action_y,width,action_height},labels,selection,action_offset);
        const float buttons_y=action_y+3+action_height;
        const float half=(width-3)/2;
        if(ui.button("confirm",{x,buttons_y,half,22},"OK",!actions.empty(),"Confirm selected action")) dispatch(false);
        if(ui.button("advance",{x+half+3,buttons_y,half,22},"Next",!actions.empty()||!controller.ready(),"Safe ordinary progress (Space by default)")) dispatch(true);
        if(ui.button("pause",{x,buttons_y+25,width,20},paused?"Resume":"Pause")) paused=!paused;
        const float header=buttons_y+50;
        ui.text(x,header,"GAME LOG",retro::accent);
        const SDL_FRect log{x,header+12,width,std::max(17.0F,r.y+r.h-header-16)};
        const auto lines=retro::wrap_lines(game_log,log.w);
        const auto rows=static_cast<std::size_t>(std::max(1.0F,std::floor((log.h-4)/14)));
        if(log_follow) log_offset=lines.size()>rows?lines.size()-rows:0;
        ui.scroll_panel("game-log",log,lines,log_offset);
        log_follow=log_offset+rows>=lines.size();

        if(!selected_space) selected_space=game.board().at_position(0).id;
        if(const auto selected=retro::draw_board(ui,layout,game,selected_space,controller.displayed_token())) {
            selected_space=selected;detail_offset=0;
        }
        if(const auto player=retro::draw_players(ui,layout.players,game)) {
            portfolio_player=player;portfolio_offset=0;show(Modal::portfolio);
        }
        const auto d=layout.detail;
        ui.outline(d);ui.text(d.x+5,d.y+5,"PROPERTY",retro::accent);
        const auto& info=game.board().by_id(*selected_space);
        if(info.deed) ui.fill({d.x+4,d.y+17,d.w-8,5},retro::group_color(info.deed->group));
        const SDL_FRect details{d.x+3,d.y+25,d.w-6,d.h-28};
        ui.scroll_panel("deed-info",details,retro::wrap_lines(retro::deed_details(game,*selected_space),details.w),detail_offset);
        const float footer=static_cast<float>(canvas.height)-13;
        ui.text(8,footer,"Alt: menu   Space: advance   Click property/player to inspect",retro::muted,
            (canvas.width-16)/8);
    }
    void draw_menu() {
        const bool shown=settings.pinned_menu||top_hover||menu_key||open_menu.has_value();
        if(!shown||modal!=Modal::none) return;
        const float w=static_cast<float>(canvas.width);
        ui.fill({0,0,w,30},retro::panel);
        float x=5;
        std::array<float,menus.size()> starts{};
        for(std::size_t i=0;i<menus.size();++i) {
            starts[i]=x;
            const auto width=static_cast<float>(menus[i].label.size()*8+22);
            if(ui.button("menu"+std::to_string(i),{x,2,width,25},menus[i].label)) {
                if(open_menu==i) {open_menu.reset();menu_key=false;}
                else {open_menu=i;menu_row=0;ui.set_focus("menu-item0");}
            }
            x+=width+2;
        }
        if(!open_menu) return;
        const auto m=*open_menu;
        const auto& items=menus[m].items;
        const float width=300;
        const float left=std::min(starts[m],w-width-4);
        ui.fill({left,30,width,static_cast<float>(items.size())*27+4},retro::background);
        ui.outline({left,30,width,static_cast<float>(items.size())*27+4},retro::accent);
        for(std::size_t row=0;row<items.size();++row) {
            const auto& item=items[row];
            std::string label=ui.has_focus("menu-item"+std::to_string(row))?"> ":"  ";
            label+=item.label;
            if(!item.later.empty()) label+=" ["+std::string(item.later)+"]";
            if(ui.button("menu-item"+std::to_string(row),{left+2,32+static_cast<float>(row)*27,width-4,26},
                label,true,item.later.empty()?"":"Available in a later checkpoint")) {menu_action(m,row);break;}
        }
    }
    void draw_modal() {
        if(modal==Modal::none) return;
        const float w=static_cast<float>(canvas.width),h=static_cast<float>(canvas.height);
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r=modal==Modal::portfolio?
            SDL_FRect{area.x+6,area.y+6,area.w-12,area.h-12}:SDL_FRect{(w-552)/2,(h-390)/2,552,390};
        const float x=r.x+20,y=r.y+48;
        std::string title;
        switch(modal) {
        case Modal::display:title="Display";break;case Modal::sound:title="Sound";break;
        case Modal::animation:title="Animations";break;case Modal::pacing:title="Gameplay pacing";break;
        case Modal::shortcuts:title="Keyboard shortcuts";break;case Modal::help:title="Controls";break;
        case Modal::about:title="About";break;case Modal::notice:title="Not available yet";break;
        case Modal::portfolio:title="Player portfolio";break;
        case Modal::none:return;
        }
        ui.dialog(r,title);
        if(modal==Modal::portfolio && portfolio_player) {
            const auto lines=retro::portfolio_details(controller.game(),*portfolio_player);
            const SDL_FRect scroll{r.x+8,r.y+28,r.w-16,r.h-78};
            ui.scroll_panel("portfolio",scroll,retro::wrap_lines(lines,scroll.w),portfolio_offset);
        } else if(modal==Modal::display) {
            ui.text(x,y,"Interface scale (%)");
            (void)ui.numeric("scale",{x,y+20,170,28},settings.scale,75,125,5);
            (void)ui.checkbox("pin",{x,y+66,400,24},"Always show menu bar",settings.pinned_menu);
            if(ui.button("fullscreen",{x,y+104,240,30},settings.fullscreen?"Leave fullscreen":"Enter fullscreen")) set_fullscreen();
            ui.text(x,y+155,"Minimum window: 1024 x 768");
            ui.text(x,y+175,"Automatically adapts to widescreen and 4:3.");
            ui.text(x,y+195,"Window geometry and display settings are remembered.");
        } else if(modal==Modal::sound) {
            (void)ui.checkbox("sound",{x,y,490,24},"Enable sound effects",settings.gameplay.sound);
            ui.text(x,y+44,"Sound effects arrive in checkpoint 5.9.",retro::muted);
        } else if(modal==Modal::animation) {
            (void)ui.checkbox("animations",{x,y,480,24},"Enable presentation animations",settings.gameplay.animations);
            ui.text(x,y+44,"Token movement is optional; dice effects arrive in 5.9.",retro::muted);
        } else if(modal==Modal::pacing) {
            const std::vector<std::string> speeds{"Very fast","Fast","Normal","Slow","Very slow"};
            auto speed=static_cast<std::size_t>(settings.gameplay.speed);
            ui.text(x,y,"Presentation speed");
            if(ui.dropdown("speed",{x,y+24,248,30},speeds,speed)) settings.gameplay.speed=static_cast<Speed>(speed);
            ui.progress({x,y+180,248,16},static_cast<float>(speed+1)/5);
            ui.text(x,y+207,"Changes movement and presentation speed, not rules.",retro::muted);
        } else if(modal==Modal::shortcuts) {
            std::vector<std::string> rows;
            for(std::size_t i=0;i<retro::command_count;++i)
                rows.push_back(std::string(retro::command_name(static_cast<Command>(i)))+" : "+retro::chord_name(settings.shortcuts[i]));
            (void)ui.list("shortcut-list",{x,y,512,184},rows,shortcut_index,shortcut_offset);
            if(ui.button("rebind",{x,y+194,190,30},capture?"Press new shortcut":"Change shortcut")) {capture=true;binding_status="Press a key or key combination";}
            if(ui.button("defaults",{x+204,y+194,216,30},"Restore defaults")) {
                settings.shortcuts=retro::default_shortcuts();capture=false;binding_status="Default shortcuts restored";
            }
            ui.text(x,y+245,binding_status,retro::accent,62);
        } else if(modal==Modal::help) {
            std::vector<std::string> hints{"Keyboard and mouse controls","Tab / Shift+Tab: move focus","Enter: activate focused control","Up / Down: select list item","Mouse: select and click controls","Menu: Alt or move pointer to top edge",""};
            for(std::size_t i=0;i<retro::command_count;++i)
                hints.push_back(retro::chord_name(settings.shortcuts[i])+" : "+std::string(retro::command_name(static_cast<Command>(i))));
            ui.scroll_panel("help-text",{x,y,512,263},hints,help_offset);
        } else if(modal==Modal::about) {
            ui.text(x,y,"MONOPOLY - independent C++ game");
            ui.text(x,y+24,"SDL3 retro interface toolkit");
            ui.text(x,y+48,"Checkpoint 5.3 - board and player presentation.");
        } else ui.text(x,y,notice,retro::ink,63);
        if(ui.button("close-dialog",{r.x+r.w-120,r.y+r.h-43,100,30},"Close")) close();
        controller.set_preferences(settings.gameplay);
    }
    void draw(const SDL_Event* event=nullptr,bool present=true) {
        ui.begin(event);ui.clear();
        ui.interactive(modal==Modal::none && !open_menu && !(event && event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.y<30));
        draw_main();
        ui.interactive(modal==Modal::none);draw_menu();
        ui.interactive(true);draw_modal();
        if(!ui.help().empty()) {const float y=static_cast<float>(canvas.height)-15;ui.fill({0,y,static_cast<float>(canvas.width),15},retro::background);ui.text(8,y+2,ui.help(),retro::muted,(canvas.width-16)/8);}
        ui.end();
        if(present) require(SDL_RenderPresent(renderer));
    }
};
void check(bool condition,const char* failure) {
    if(!condition) throw std::runtime_error(failure);
}
void toolkit_smoke(Shell& shell) {
    auto& ui=shell.ui;
    const auto frame=[&](const SDL_Event* e,auto operation) {
        ui.begin(e);ui.clear();operation();ui.end();
    };
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=20;click.button.y=20;
    bool checked=false;
    frame(&click,[&] {check(ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Checkbox mouse input");});
    check(checked,"Checkbox state not changed");
    SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_RETURN;
    frame(&key,[&] {check(ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Checkbox keyboard input");});
    check(!checked,"Checkbox keyboard state not changed");
    key.key.repeat=true;
    frame(&key,[&] {check(!ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Repeated key activated control");});
    key.key.repeat=false;

    int number=100;
    frame(&click,[&] {(void)ui.numeric("number",{10,10,140,28},number,75,125,5);});
    for(const auto k:{SDLK_1,SDLK_1,SDLK_0,SDLK_RETURN}) {
        key.key.key=k;
        frame(&key,[&] {(void)ui.numeric("number",{10,10,140,28},number,75,125,5);});
    }
    check(number==110,"Numeric direct entry failed");
    std::size_t selected=0;
    const std::vector<std::string> choices{"One","Two","Three"};
    frame(&click,[&] {(void)ui.dropdown("test-dropdown",{10,10,140,28},choices,selected);});
    click.button.y=68;
    frame(&click,[&] {check(ui.dropdown("test-dropdown",{10,10,140,28},choices,selected),"Dropdown mouse selection");});
    check(selected==1,"Incorrect dropdown selection");
    std::size_t offset=0;
    key.key.key=SDLK_TAB;
    frame(nullptr,[&] {(void)ui.button("one",{10,10,140,28},"One");(void)ui.button("two",{10,42,140,28},"Two");});
    frame(&key,[&] {(void)ui.button("one",{10,10,140,28},"One");(void)ui.button("two",{10,42,140,28},"Two");});
    check(ui.has_focus("two"),"Tab focus traversal");
    key.key.key=SDLK_RETURN;
    frame(&key,[&] {check(!ui.button("one",{10,10,140,28},"One"),"Wrong button activated");
        check(ui.button("two",{10,42,140,28},"Two"),"Focused button not activated");});
    key.key.key=SDLK_END;
    click.button.y=20;
    frame(&click,[&] {(void)ui.list("list",{10,10,140,48},choices,selected,offset);});
    frame(&key,[&] {(void)ui.list("list",{10,10,140,48},choices,selected,offset);});
    check(selected==2 && offset==1,"List selection / scrolling failed");
    const auto four_three=retro::logical_canvas(1024,768,100);
    const auto widescreen=retro::logical_canvas(1920,1080,100);
    const auto large=retro::logical_canvas(1024,768,125);
    check(four_three.width==800&&four_three.height==600&&widescreen.width>widescreen.height&&
        large.width>=640&&large.height>=480,"Responsive logical geometry failed");

    Settings saved;saved.x=140;saved.y=80;saved.positioned=true;saved.width=1440;saved.height=900;
    saved.fullscreen=true;saved.pinned_menu=true;saved.scale=115;
    saved.gameplay.speed=Speed::slow;saved.gameplay.sound=false;saved.gameplay.animations=false;
    check(!saved.bind(Command::help,saved.shortcuts[static_cast<std::size_t>(Command::save)]),"Duplicate shortcut accepted");
    check(saved.bind(Command::help,{SDLK_F2,0}),"Valid shortcut rejected");
    const auto dir=std::filesystem::temp_directory_path()/("monopoly-ui-"+std::to_string(SDL_GetPerformanceCounter()));
    check(std::filesystem::create_directory(dir),"Cannot create temporary test directory");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{dir};
    const auto file=dir/"interface.cfg";
    check(retro::save_settings(file,saved),"Settings save failed");
    const auto restored=retro::load_settings(file);
    check(restored.x==140&&restored.y==80&&restored.positioned&&restored.width==1440&&restored.height==900&&
        restored.fullscreen&&restored.pinned_menu&&restored.scale==115&&restored.shortcuts==saved.shortcuts&&
        restored.gameplay.speed==Speed::slow&&!restored.gameplay.sound&&!restored.gameplay.animations,"Settings roundtrip failed");
    saved.scale=95;check(retro::save_settings(file,saved),"Settings replacement failed");
    check(retro::load_settings(file).scale==95,"Settings replacement not persisted");

    shell.close();shell.command(Command::menu);
    check(shell.open_menu==0,"Alt menu reveal failed");
    key.key.key=SDLK_RIGHT;
    check(shell.keyboard(key.key)&&shell.open_menu==1,"Keyboard menu navigation failed");
    key.key.key=SDLK_ESCAPE;
    check(shell.keyboard(key.key)&&!shell.open_menu,"Escape failed to dismiss menu");
    shell.show(Modal::shortcuts);shell.shortcut_index=static_cast<std::size_t>(Command::help);shell.capture=true;
    key.key.key=SDLK_F2;
    check(shell.keyboard(key.key)&&!shell.capture,"Shortcut capture failed");
    shell.close();
    check(shell.keyboard(key.key)&&shell.modal==Modal::help,"Remapped shortcut not routed");
    shell.close();shell.command(Command::pause);check(shell.paused,"Pause shortcut failed");
    shell.command(Command::pause);check(!shell.paused,"Resume shortcut failed");
}

void board_smoke(Shell& shell) {
    for(const retro::Canvas canvas: {retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600},retro::Canvas{1600,900}}) {
        const auto layout=retro::board_layout(canvas);
        check(layout.cells[0].x>layout.cells[10].x && layout.cells[0].y>layout.cells[20].y &&
            layout.cells[30].x>layout.cells[20].x,"Board orientation");
        for(std::size_t i=0;i<layout.cells.size();++i) {
            const auto a=layout.cells[i];
            check(a.w>0&&a.h>0&&a.x>=0&&a.y>=0&&a.x+a.w<=static_cast<float>(canvas.width)+0.01F&&
                a.y+a.h<=static_cast<float>(canvas.height)+0.01F,"Board cell outside canvas");
            for(std::size_t j=i+1;j<layout.cells.size();++j) {
                const auto b=layout.cells[j];
                const float overlap_x=std::min(a.x+a.w,b.x+b.w)-std::max(a.x,b.x);
                const float overlap_y=std::min(a.y+a.h,b.y+b.h)-std::max(a.y,b.y);
                check(overlap_x<0.01F||overlap_y<0.01F,"Overlapping board cells");
            }
        }
        check(layout.players.w>0&&layout.center.w>0&&layout.detail.w>0,"Missing inner panel");
        check(layout.players.x+layout.players.w<layout.center.x&&layout.center.x+layout.center.w<layout.detail.x,
            "Panel ordering");
    }
    using Id=PlayerId;
    const auto one=static_cast<Id>(1),two=static_cast<Id>(2),three=static_cast<Id>(3),
        four=static_cast<Id>(4),five=static_cast<Id>(5),six=static_cast<Id>(6);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.require_complete_group=false;
    rules.require_even_building=false;rules.income_tax_mode=IncomeTaxMode::choice;
    // Deliberately independent board IDs prove the perimeter uses positions.
    auto spaces=make_us_board().spaces();
    for(std::size_t i=0;i<spaces.size();++i) spaces[i].id=static_cast<SpaceId>(100U+i*3U);
    GameState game(BoardDefinition{"display-test",1,"$",spaces},rules,
        {{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}},{"Carol",ControllerKind::human,{}},
         {"Dan",ControllerKind::human,{}},{"Eve",ControllerKind::human,{}},{"Frank",ControllerKind::human,{}}},42);
    shell.close();shell.controller.replace_game(game);shell.selected_space.reset();shell.tick(0);shell.draw();
    // All six tokens occupy GO. A clicked cell must select its data ID and
    // clicking a player opens a read-only portfolio, without changing state.
    const auto original=serialize_game(shell.controller.game());
    const auto layout=retro::board_layout(shell.canvas);
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=layout.cells[1].x+layout.cells[1].w/2;
    click.button.y=layout.cells[1].y+layout.cells[1].h/2;
    shell.draw(&click);check(shell.selected_space==spaces[1].id,"Board click uses position, not ID");
    check(serialize_game(shell.controller.game())==original,"Property inspection mutated game");
    click.button.x=layout.players.x+layout.players.w/2;click.button.y=layout.players.y+25;
    shell.draw(&click);check(shell.modal==Modal::portfolio&&shell.portfolio_player==one,"Player portfolio click");
    check(serialize_game(shell.controller.game())==original,"Portfolio inspection mutated game");shell.close();

    const auto pos=[&](std::size_t i){return game.board().at_position(i).id;};
    game.roll_for_order(one,DiceRoll{5,6});game.roll_for_order(two,DiceRoll{4,6});
    game.roll_for_order(three,DiceRoll{4,5});game.roll_for_order(four,DiceRoll{3,5});
    game.roll_for_order(five,DiceRoll{3,4});game.roll_for_order(six,DiceRoll{2,4});
    const auto land=[&](Id id,std::size_t destination){
        game.advanced_relocate(id,pos((destination+37)%40));
        (void)game.roll_movement(id,DiceRoll{1,2});
        check(game.pending_landing()&&game.pending_landing()->space==pos(destination),"Fixture landing");
    };
    land(one,1);game.purchase_landing(one,game.preview_purchase(one));
    land(two,5);game.purchase_landing(two,game.preview_purchase(two));
    land(three,6);game.purchase_landing(three,game.preview_purchase(three));
    game.advanced_relocate(four,pos(27));
    check(game.roll_movement(four,DiceRoll{1,2}).outcome==MoveOutcome::sent_to_jail,"Go to Jail fixture");
    land(five,10);game.resolve_no_action_landing(five);
    land(six,4);
    check(game.player(four).jailed&&!game.player(five).jailed&&game.player(four).location==game.player(five).location,
        "Jail and visiting fixture");
    const auto hidden=retro::portfolio_details(game,six);
    check(std::find(hidden.begin(),hidden.end(),"Net worth: hidden")!=hidden.end()&&
        !visible_net_worth(game,six)&&visible_net_worth(game,one),"Tax privacy");
    shell.controller.replace_game(game);shell.tick(0);shell.draw();
    shell.portfolio_player=six;shell.show(Modal::portfolio);shell.draw();shell.close();
    (void)game.resolve_tax_landing(six,TaxChoice::flat);
    check(visible_net_worth(game,six).has_value(),"Net worth restored after tax choice");
    for(unsigned i=0;i<rules.houses_before_hotel+1;++i) game.build(one,pos(1),game.preview_build(one,pos(1)));
    land(one,20);game.resolve_no_action_landing(one);
    game.mortgage(two,pos(5));land(two,10);game.resolve_no_action_landing(two);
    for(unsigned i=0;i<2;++i) game.build(three,pos(6),game.preview_build(three,pos(6)));
    check(retro::holdings(game,one).hotels==1&&retro::holdings(game,two).mortgaged==1&&
        retro::holdings(game,three).houses==2,"Development and mortgage summaries");
    const auto deed=retro::deed_details(game,pos(5));
    check(std::find(deed.begin(),deed.end(),"MORTGAGED - no rent")!=deed.end(),"Mortgage detail");
    shell.controller.replace_game(game);shell.selected_space=pos(1);shell.detail_offset=0;shell.tick(0);shell.draw();
    const auto state=serialize_game(shell.controller.game());
    for(const auto dimensions:{retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600}}) {
        shell.canvas=dimensions;
        require(SDL_SetRenderLogicalPresentation(shell.renderer,dimensions.width,dimensions.height,SDL_LOGICAL_PRESENTATION_LETTERBOX));
        shell.draw();
    }
    check(serialize_game(shell.controller.game())==state,"Rendering altered engine state");
    shell.resize();shell.restart();
}

void movement_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    game.advanced_relocate(a,game.board().at_position(37).id);
    game.advanced_set_next_throw(a,DiceRoll{3,4});
    shell.restart();shell.controller.replace_game(game);
    shell.settings.gameplay={Speed::normal,true,true};shell.controller.set_preferences(shell.settings.gameplay);
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(37).id,"Movement start");
    shell.draw();
    shell.tick(199);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(37).id,"Movement dwell");
    shell.tick(1);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(38).id,"Movement step");
    const auto before=serialize_game(shell.controller.game());
    shell.paused=true;shell.tick(1000);shell.draw();
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(38).id,"Paused movement");
    shell.paused=false;shell.tick(1000);shell.draw();
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(3).id,"Movement crosses GO");
    shell.tick(200);shell.draw();
    check(!shell.controller.displayed_token()&&shell.controller.game().player(a).location==game.board().at_position(4).id,"Movement destination");
    check(serialize_game(shell.controller.game())==before,"Presentation altered engine state");
    shell.restart();
}

int run(bool smoke) {
    require(SDL_Init(SDL_INIT_VIDEO));
    struct Quit {~Quit(){SDL_Quit();}} quit;
    std::filesystem::path path;
    if(!smoke) {
        char* pref=SDL_GetPrefPath("Monopoly","Monopoly");
        if(pref) {std::u8string utf8;for(const char* p=pref;*p;++p) utf8.push_back(static_cast<char8_t>(*p));path=std::filesystem::path(utf8)/"interface.cfg";SDL_free(pref);}
    }
    auto settings=path.empty()?Settings{}:retro::load_settings(path);
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Monopoly",settings.width,settings.height,smoke?SDL_WINDOW_HIDDEN:
            SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY),SDL_DestroyWindow);
    require(window!=nullptr);
    require(SDL_SetWindowMinimumSize(window.get(),1024,768));
    if(!smoke && settings.positioned) {
        int count=0;
        SDL_DisplayID* displays=SDL_GetDisplays(&count);
        const SDL_Rect desired{settings.x,settings.y,settings.width,settings.height};
        bool visible=false;
        for(int i=0;displays && i<count;++i) {
            SDL_Rect bounds{},overlap{};
            if(SDL_GetDisplayUsableBounds(displays[i],&bounds) && SDL_GetRectIntersection(&bounds,&desired,&overlap) &&
                overlap.w>=100 && overlap.h>=100) {visible=true;break;}
        }
        SDL_free(displays);
        if(visible) (void)SDL_SetWindowPosition(window.get(),settings.x,settings.y);
    }
    if(!smoke && settings.fullscreen && !SDL_SetWindowFullscreen(window.get(),true)) settings.fullscreen=false;
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(),smoke?"software":nullptr),SDL_DestroyRenderer);
    require(renderer!=nullptr);
    if(!smoke) (void)SDL_SetRenderVSync(renderer.get(),1);
    Shell shell(window.get(),renderer.get(),settings);
    shell.resize();shell.tick(0);shell.draw();
    if(smoke) {
        if(shell.actions.empty() || !shell.controller.submit(*decision_context(shell.controller.game()),shell.actions.front()))
            throw std::runtime_error("Smoke test could not dispatch first roll");
        const auto event=shell.controller.take_event();
        if(!event||!event->dice) throw std::runtime_error("Smoke test did not receive dice event");
        for(const auto modal:{Modal::display,Modal::sound,Modal::animation,Modal::pacing,Modal::shortcuts,Modal::help,Modal::about}) {
            shell.show(modal);shell.draw();
        }
        shell.close();shell.command(Command::menu);shell.draw();
        toolkit_smoke(shell);
        board_smoke(shell);
        movement_smoke(shell);
        std::cout<<"SDL3 foundation smoke OK\n";return 0;
    }
    auto last=SDL_GetTicks();
    while(shell.running) {
        const auto now=SDL_GetTicks();
        shell.tick(now-last);last=now;
        SDL_Event event;
        while(SDL_PollEvent(&event)) {
            if(event.type==SDL_EVENT_QUIT) {shell.running=false;break;}
            if(event.type==SDL_EVENT_WINDOW_RESIZED||event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||
                event.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN||event.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) shell.resize();
            if(event.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN) shell.settings.fullscreen=true;
            if(event.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) shell.settings.fullscreen=false;
            if(event.type==SDL_EVENT_WINDOW_MOVED||event.type==SDL_EVENT_WINDOW_RESIZED) shell.window_state();
            if(event.type==SDL_EVENT_KEY_DOWN && shell.keyboard(event.key)) continue;
            if(event.type==SDL_EVENT_MOUSE_MOTION||event.type==SDL_EVENT_MOUSE_BUTTON_DOWN||event.type==SDL_EVENT_MOUSE_BUTTON_UP||
                event.type==SDL_EVENT_MOUSE_WHEEL) {
                require(SDL_ConvertEventToRenderCoordinates(renderer.get(),&event));
                if(event.type==SDL_EVENT_MOUSE_MOTION) shell.top_hover=event.motion.y>=0&&event.motion.y<30;
            }
            if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && shell.open_menu && event.button.y>=30) {
                float left=5;
                for(std::size_t i=0;i<*shell.open_menu;++i) left+=static_cast<float>(menus[i].label.size()*8+24);
                left=std::min(left,static_cast<float>(shell.canvas.width)-304);
                const float bottom=34+static_cast<float>(menus[*shell.open_menu].items.size())*27;
                if(event.button.x<left||event.button.x>=left+300||event.button.y>=bottom) {shell.close();continue;}
            }
            const int old_scale=shell.settings.scale;
            shell.draw(&event,false);
            if(old_scale!=shell.settings.scale) shell.resize();
        }
        if(shell.running) shell.draw();
        SDL_Delay(8);
    }
    shell.window_state();
    if(!path.empty()&&!retro::save_settings(path,shell.settings)) std::cerr<<"Could not save interface preferences\n";
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) return run(false);
        if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") return run(true);
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "Usage: monopoly-gui [--smoke-test | --help]\n";
            return 0;
        }
        std::cerr << "Unknown argument\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "Graphical application: " << e.what() << '\n';
        return 1;
    }
}
