#include "board_view.hpp"
#include "board_art.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <stdexcept>

namespace retro {
using namespace property_game;
namespace {
constexpr SDL_Color white{255,255,255,255}, grey{179,183,186,255}, house_green{52,222,75,255},
    hotel_red{245,61,54,255};
constexpr std::array<SDL_Color,6> palette{{{39,82,151,255},{139,42,48,255},{29,101,65,255},
    {125,77,20,255},{105,58,139,255},{25,105,111,255}}};
constexpr std::array<SDL_Color,10> groups{{{155,83,42,255},{95,195,242,255},{226,89,169,255},
    {251,147,34,255},{232,47,49,255},{249,221,47,255},{37,172,87,255},{52,95,208,255},
    {200,200,200,255},{110,190,180,255}}};
std::string money(const GameState& game,Money n) {return game.board().currency()+std::to_string(n);}
std::size_t seat_of(const GameState& game,PlayerId id) {
    const auto it=std::find_if(game.players().begin(),game.players().end(),[&](const auto& p){return p.id==id;});
    return static_cast<std::size_t>(it-game.players().begin());
}
bool hotel(const GameState& game,const PropertyState& p) {
    return p.development_costs.size()==static_cast<std::size_t>(game.rules().houses_before_hotel)+1U;
}
std::string net_worth(const GameState& game,PlayerId id,Money withheld=0) {
    if(app::net_worth_hidden(game,id)) return "Net worth: hidden";
    const auto wealth=app::visible_net_worth(game,id);
    return wealth?"Net worth: "+money(game,*wealth-withheld):"Net worth: unavailable";
}
SDL_FRect inset(SDL_FRect r,float amount) {return {r.x+amount,r.y+amount,r.w-2*amount,r.h-2*amount};}
SDL_Color mix(SDL_Color a,SDL_Color b,float t) {
    const auto channel=[t](Uint8 x,Uint8 y) {
        return static_cast<Uint8>(std::clamp(static_cast<float>(x)+(static_cast<float>(y)-static_cast<float>(x))*t,0.0F,255.0F));
    };
    return {channel(a.r,b.r),channel(a.g,b.g),channel(a.b,b.b),255};
}
void shape(Ui& ui,SDL_FRect r,std::size_t seat,SDL_Color c,bool shaded=false) {
    const auto n=std::max(1,static_cast<int>(std::floor(r.h)));
    for(int i=0;i<n;++i) {
        const float p=(static_cast<float>(i)+0.5F)/static_cast<float>(n);
        float factor=1.0F;
        switch(seat%6U) {
        case 0: break; // square
        case 1: factor=std::sqrt(std::max(0.0F,1.0F-(2*p-1)*(2*p-1)));break;
        case 2: factor=1.0F-std::abs(2*p-1);break;
        case 3: factor=p;break;
        case 4: factor=(p>0.32F&&p<0.68F)?1.0F:0.38F;break;
        case 5: factor=std::min(1.0F,0.48F+2.0F*std::min(p,1-p));break;
        }
        const float width=std::max(1.0F,r.w*factor);
        const float x=r.x+(r.w-width)/2,y=r.y+static_cast<float>(i)*r.h/static_cast<float>(n);
        // Overlap adjacent scan strips so fractional logical scaling cannot
        // expose thin gaps from independently rounded SDL rectangles.
        const float h=std::min(r.y+r.h-y,r.h/static_cast<float>(n)+0.8F);
        if(!shaded) {ui.fill({x,y,width,h},c);continue;}
        // A bright upper-left face and a dark lower-right bevel retain the
        // silhouette on both black and same-owner backgrounds.
        const auto face=mix(mix(c,white,0.55F),mix(c,background,0.40F),p);
        ui.fill({x,y,width,h},face);
        const float edge=std::min(1.5F,width/3);
        if(p<0.8F) ui.fill({x,y,edge,h},mix(face,white,0.45F));
        ui.fill({x+width-edge,y,edge,h},mix(face,background,0.55F));
    }
}
void tokens(Ui& ui,SDL_FRect area,const GameState& game,SpaceId id,std::optional<bool> jailed,std::optional<app::TokenPosition> moving,const Appearance& appearance) {
    std::vector<std::size_t> seats;
    for(std::size_t i=0;i<game.players().size();++i) {
        const auto& p=game.players()[i];
        const bool override=moving&&moving->player==p.id;
        const auto location=override?moving->location:p.location;
        const bool in_jail=override?moving->jailed:p.jailed;
        if(p.active&&location==id&&(!jailed||in_jail==*jailed)) seats.push_back(i);
    }
    const auto slots=board_token_slots(area,seats.size());
    for(std::size_t i=0;i<slots.size();++i) {
        const auto seat=seats[i];
        const auto& player=game.players()[seat];
        token(ui,slots[i],seat,moving&&moving->player==player.id?moving->jailed:player.jailed,appearance);
    }
}
// Small original isometric-style pieces: bright roof, shadowed side,
// contrasting outline, and a wide hotel body with two windows.
void building(Ui& ui,SDL_FRect r,bool is_hotel) {
    const auto base=is_hotel?hotel_red:house_green;
    const auto dark=mix(base,background,0.72F),shade=mix(base,background,0.42F);
    const auto light=mix(base,white,0.52F);
    const float d=r.w*0.22F,roof=r.h*0.40F,front=r.w-d;
    ui.fill({r.x,r.y+roof,r.w,r.h-roof},dark);
    ui.fill({r.x+0.7F,r.y+roof,front-1.0F,r.h-roof-0.8F},base);
    ui.fill({r.x+front,r.y+roof,d-0.5F,r.h-roof-0.8F},shade);
    // Pitched front roof and receding roof plane, rasterized in screen rows.
    const int rows=std::max(2,static_cast<int>(std::ceil(roof)));
    for(int row=0;row<rows;++row) {
        const float t=static_cast<float>(row+1)/static_cast<float>(rows);
        const float yy=r.y+roof*static_cast<float>(row)/static_cast<float>(rows);
        const float xx=r.x+front*(1-t)/2;
        const float width=front*t;
        const float step=roof/static_cast<float>(rows)+0.15F;
        ui.fill({xx,yy,width+d,step},dark);
        ui.fill({xx+0.5F,yy,width-0.5F>0?width-0.5F:width,step},light);
        ui.fill({xx+width,yy,d-0.5F,step},shade);
    }
    if(r.h>=9&&front>=5) {
        const float window=std::max(1.0F,front*0.19F);
        ui.fill({r.x+front*0.23F,r.y+roof+(r.h-roof)*0.34F,window,window},dark);
        if(is_hotel) ui.fill({r.x+front*0.62F,r.y+roof+(r.h-roof)*0.34F,window,window},dark);
    }
}
void buildings(Ui& ui,SDL_FRect area,const GameState& game,const PropertyState& p) {
    if(p.development_costs.empty()) return;
    const bool is_hotel=hotel(game,p);
    const auto count=is_hotel?std::size_t{1}:p.development_costs.size();
    const float aspect=is_hotel?1.75F:1.0F;
    std::size_t best_cols=1;
    float best_h=0;
    for(std::size_t cols=1;cols<=count;++cols) {
        const auto rows=(count+cols-1)/cols;
        const float h=std::min({is_hotel?17.0F:14.0F,area.h/static_cast<float>(rows)-1,
            (area.w/static_cast<float>(cols)-1)/aspect});
        if(h>best_h) {best_cols=cols;best_h=h;}
    }
    if(best_h<=2) return;
    const auto rows=(count+best_cols-1)/best_cols;
    const float stride_x=best_h*aspect+1,stride_y=best_h+1;
    const float start_y=area.y+(area.h-static_cast<float>(rows)*stride_y+1)/2;
    for(std::size_t i=0;i<count;++i) {
        const auto row=i/best_cols,col=i%best_cols;
        const auto in_row=std::min(best_cols,count-row*best_cols);
        const float start_x=area.x+(area.w-static_cast<float>(in_row)*stride_x+1)/2;
        building(ui,{start_x+static_cast<float>(col)*stride_x,start_y+static_cast<float>(row)*stride_y,
            best_h*aspect,best_h},is_hotel);
    }
}
}
BoardLayout board_layout(Canvas canvas) {
    BoardLayout l;
    const float w=static_cast<float>(canvas.width),h=static_cast<float>(canvas.height);
    l.outer={4,32,w-8,h-48};
    const auto o=l.outer;
    const float side=std::clamp(o.w*0.135F,120.0F,190.0F);
    const float strip=std::clamp(o.h*0.155F,76.0F,112.0F);
    l.interior={o.x+side,o.y+strip,o.w-2*side,o.h-2*strip};
    const auto a=l.interior;
    const float dx=a.w/9,dy=a.h/9;
    l.cells[0]={a.x+a.w,a.y+a.h,side,strip};
    l.cells[10]={o.x,a.y+a.h,side,strip};
    l.cells[20]={o.x,o.y,side,strip};
    l.cells[30]={a.x+a.w,o.y,side,strip};
    for(std::size_t i=1;i<=9;++i) {
        const float n=static_cast<float>(i);
        l.cells[i]={a.x+a.w-n*dx,a.y+a.h,dx,strip};
        l.cells[10+i]={o.x,a.y+a.h-n*dy,side,dy};
        l.cells[20+i]={a.x+(n-1)*dx,o.y,dx,strip};
        l.cells[30+i]={a.x+a.w,a.y+(n-1)*dy,side,dy};
    }
    const float gap=4;
    const float usable=a.w-4*gap;
    const float left=usable*0.29F,right=usable*0.32F,mid=usable-left-right;
    l.players={a.x+gap,a.y+gap,left,a.h-2*gap};
    l.center={l.players.x+left+gap,a.y+gap,mid,a.h-2*gap};
    l.detail={l.center.x+mid+gap,a.y+gap,right,a.h-2*gap};
    return l;
}
std::vector<std::string> wrap_words(std::string_view text,std::size_t columns) {
    columns=std::max<std::size_t>(1,columns);
    std::vector<std::string> lines;
    while(!text.empty()) {
        while(!text.empty()&&text.front()==' ') text.remove_prefix(1);
        if(text.empty()) break;
        auto n=std::min(columns,text.size());
        if(n<text.size()&&text[n]!=' ') {
            const auto space=text.substr(0,n).find_last_of(' ');
            if(space!=std::string_view::npos && space>0) n=space;
        }
        lines.emplace_back(text.substr(0,n));text.remove_prefix(n);
    }
    if(lines.empty()) lines.emplace_back();
    return lines;
}
void fit_text(Ui& ui,SDL_FRect r,std::string_view value,SDL_Color color,bool centered) {
    // Prefer complete words at readable scales; only break long words when
    // a smaller unbroken rendering would become unnecessarily tiny.
    std::size_t longest=0,word=0;
    for(const char ch:value) {if(ch==' ') {longest=std::max(longest,word);word=0;}else ++word;}
    longest=std::max(longest,word);
    for(const bool whole_words:{true,false}) for(const float scale:{1.0F,0.875F,0.75F,0.625F,0.5F,0.375F,0.25F}) {
        const float glyph=8*scale;
        const auto cols=static_cast<std::size_t>(std::max(1.0F,std::floor(r.w/glyph)));
        if(whole_words&&(cols<longest||scale<0.5F)) continue;
        const auto lines=wrap_words(value,cols);
        const float line_height=glyph+1;
        if(static_cast<float>(lines.size())*line_height>r.h) continue;
        float y=r.y+(r.h-static_cast<float>(lines.size())*line_height)/2;
        for(const auto& line:lines) {
            const float x=centered?r.x+(r.w-static_cast<float>(line.size())*glyph)/2:r.x;
            ui.text_scaled(x,y,line,color,scale);y+=line_height;
        }
        return;
    }
}
bool fit_card_text(Ui& ui,SDL_FRect r,std::string_view value,SDL_Color color) {
    // Keep a comfortable text block rather than filling the entire card.
    r=inset(r,9);
    const auto margin_x=r.w*0.08F,margin_y=r.h*0.12F;
    r={r.x+margin_x,r.y+margin_y,r.w-2*margin_x,r.h-2*margin_y};
    std::size_t longest=0,word=0;
    for(const char ch:value) {
        if(ch==' ') {longest=std::max(longest,word);word=0;}else ++word;
    }
    longest=std::max(longest,word);
    // Short messages retain emphasis; dense cards use calmer typography.
    const float maximum=value.size()>100U?1.5F:value.size()>65U?1.75F:value.size()>40U?2.0F:2.5F;
    for(const float scale:{2.5F,2.25F,2.0F,1.75F,1.5F,1.25F,1.0F}) {
        if(scale>maximum) continue;
        const float glyph=8*scale,line_height=glyph+4;
        const auto cols=static_cast<std::size_t>(std::max(1.0F,std::floor(r.w/glyph)));
        if(cols<longest) continue;
        const auto lines=wrap_words(value,cols);
        const float height=static_cast<float>(lines.size())*line_height-4;
        if(height>r.h) continue;
        float y=r.y+(r.h-height)/2;
        for(const auto& line:lines) {
            const float x=r.x+(r.w-static_cast<float>(line.size())*glyph)/2;
            ui.text_scaled(x,y,line,color,scale);y+=line_height;
        }
        return true;
    }
    return false;
}
SDL_Color player_color(std::size_t seat) {return palette[seat%palette.size()];}
SDL_Color player_color(std::size_t seat,const Appearance& appearance) {return player_color(appearance.colors[seat%6U]);}
SDL_Color group_color(GroupId group) {
    const auto id=static_cast<std::size_t>(group);
    return id>=1U&&id<=groups.size()?groups[id-1]:muted;
}
std::vector<SDL_FRect> board_token_slots(SDL_FRect area,std::size_t count) {
    if(count==0||area.w<=2||area.h<=2) return {};
    // Choose the packing that gives each piece the largest upright silhouette.
    // Single pieces get a substantial 27-pixel height; crowded spaces scale down.
    constexpr float aspect=0.68F, max_height=27.0F, spacing=2.0F;
    std::size_t best_cols=1,best_rows=count;
    float best_height=0;
    for(std::size_t cols=1;cols<=count;++cols) {
        const auto rows=(count+cols-1)/cols;
        const float cw=area.w/static_cast<float>(cols),ch=area.h/static_cast<float>(rows);
        const float height=std::min({max_height,ch-spacing,(cw-spacing)/aspect});
        if(height>best_height||(height==best_height&&rows<best_rows)) {
            best_cols=cols;best_rows=rows;best_height=height;
        }
    }
    if(best_height<=0) return {};
    const float cw=area.w/static_cast<float>(best_cols),ch=area.h/static_cast<float>(best_rows);
    const float width=best_height*aspect;
    std::vector<SDL_FRect> slots;
    slots.reserve(count);
    for(std::size_t i=0;i<count;++i) {
        const auto row=i/best_cols,col=i%best_cols;
        const auto in_row=std::min(best_cols,count-row*best_cols);
        // Center a partial row and align each piece's foot near the cell floor.
        const float x=area.x+(area.w-static_cast<float>(in_row)*cw)/2+
            (static_cast<float>(col)+0.5F)*cw-width/2;
        const float y=area.y+static_cast<float>(row+1)*ch-best_height-spacing/2;
        slots.push_back({x,y,width,best_height});
    }
    return slots;
}
void token(Ui& ui,SDL_FRect r,std::size_t seat,bool jailed,const Appearance& appearance) {
    const auto silhouette=appearance.shapes[seat%6U];
    const auto color=player_color(seat,appearance);
    if(r.w<4||r.h<4) {shape(ui,r,silhouette,jailed?focus_color:white);return;}
    const auto edge_color=jailed?focus_color:white;
    // Upright pieces have a small shaded foot and a raised body; the original
    // selectable silhouettes and contrasting jail outline remain recognizable.
    const bool upright=r.h>r.w*1.2F&&r.h>=10.0F;
    const float foot=upright?std::clamp(r.h*0.16F,2.0F,4.5F):0.0F;
    const SDL_FRect standing{r.x+foot*0.15F,r.y,r.w-foot*0.30F,r.h-foot*0.60F};
    if(upright) {
        const SDL_FRect base{r.x,r.y+r.h-foot,r.w,foot};
        shape(ui,base,1,mix(color,background,0.65F));
        shape(ui,{base.x,base.y,base.w,base.h*0.62F},1,mix(color,white,0.45F));
    }
    const float bevel=std::min(2.0F,standing.w*0.12F);
    shape(ui,standing,silhouette,edge_color);
    const auto body=inset(standing,0.8F);
    shape(ui,body,silhouette,mix(color,background,0.65F));
    shape(ui,{body.x,body.y,body.w-bevel,body.h-bevel},silhouette,color,true);
}
void draw_die(Ui& ui,SDL_FRect r,std::uint32_t value,std::optional<SDL_Color> edge) {
    if(edge) {
        // Keep the original square and pip spacing; the edge occupies only
        // six percent of each side, inside the existing die footprint.
        const float thickness=std::min(r.w,r.h)*0.06F;
        ui.fill(r,*edge);ui.fill(inset(r,thickness),white);
    } else {
        ui.fill(r,white);ui.outline(r,ui.colors().border);
    }
    if(value==0||value>6) {fit_text(ui,inset(r,3),value?std::to_string(value):"-",background,true);return;}
    const float dot=std::max(2.0F,r.w/8);
    const auto pip=[&](float x,float y){ui.fill({r.x+x*r.w-dot/2,r.y+y*r.h-dot/2,dot,dot},background);};
    if(value%2U) pip(0.5F,0.5F);
    if(value>=2) {pip(0.25F,0.25F);pip(0.75F,0.75F);}
    if(value>=4) {pip(0.75F,0.25F);pip(0.25F,0.75F);}
    if(value==6) {pip(0.25F,0.5F);pip(0.75F,0.5F);}
}
HoldingSummary holdings(const GameState& game,PlayerId id) {
    HoldingSummary s;
    for(const auto& space:game.board().spaces()) if(space.deed) {
        const auto& p=game.property(space.id);
        if(p.owner!=id) continue;
        ++s.deeds;if(p.mortgage_principal) ++s.mortgaged;
        if(hotel(game,p)) ++s.hotels;else s.houses+=p.development_costs.size();
    }
    return s;
}
std::vector<std::string> deed_details(const GameState& game,SpaceId id) {
    const auto& space=game.board().by_id(id);
    std::vector<std::string> lines{space.name,""};
    if(!space.deed) {
        lines.emplace_back("Not a purchasable property.");
        const auto taxes=effective_tax_rules(game.rules(),game.board().taxes());
        if(space.kind==SpaceKind::go) lines.push_back("GO salary: "+money(game,game.rules().go_salary));
        if(space.kind==SpaceKind::income_tax) {
            if(game.rules().income_tax_mode!=IncomeTaxMode::percentage) lines.push_back("Flat tax: "+money(game,taxes.income_flat));
            if(game.rules().income_tax_mode!=IncomeTaxMode::flat) lines.push_back("Percentage: "+std::to_string(taxes.income_percent)+"%");
        }
        if(space.kind==SpaceKind::luxury_tax) lines.push_back("Tax: "+money(game,taxes.luxury_tax));
        return lines;
    }
    const auto& d=*space.deed;
    const auto& p=game.property(id);
    lines.push_back("Owner: "+(p.owner?game.player(*p.owner).setup.name:"Bank"));
    lines.push_back("Price: "+money(game,d.price));
    lines.push_back("Mortgage value: "+money(game,d.mortgage_value));
    if(p.mortgage_principal) {
        lines.emplace_back("MORTGAGED - no rent");
        lines.push_back("Principal: "+money(game,*p.mortgage_principal));
        lines.push_back("Interest: "+money(game,p.mortgage_interest_due));
    } else lines.emplace_back("Unmortgaged");
    const auto current_rent=[&](bool dice_based) {
        if(!p.owner||p.mortgage_principal) return;
        try {
            const auto rent=game.quote_ordinary_rent(id,1);
            lines.push_back("Current rent: "+(dice_based&&rent>0?std::to_string(rent)+" x dice":money(game,rent)));
        } catch(const std::overflow_error&) {
            lines.emplace_back("Current rent: unavailable");
        }
    };
    if(const auto* street=std::get_if<StreetRents>(&d.rents)) {
        lines.push_back(hotel(game,p)?"Development: hotel":"Houses: "+std::to_string(p.development_costs.size()));
        lines.push_back("House cost: "+money(game,street->house_cost));
        lines.push_back("Hotel cost: "+money(game,street->hotel_cost));
        current_rent(false);
        lines.emplace_back("");lines.emplace_back("Rent schedule");
        lines.push_back("Base: "+money(game,street->by_level[0]));
        if(street->by_level[0]<=std::numeric_limits<Money>::max()/2)
            lines.push_back("Complete group: "+money(game,street->by_level[0]*2));
        for(std::size_t i=1;i<=game.rules().houses_before_hotel;++i)
            lines.push_back(std::to_string(i)+" house"+(i==1?"":"s")+": "+money(game,street->by_level[i]));
        lines.push_back("Hotel: "+money(game,street->by_level[5]));
    } else if(const auto* rail=std::get_if<RailroadRents>(&d.rents)) {
        current_rent(false);
        lines.emplace_back("");lines.emplace_back("Railroad rent");
        for(std::size_t i=0;i<rail->by_count.size();++i)
            lines.push_back(std::to_string(i+1)+" owned: "+money(game,rail->by_count[i]));
    } else if(const auto* utility=std::get_if<UtilityRents>(&d.rents)) {
        current_rent(true);
        lines.emplace_back("");lines.emplace_back("Utility rent");
        for(std::size_t i=0;i<utility->dice_multiplier.size();++i)
            lines.push_back(std::to_string(i+1)+" owned: "+std::to_string(utility->dice_multiplier[i])+" x dice");
    }
    return lines;
}
std::vector<std::string> portfolio_details(const GameState& game,PlayerId id,Money withheld) {
    const auto& p=game.player(id);const auto summary=holdings(game,id);
    std::vector<std::string> lines{p.setup.name,"Cash: "+money(game,p.cash-withheld),net_worth(game,id,withheld),
        "Deeds: "+std::to_string(summary.deeds)+"  Mortgaged: "+std::to_string(summary.mortgaged),
        "Houses: "+std::to_string(summary.houses)+"  Hotels: "+std::to_string(summary.hotels),
        "Jail release cards: "+std::to_string(p.jail_cards.size()),""};
    if(!p.active) lines.emplace_back("Bankrupt / inactive");
    else if(p.jailed) lines.emplace_back("In jail");
    for(const auto& space:game.board().spaces()) if(space.deed) {
        const auto& record=game.property(space.id);if(record.owner!=id) continue;
        std::string entry=space.name+" - "+money(game,space.deed->price);
        if(record.mortgage_principal) entry+=" (mortgaged)";
        if(hotel(game,record)) entry+=" (hotel)";
        else if(!record.development_costs.empty()) entry+=" ("+std::to_string(record.development_costs.size())+" houses)";
        lines.push_back(std::move(entry));
    }
    return lines;
}
std::vector<std::string> wrap_lines(const std::vector<std::string>& lines,float width) {
    std::vector<std::string> result;
    for(const auto& line:lines) {
        const auto pieces=wrap_words(line,static_cast<std::size_t>(std::max(1.0F,std::floor((width-14)/8))));
        result.insert(result.end(),pieces.begin(),pieces.end());
    }
    return result;
}
std::optional<SpaceId> draw_board(Ui& ui,const BoardLayout& layout,const GameState& game,
                                 std::optional<SpaceId> selected,std::optional<app::TokenPosition> moving,const Appearance& appearance) {
    std::optional<SpaceId> picked;
    for(std::size_t pos=0;pos<layout.cells.size();++pos) {
        const auto r=layout.cells[pos];const auto& space=game.board().at_position(pos);
        const std::string control="square-"+std::to_string(pos);
        const bool side=(pos>10&&pos<20)||(pos>30&&pos<40);
        const bool corner=pos%10==0;
        const auto* property=space.deed?&game.property(space.id):nullptr;
        const auto owner=property?property->owner:std::optional<PlayerId>{};
        ui.fill(r,owner?player_color(seat_of(game,*owner),appearance):background);
        ui.outline(r,border);
        if(ui.hit(control,r,space.name)) picked=space.id;
        const auto text_color=owner&&property&&!property->mortgage_principal?white:grey;
        if(space.kind==SpaceKind::jail&&corner) {
            const auto jail=jail_layout(r);
            ui.fill(jail.jailed,panel);ui.outline(jail.jailed,border);
            fit_text(ui,jail.jail_label,"Jail",focus_color,true);
            fit_text(ui,jail.visiting_label,"Just Visiting",grey,true);
            draw_board_art(ui,jail.art,BoardArt::jail);
            draw_board_art(ui,jail.visiting_art,BoardArt::visiting);
            tokens(ui,jail.jailed_tokens,game,space.id,true,moving,appearance);
            tokens(ui,jail.visiting_tokens,game,space.id,false,moving,appearance);
        } else if(corner) {
            const auto regions=corner_layout(r);
            if(const auto art=board_art(space)) draw_board_art(ui,regions.art,*art);
            fit_text(ui,regions.label,space.name,text_color,true);
            tokens(ui,regions.tokens,game,space.id,{},moving,appearance);
        } else if(side) {
            const float band=space.deed?deed_band_size(r,true):0.0F;
            if(space.deed) ui.fill({r.x+2,r.y+2,band,r.h-4},group_color(space.deed->group));
            if(property&&!property->development_costs.empty()) buildings(ui,{r.x+3,r.y+3,band-2,r.h-6},game,*property);
            const auto art=board_art(space);
            const float icon_width=art&&!space.deed?20.0F:0.0F;
            if(art) draw_board_art(ui,space.deed?deed_art_rect(layout,pos):SDL_FRect{r.x+3,r.y+3,icon_width-3,r.h-6},*art);
            const float token_width=31;
            fit_text(ui,{r.x+4+band+icon_width,r.y+2,r.w-token_width-band-icon_width-8,r.h-4},space.name,text_color);
            tokens(ui,{r.x+r.w-token_width-2,r.y+2,token_width,r.h-4},game,space.id,{},moving,appearance);
        } else {
            const float band=space.deed?deed_band_size(r,false):0.0F;
            if(space.deed) ui.fill({r.x+2,r.y+2,r.w-4,band},group_color(space.deed->group));
            if(property&&!property->development_costs.empty()) buildings(ui,{r.x+3,r.y+3,r.w-6,band-2},game,*property);
            const float reserved=property?13.0F:0.0F;
            constexpr float token_strip=29.0F;
            const auto art=board_art(space);
            const float art_height=art&&!space.deed?std::clamp(r.h*0.20F,13.0F,21.0F):0.0F;
            if(art) draw_board_art(ui,space.deed?deed_art_rect(layout,pos):SDL_FRect{r.x+3,r.y+3,r.w-6,art_height},*art);
            fit_text(ui,{r.x+3,r.y+2+band+art_height,r.w-6,r.h-band-art_height-reserved-token_strip-7},space.name,text_color,true);
            if(property)
                fit_text(ui,{r.x+3,r.y+r.h-token_strip-15,r.w-6,11},money(game,space.deed->price),text_color,true);
            tokens(ui,{r.x+3,r.y+r.h-token_strip-2,r.w-6,token_strip},game,space.id,{},moving,appearance);
        }
        if(selected==space.id||picked==space.id) ui.outline(inset(r,2),accent);
        if(ui.has_focus(control)) ui.outline(inset(r,1),focus_color);
    }
    return picked;
}
std::optional<PlayerId> draw_players(Ui& ui,SDL_FRect r,const GameState& game,const Appearance& appearance,std::optional<app::GoCredit> pending_go,std::optional<app::GoCredit> go_bill) {
    const auto& colors=ui.colors();
    ui.outline(r);ui.text(r.x+5,r.y+5,"PLAYERS",colors.accent);
    const auto current=game.current_player().has_value()?game.current_player():game.next_order_player();
    const float count=static_cast<float>(game.players().size());
    const float height=std::min(57.0F,(r.h-45)/count);
    std::optional<PlayerId> picked;
    for(std::size_t i=0;i<game.players().size();++i) {
        const auto& p=game.players()[i];
        const SDL_FRect row{r.x+3,r.y+18+static_cast<float>(i)*height,r.w-6,height-2};
        ui.fill(row,colors.control);ui.outline(row,current==p.id?colors.accent:colors.border);
        const std::string control="player-"+std::to_string(i);
        if(ui.hit(control,row,"Open portfolio: "+p.setup.name)) picked=p.id;
        token(ui,{row.x+3,row.y+3,9,13},i,p.jailed,appearance);
        const auto summary=holdings(game,p.id);
        const std::string status=!p.active?" (out)":p.jailed?" (jail)":"";
        const bool show_go=go_bill&&go_bill->player==p.id;
        const float note_width=show_go?std::min(66.0F,row.w*0.43F):0.0F;
        const float reserved=show_go?note_width+4:0.0F;
        fit_text(ui,{row.x+17,row.y+2,row.w-20,(row.h-4)*0.34F},p.setup.name+status,p.active?colors.ink:colors.muted);
        fit_text(ui,{row.x+4,row.y+2+(row.h-4)*0.34F,row.w-8-reserved,(row.h-4)*0.33F},money(game,p.cash-(pending_go&&pending_go->player==p.id?pending_go->amount:0)),colors.ink);
        if(show_go) {
            const float note_height=std::min(18.0F,(row.h-4)*0.33F);
            const SDL_FRect note{row.x+row.w-note_width-4,row.y+2+(row.h-4)*0.34F,note_width,note_height};
            ui.fill(note,{196,224,176,255});ui.outline(note,{32,104,54,255});
            fit_text(ui,inset(note,1),money(game,go_bill->amount),{26,70,36,255},true);
        }
        fit_text(ui,{row.x+4,row.y+2+(row.h-4)*0.67F,row.w-8,(row.h-4)*0.33F},
            std::to_string(summary.deeds)+" deeds / "+std::to_string(summary.mortgaged)+" M",colors.muted);
        if(ui.has_focus(control)) ui.outline(inset(row,1),colors.focus);
    }
    if(current) fit_text(ui,{r.x+5,r.y+r.h-24,r.w-10,21},net_worth(game,*current,pending_go&&pending_go->player==*current?pending_go->amount:0),colors.ink);
    return picked;
}
} // namespace retro
