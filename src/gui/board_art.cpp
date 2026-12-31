#include "board_art.hpp"
#include <algorithm>

namespace retro {
namespace {
// All symbols are independently drawn on a 16-unit grid. Highlights and
// shadow faces give depth without relying on external artwork or textures.
constexpr SDL_Color outline{28,32,39,255},metal{144,159,177,255},shine{226,235,242,255},
    shadow{74,86,104,255},green{54,180,111,255},green_light{154,239,171,255},
    green_dark{20,94,61,255},gold{239,177,58,255},gold_light{255,230,132,255},
    gold_dark{139,83,31,255},red{202,57,52,255},red_light{255,143,120,255},
    blue{65,149,219,255},blue_light{173,231,250,255};
}
void draw_board_art(Ui& ui,SDL_FRect area,BoardArt art) {
    const float unit=std::min(area.w,area.h)/16.0F;
    if(unit<0.45F) return;
    const float x=area.x+(area.w-16*unit)/2,y=area.y+(area.h-16*unit)/2;
    const auto rect=[&](float a,float b,float w,float h,SDL_Color c) {
        ui.fill({x+a*unit,y+b*unit,w*unit,h*unit},c);
    };
    const auto jail_door=[&] {
        rect(2,1,12,14,outline);rect(3,2,10,12,metal);rect(4,3,8,10,shadow);
        for(int i=0;i<3;++i) rect(5.0F+2.0F*static_cast<float>(i),3,1,10,shine);
        rect(4,6,8,1,metal);rect(4,10,8,1,metal);rect(3,2,10,1,shine);
    };
    switch(art) {
    case BoardArt::go:
        rect(1,6,9,5,outline);rect(2,7,8,3,green);
        for(int i=0;i<5;++i) {
            const float n=static_cast<float>(i);rect(9+n,3+n,1,10-2*n,green_dark);
            rect(9+n,3+n,1,1,green_light);
        }
        rect(2,7,7,1,green_light);break;
    case BoardArt::jail: jail_door();break;
    case BoardArt::visiting:
        // Two seated visitors on a shared bench; use contrasting clothing,
        // warm faces and a shaded wooden seat for a readable silhouette.
        rect(1,8,14,4,outline);rect(2,9,12,2,gold_dark);
        rect(2,9,12,1,gold_light);rect(2,11,2,3,shadow);rect(12,11,2,3,shadow);
        for(int i=0;i<2;++i) {
            const float a=3.0F+6.0F*static_cast<float>(i);
            const auto coat=i==0?blue:green;
            const auto light=i==0?blue_light:green_light;
            rect(a,1,4,5,outline);rect(a+1,2,2,3,gold_light);
            rect(a+1,2,2,1,gold_dark);
            rect(a-1,6,6,5,outline);rect(a,6,4,4,coat);
            rect(a,6,4,1,light);rect(a,10,4,2,shadow);
            rect(a,12,1,2,metal);rect(a+3,12,1,2,metal);
            rect(a,14,2,1,outline);rect(a+3,14,2,1,outline);
        }
        break;
    case BoardArt::go_to_jail:
        jail_door();rect(1,8,8,5,outline);rect(1,9,7,3,red);
        rect(7,7,2,7,red_light);rect(9,8,2,5,red);rect(11,9,1,3,red);break;
    case BoardArt::parking:
        rect(1,8,14,5,outline);rect(3,4,10,5,outline);
        rect(4,5,7,3,blue_light);rect(7,5,1,3,shadow);
        rect(2,8,12,4,blue);rect(2,8,11,1,blue_light);
        rect(3,11,3,3,outline);rect(10,11,3,3,outline);
        rect(4,12,1,1,shine);rect(11,12,1,1,shine);rect(13,9,1,1,gold_light);break;
    case BoardArt::chance:
        // Original stylized compass/star motif, not a commercial card mascot.
        rect(7,1,2,14,outline);rect(1,7,14,2,outline);
        rect(6,3,4,10,gold_dark);rect(3,6,10,4,gold_dark);
        rect(7,2,2,12,gold);rect(2,7,12,2,gold);
        rect(5,5,6,6,gold);rect(6,6,3,3,gold_light);
        rect(7,2,1,5,gold_light);rect(2,7,5,1,gold_light);break;
    case BoardArt::chest:
        rect(1,5,14,9,outline);rect(3,3,10,3,outline);
        rect(2,6,11,7,gold_dark);rect(3,4,9,3,gold);
        rect(2,6,11,2,gold);rect(3,4,8,1,gold_light);
        rect(13,6,1,7,shadow);rect(2,8,11,1,gold_light);
        rect(4,9,1,4,gold);rect(10,9,1,4,gold);
        rect(7,7,2,3,outline);rect(7,7,2,2,gold_light);break;
    case BoardArt::railroad:
        rect(2,8,13,5,outline);rect(4,4,5,5,outline);rect(10,5,4,4,outline);
        rect(3,9,11,3,shadow);rect(5,5,3,3,metal);rect(11,6,2,3,metal);
        rect(5,5,3,1,shine);rect(3,9,11,1,shine);
        rect(4,11,3,3,outline);rect(10,11,3,3,outline);
        rect(5,12,1,1,metal);rect(11,12,1,1,metal);break;
    case BoardArt::electric:
        rect(7,1,5,3,outline);rect(5,4,6,4,outline);rect(4,8,7,2,outline);
        rect(7,10,4,3,outline);rect(7,13,2,2,outline);
        rect(8,2,3,2,gold_light);rect(6,4,4,3,gold);rect(5,8,5,1,gold_light);
        rect(8,9,2,3,gold);rect(8,12,1,2,gold_dark);break;
    case BoardArt::water:
        for(int i=0;i<7;++i) {
            const float n=static_cast<float>(i);
            const float w=2+n*1.4F;rect(8-w/2,1+n,w,1.1F,outline);
        }
        rect(2,8,12,4,outline);rect(4,12,8,2,outline);
        rect(4,8,8,4,blue);rect(6,4,4,4,blue);rect(7,2,2,3,blue_light);
        rect(5,8,2,3,blue_light);rect(6,12,4,1,blue_light);break;
    case BoardArt::tax:
        rect(3,1,10,14,outline);rect(4,2,8,12,shine);rect(11,2,1,11,metal);
        rect(5,4,5,1,shadow);rect(5,7,5,1,shadow);rect(5,9,5,1,shadow);
        rect(7,11,3,2,gold_dark);break;
    }
}
std::optional<BoardArt> board_art(const property_game::SpaceDefinition& space) {
    using K=property_game::SpaceKind;
    switch(space.kind) {
    case K::go:return BoardArt::go;
    case K::jail:return BoardArt::jail;
    case K::go_to_jail:return BoardArt::go_to_jail;
    case K::free_parking:return BoardArt::parking;
    case K::chance:return BoardArt::chance;
    case K::community_chest:return BoardArt::chest;
    case K::railroad:return BoardArt::railroad;
    case K::utility:return space.name.find("Water")!=std::string::npos?BoardArt::water:BoardArt::electric;
    case K::income_tax:case K::luxury_tax:return BoardArt::tax;
    case K::street:return {};
    }
    return {};
}
SDL_Color card_color(property_game::DeckKind deck) {
    return deck==property_game::DeckKind::chance?SDL_Color{224,130,37,255}:SDL_Color{229,193,40,255};
}
float deed_band_size(SDL_FRect cell,bool side) {
    if(side) return std::clamp(cell.h*0.75F,22.5F,33.75F);
    const float previous=std::clamp(cell.h*0.18F,13.0F,19.0F);
    const float larger=previous*1.25F;
    // Preserve at least 12 logical units for name wrapping at the minimum
    // window size, in addition to the existing price and token strips.
    const float label_budget=cell.h-29.0F-13.0F-7.0F-12.0F;
    return std::min(larger,std::max(previous,label_budget));
}
SDL_FRect deed_art_rect(const BoardLayout& layout,std::size_t position) {
    const bool side=(position>10&&position<20)||(position>30&&position<40);
    const auto r=layout.cells.at(position);
    // One common square size, bounded by both band orientations. Keep
    // the approved band thickness and leave the rest of the cell alone.
    const auto horizontal=layout.cells[1],vertical=layout.cells[11];
    const float size=std::min({deed_band_size(horizontal,false)-2,
        deed_band_size(vertical,true)-2,vertical.h-6,horizontal.w-6});
    const float band=deed_band_size(r,side);
    return side?SDL_FRect{r.x+2+(band-size)/2,r.y+(r.h-size)/2,size,size}:
        SDL_FRect{r.x+(r.w-size)/2,r.y+2+(band-size)/2,size,size};
}
CornerLayout corner_layout(SDL_FRect r) {
    constexpr float token_h=29,label_h=14;
    const float art_h=std::min(38.0F,r.h-token_h-label_h-8);
    return {{r.x+3,r.y+3,r.w-6,art_h},
        {r.x+3,r.y+4+art_h,r.w-6,r.h-art_h-token_h-7},
        {r.x+3,r.y+r.h-token_h-2,r.w-6,token_h}};
}
JailLayout jail_layout(SDL_FRect r) {
    const float half=r.w/2;
    const SDL_FRect jail{r.x+2,r.y+2,half-3,r.h-4},visiting{r.x+half+1,r.y+2,half-3,r.h-4};
    constexpr float label_h=18;
    // Preserve at least 29 logical pixels for upright tokens.
    const float art_h=std::clamp(jail.h-label_h-29-4,19.0F,30.0F);
    return {jail,visiting,
        {jail.x+2,jail.y+1,jail.w-4,label_h},
        {visiting.x+2,visiting.y+1,visiting.w-4,label_h},
        {jail.x+2,jail.y+label_h+1,jail.w-4,art_h},
        {visiting.x+2,visiting.y+label_h+1,visiting.w-4,art_h},
        {jail.x+2,jail.y+label_h+art_h+2,jail.w-4,jail.h-label_h-art_h-4},
        {visiting.x+2,visiting.y+label_h+art_h+2,visiting.w-4,visiting.h-label_h-art_h-4}};
}
CardLayout card_layout(SDL_FRect area) {
    const float w=std::min(460.0F,area.w-16),h=std::min(235.0F,area.h-16);
    const SDL_FRect r{area.x+(area.w-w)/2,area.y+(area.h-h)/2,w,h};
    const float art_width=std::clamp(w*0.21F,58.0F,90.0F);
    return {r,{r.x+1,r.y+1,r.w-2,29},{r.x+8,r.y+34,r.w-16,20},
        {r.x+8,r.y+58,art_width,r.h-101},
        {r.x+art_width+16,r.y+58,r.w-art_width-24,r.h-101},
        {r.x+8,r.y+r.h-38,r.w-16,30}};
}
}
