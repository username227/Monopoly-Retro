#include "preferences.hpp"
#include "atomic_config.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <system_error>

namespace retro {
namespace {
constexpr unsigned ctrl=1,shift=2,alt=4,gui=8;
constexpr std::array<std::string_view,command_count> names{
    "Advance gameplay","Cancel / close","Reveal menu","New game","Load game","Save game",
    "Save As","Quick Save","Quick Load","Fullscreen","Help","Pause / resume","Fast Mode"};
template<class T> bool parse(std::string_view s,T& v) {
    const auto result=std::from_chars(s.data(),s.data()+s.size(),v);
    return result.ec==std::errc{} && result.ptr==s.data()+s.size();
}
}
std::array<Chord,command_count> default_shortcuts() {
    return {{{SDLK_SPACE,0},{SDLK_ESCAPE,0},{SDLK_LALT,0},{SDLK_N,ctrl},{SDLK_O,ctrl},
        {SDLK_S,ctrl},{SDLK_S,ctrl|shift},{SDLK_F5,0},{SDLK_F9,0},{SDLK_F11,0},{SDLK_F1,0},{SDLK_PAUSE,0},{SDLK_F8,0}}};
}
std::string_view command_name(Command command) {return names.at(static_cast<std::size_t>(command));}
Chord chord(const SDL_KeyboardEvent& e) {
    unsigned mods=0;
    if((e.mod&SDL_KMOD_CTRL)!=0) mods|=ctrl;
    if((e.mod&SDL_KMOD_SHIFT)!=0) mods|=shift;
    if((e.mod&SDL_KMOD_ALT)!=0) mods|=alt;
    if((e.mod&SDL_KMOD_GUI)!=0) mods|=gui;
    auto key=e.key;
    if(key==SDLK_RALT||key==SDLK_LALT) {key=SDLK_LALT;mods&=~alt;}
    return {key,mods};
}
std::string chord_name(Chord c) {
    std::string out;
    if(c.modifiers&ctrl) out+="Ctrl+";
    if(c.modifiers&shift) out+="Shift+";
    if(c.modifiers&alt) out+="Alt+";
    if(c.modifiers&gui) out+="Super+";
    out+=c.key==SDLK_LALT?"Alt":SDL_GetKeyName(c.key);
    return out;
}
bool Settings::bind(Command command,Chord c) {
    const auto index=static_cast<std::size_t>(command);
    if(index>=shortcuts.size() || c.key==SDLK_UNKNOWN || c.key==SDLK_TAB || c.key==SDLK_RETURN ||
       c.key==SDLK_UP || c.key==SDLK_DOWN || c.key==SDLK_LEFT || c.key==SDLK_RIGHT ||
       c.key==SDLK_LCTRL||c.key==SDLK_RCTRL||c.key==SDLK_LSHIFT||c.key==SDLK_RSHIFT ||
       c.key==SDLK_LGUI||c.key==SDLK_RGUI||c.modifiers>15U) return false;
    for(std::size_t i=0;i<shortcuts.size();++i) if(i!=index && shortcuts[i]==c) return false;
    shortcuts[index]=c;return true;
}
bool Settings::remember_window_mode(SDL_WindowFlags flags) {
    if(fullscreen||(flags&(SDL_WINDOW_FULLSCREEN|SDL_WINDOW_MINIMIZED))!=0) return false;
    maximized=(flags&SDL_WINDOW_MAXIMIZED)!=0;
    return !maximized;
}
Settings load_settings(const std::filesystem::path& path) {
    Settings out;
    std::ifstream input(path);
    std::string line;
    auto shortcuts=out.shortcuts;
    while(std::getline(input,line)) {
        const auto eq=line.find('=');if(eq==std::string::npos) continue;
        const auto name=line.substr(0,eq),value=line.substr(eq+1);
        if(name.starts_with("shortcut.")) {
            std::size_t i{}; unsigned key{},mod{};
            const auto sep=value.find(',');
            if(sep!=std::string::npos && parse(std::string_view(name).substr(9),i) && i<shortcuts.size() &&
               parse(std::string_view(value).substr(0,sep),key) && parse(std::string_view(value).substr(sep+1),mod))
                shortcuts[i]={static_cast<SDL_Keycode>(key),mod};
            continue;
        }
        int n{};if(!parse(value,n)) continue;
        if(name=="width") out.width=std::clamp(n,1024,8192);
        else if(name=="height") out.height=std::clamp(n,768,8192);
        else if(name=="x") out.x=std::clamp(n,-1000000,1000000);else if(name=="y") out.y=std::clamp(n,-1000000,1000000);
        else if(name=="positioned") out.positioned=n==1;
        else if(name=="fullscreen") out.fullscreen=n==1;
        else if(name=="maximized") out.maximized=n==1;
        else if(name=="pinned_menu") out.pinned_menu=n==1;
        else if(name=="autosave") out.autosave=n==1;
        else if(name=="automatic_updates") out.automatic_updates=n==1;
        else if(name=="scale") out.scale=std::clamp(n,75,125);
        else if(name=="speed" && n>=0 && n<=4) out.gameplay.speed=static_cast<property_game::app::Speed>(n);
        else if(name=="animations") out.gameplay.animations=n==1;
        else if(name=="auction_delay_ms" && n>=0 && n<=5000) out.gameplay.auction_delay_ms=static_cast<unsigned>(n);
        else if(name=="sound") out.gameplay.sound=n==1;
        else if(name=="dice_animation") out.gameplay.dice_animation=n==1;
        else if(name=="financial_animation") out.gameplay.financial_animation=n==1;
        else if(name=="ai_delay_ms" && n>=0 && n<=5000) out.gameplay.ai_delay_ms=static_cast<unsigned>(n);
        else if(name=="volume" && n>=0 && n<=100) out.gameplay.volume=static_cast<unsigned>(n);
        else if(name=="sound_mask" && n>=0 && n<=0x7ff) out.gameplay.sound_mask=static_cast<unsigned>(n);
    }
    // Validate as an entire set, including swaps of two default bindings.
    bool valid=true;
    Settings trial=out;trial.shortcuts.fill({});
    for(std::size_t i=0;i<shortcuts.size();++i)
        if(!trial.bind(static_cast<Command>(i),shortcuts[i])) {valid=false;break;}
    if(valid) out.shortcuts=trial.shortcuts;
    return out;
}
bool save_settings(const std::filesystem::path& path,const Settings& s) {
    if(path.empty()) return false;
    try {
        const ConfigLock lock(path);
        write_config(path,[&](std::ostream& output) {
    output<<"width="<<s.width<<"\nheight="<<s.height<<"\nx="<<s.x<<"\ny="<<s.y
        <<"\npositioned="<<s.positioned<<"\nfullscreen="<<s.fullscreen<<"\nmaximized="<<s.maximized<<"\nscale="<<s.scale
        <<"\nautosave="<<s.autosave<<"\nautomatic_updates="<<s.automatic_updates<<"\npinned_menu="<<s.pinned_menu<<"\nspeed="<<static_cast<int>(s.gameplay.speed)
        <<"\nanimations="<<s.gameplay.animations<<"\nsound="<<s.gameplay.sound<<"\nauction_delay_ms="<<s.gameplay.auction_delay_ms
        <<"\ndice_animation="<<s.gameplay.dice_animation<<"\nfinancial_animation="<<s.gameplay.financial_animation
        <<"\nai_delay_ms="<<s.gameplay.ai_delay_ms<<"\nvolume="<<s.gameplay.volume
        <<"\nsound_mask="<<s.gameplay.sound_mask<<'\n';
    for(std::size_t i=0;i<s.shortcuts.size();++i)
        output<<"shortcut."<<i<<'='<<s.shortcuts[i].key<<','<<s.shortcuts[i].modifiers<<'\n';
        });
        return true;
    } catch(const std::exception&) {return false;}
}
} // namespace retro
