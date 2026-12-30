#include "retro_ui.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace retro {
void require(bool ok) { if(!ok) throw std::runtime_error(SDL_GetError()); }
bool contains(SDL_FRect r,float x,float y) {
    return x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h;
}
Canvas logical_canvas(int width,int height,int scale_percent) {
    const double base=std::min(std::max(1,width)/800.0,std::max(1,height)/600.0);
    const double zoom=base*std::clamp(scale_percent,75,125)/100.0;
    return {std::max(640,static_cast<int>(std::min(4096.0,width/zoom))),
            std::max(480,static_cast<int>(std::min(2160.0,height/zoom)))};
}
void Ui::advance_focus(bool backwards) {
    if(previous_.empty()) return;
    const auto it=std::find(previous_.begin(),previous_.end(),focus_);
    if(it==previous_.end()) focus_=backwards?previous_.back():previous_.front();
    else if(backwards) focus_=it==previous_.begin()?previous_.back():*(it-1);
    else focus_=it+1==previous_.end()?previous_.front():*(it+1);
}
void Ui::begin(const SDL_Event* e) {
    event_=e; consumed_=false; interactive_=true; current_.clear(); help_.clear();
    if(e && e->type==SDL_EVENT_MOUSE_MOTION) {mouse_x_=e->motion.x;mouse_y_=e->motion.y;}
    if(e && e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {mouse_x_=e->button.x;mouse_y_=e->button.y;}
    if(e && e->type==SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key==SDLK_TAB) {
        advance_focus((e->key.mod&SDL_KMOD_SHIFT)!=0);consumed_=true;
    }
}
void Ui::end() {
    if(std::find(current_.begin(),current_.end(),focus_)==current_.end())
        focus_=current_.empty()?"":current_.front();
    previous_=current_;
}
void Ui::reset_focus() {focus_.clear();previous_.clear();dropdown_.clear();numeric_id_.clear();numeric_buffer_.clear();}
void Ui::clear() {require(SDL_SetRenderDrawColor(renderer_,0,0,0,255));require(SDL_RenderClear(renderer_));}
void Ui::fill(SDL_FRect r,SDL_Color c) {
    require(SDL_SetRenderDrawColor(renderer_,c.r,c.g,c.b,c.a));require(SDL_RenderFillRect(renderer_,&r));
}
void Ui::outline(SDL_FRect r,SDL_Color c) {
    require(SDL_SetRenderDrawColor(renderer_,c.r,c.g,c.b,c.a));require(SDL_RenderRect(renderer_,&r));
}
void Ui::text(float x,float y,std::string_view value,SDL_Color c,int max_chars) {
    std::string str(value.substr(0,max_chars>0?static_cast<std::size_t>(max_chars):value.size()));
    // SDL's bundled bitmap text is a temporary ASCII font backend. Keep text
    // geometry behind this method so future font replacement is independent.
    for(char& ch:str) if(static_cast<unsigned char>(ch)>=128U) ch='?';
    require(SDL_SetRenderDrawColor(renderer_,c.r,c.g,c.b,c.a));
    require(SDL_RenderDebugText(renderer_,x,y,str.c_str()));
}
void Ui::text_scaled(float x,float y,std::string_view value,SDL_Color color,float scale) {
    if(scale==1.0F) {text(x,y,value,color);return;}
    float sx{},sy{};require(SDL_GetRenderScale(renderer_,&sx,&sy));
    require(SDL_SetRenderScale(renderer_,sx*scale,sy*scale));
    text(x/scale,y/scale,value,color);
    require(SDL_SetRenderScale(renderer_,sx,sy));
}
bool Ui::hit(std::string_view id,SDL_FRect r,std::string_view help) {
    const bool pressed=target(id,r,true,help);
    return pressed||(focused(id)&&key(SDLK_RETURN));
}
void Ui::dialog(SDL_FRect r,std::string_view title) {
    fill(r,panel);outline(r,accent);fill({r.x+1,r.y+1,r.w-2,22},border);
    text(r.x+10,r.y+8,title,background,static_cast<int>((r.w-20)/8));
}
bool Ui::target(std::string_view id,SDL_FRect r,bool enabled,std::string_view help) {
    if(!interactive_) return false;
    if(enabled) current_.emplace_back(id);
    if((contains(r,mouse_x_,mouse_y_) || focused(id)) && !help.empty()) help_=help;
    if(enabled && click(r)) {focus_=id;return true;}
    return false;
}
bool Ui::click(SDL_FRect r) {
    if(!interactive_ || consumed_ || !event_ || event_->type!=SDL_EVENT_MOUSE_BUTTON_DOWN ||
        event_->button.button!=SDL_BUTTON_LEFT || !contains(r,event_->button.x,event_->button.y)) return false;
    consumed_=true;return true;
}
bool Ui::key(SDL_Keycode code) {
    if(!interactive_ || consumed_ || !event_ || event_->type!=SDL_EVENT_KEY_DOWN ||
       event_->key.repeat || event_->key.key!=code) return false;
    consumed_=true;return true;
}
void Ui::background_control(std::string_view id,SDL_FRect r,bool enabled) {
    fill(r,enabled?panel:background);
    outline(r,focused(id)?focus_color:enabled?border:muted);
}
bool Ui::button(std::string_view id,SDL_FRect r,std::string_view label,bool enabled,std::string_view help) {
    const bool pressed=target(id,r,enabled,help);
    background_control(id,r,enabled);
    text(r.x+7,r.y+(r.h-8)/2,label,enabled?ink:muted,static_cast<int>((r.w-14)/8));
    return pressed || (enabled && focused(id) && key(SDLK_RETURN));
}
bool Ui::checkbox(std::string_view id,SDL_FRect r,std::string_view label,bool& value) {
    const bool pressed=target(id,r,true,{});
    const bool changed=pressed || (focused(id) && (key(SDLK_RETURN)||key(SDLK_SPACE)));
    if(changed) value=!value;
    background_control(id,{r.x,r.y,18,18},true);
    if(value) text(r.x+5,r.y+5,"X",accent);
    text(r.x+26,r.y+5,label,ink,static_cast<int>((r.w-26)/8));
    return changed;
}
bool Ui::list(std::string_view id,SDL_FRect r,const std::vector<std::string>& items,
              std::size_t& selected,std::size_t& offset) {
    const auto old=selected;
    const auto rows=static_cast<std::size_t>(std::max(1.0F,std::floor((r.h-4)/22)));
    if(items.empty()) { selected=offset=0;background_control(id,r,false);return false; }
    selected=std::min(selected,items.size()-1);
    offset=std::min(offset,items.size()>rows?items.size()-rows:0);
    const bool pressed=target(id,r,true,{});
    if(pressed) {
        const auto row=static_cast<std::size_t>(std::max(0.0F,event_->button.y-r.y-2)/22);
        if(row<rows && offset+row<items.size()) selected=offset+row;
    }
    if(focused(id)) {
        if(key(SDLK_UP) && selected>0) --selected;
        if(key(SDLK_DOWN) && selected+1<items.size()) ++selected;
        if(key(SDLK_HOME)) selected=0;
        if(key(SDLK_END)) selected=items.size()-1;
    }
    if(interactive_ && !consumed_ && event_ && event_->type==SDL_EVENT_MOUSE_WHEEL &&
       contains(r,mouse_x_,mouse_y_)) {
        if(event_->wheel.y>0 && offset>0) --offset;
        if(event_->wheel.y<0 && offset+rows<items.size()) ++offset;
        selected=std::clamp(selected,offset,std::min(items.size()-1,offset+rows-1));
        consumed_=true;
    }
    if(selected<offset) offset=selected;
    if(selected>=offset+rows) offset=selected-rows+1;
    background_control(id,r,true);
    for(std::size_t i=offset;i<items.size() && i<offset+rows;++i) {
        const float y=r.y+2+static_cast<float>(i-offset)*22;
        if(i==selected) fill({r.x+2,y,r.w-4,21},border);
        text(r.x+7,y+7,items[i],i==selected?background:ink,static_cast<int>((r.w-14)/8));
    }
    if(interactive_ && (focused(id)||contains(r,mouse_x_,mouse_y_))) help_=items[selected];
    return selected!=old;
}
bool Ui::dropdown(std::string_view id,SDL_FRect r,const std::vector<std::string>& items,std::size_t& selected) {
    if(items.empty()) return false;
    selected=std::min(selected,items.size()-1);
    const bool pressed=target(id,r,true,"Open choices; arrows change selection");
    const auto old=selected;
    if(pressed || (focused(id) && key(SDLK_RETURN))) {
        if(dropdown_==id) dropdown_.clear();else dropdown_=id;
    }
    if(focused(id) && (key(SDLK_RIGHT)||key(SDLK_DOWN))) selected=(selected+1)%items.size();
    else if(focused(id) && (key(SDLK_LEFT)||key(SDLK_UP))) selected=(selected+items.size()-1)%items.size();
    background_control(id,r,true);
    text(r.x+7,r.y+(r.h-8)/2,items[selected],ink,static_cast<int>((r.w-36)/8));
    text(r.x+r.w-26,r.y+(r.h-8)/2,"v",accent);
    if(dropdown_==id && focused(id)) {
        const SDL_FRect popup{r.x,r.y+r.h,r.w,static_cast<float>(items.size())*22+2};
        fill(popup,panel);outline(popup,accent);
        for(std::size_t i=0;i<items.size();++i) {
            const SDL_FRect row{popup.x+1,popup.y+1+static_cast<float>(i)*22,popup.w-2,22};
            if(click(row)) {selected=i;dropdown_.clear();}
            if(i==selected) fill(row,border);
            text(row.x+6,row.y+7,items[i],i==selected?background:ink,static_cast<int>((row.w-12)/8));
        }
    } else if(dropdown_==id) dropdown_.clear();
    return old!=selected;
}
bool Ui::entry(std::string_view id,SDL_FRect r,std::string& value,std::size_t maximum) {
    const auto old=value;
    (void)target(id,r,true,"Type text, Backspace or Ctrl+A to replace");
    if(focused(id)&&event_&&!consumed_) {
        if(event_->type==SDL_EVENT_TEXT_INPUT) {
            if(event_->text.text) for(const char c:std::string_view(event_->text.text))
                if(c>=32&&c<=126&&value.size()<maximum) value.push_back(c);
            consumed_=true;
        } else if(event_->type==SDL_EVENT_KEY_DOWN) {
            if(event_->key.key==SDLK_BACKSPACE) {if(!value.empty()) value.pop_back();consumed_=true;}
            else if(event_->key.key==SDLK_A&&(event_->key.mod&SDL_KMOD_CTRL)!=0) {value.clear();consumed_=true;}
            else if(event_->key.key==SDLK_V&&(event_->key.mod&SDL_KMOD_CTRL)!=0) {
                if(char* clipboard=SDL_GetClipboardText()) {
                    for(const char c:std::string_view(clipboard))
                        if(c>=32&&c<=126&&value.size()<maximum) value.push_back(c);
                    SDL_free(clipboard);
                }
                consumed_=true;
            }
        }
    }
    background_control(id,r,true);
    const auto columns=static_cast<std::size_t>(std::max(1.0F,(r.w-14)/8));
    const auto visible=value.size()>columns?value.substr(value.size()-columns):value;
    text(r.x+7,r.y+(r.h-8)/2,visible,ink);
    return old!=value;
}
bool Ui::cycle(std::string_view id,SDL_FRect r,const std::vector<std::string>& items,std::size_t& selected,bool enabled) {
    if(items.empty()) return false;
    selected=std::min(selected,items.size()-1);
    const auto old=selected;
    const bool pressed=target(id,r,enabled,"Click/Enter/right for next, left for previous");
    if(enabled) {
        if(focused(id)&&(key(SDLK_LEFT)||key(SDLK_UP))) selected=(selected+items.size()-1)%items.size();
        else if(pressed||(focused(id)&&(key(SDLK_RETURN)||key(SDLK_RIGHT)||key(SDLK_DOWN)))) selected=(selected+1)%items.size();
    }
    background_control(id,r,enabled);
    text(r.x+5,r.y+(r.h-8)/2,enabled?items[selected]:"--",enabled?ink:muted,static_cast<int>(std::max(1.0F,(r.w-16)/8)));
    if(enabled) text(r.x+r.w-12,r.y+(r.h-8)/2,">",accent);
    return old!=selected;
}
bool Ui::numeric(std::string_view id,SDL_FRect r,int& value,int minimum,int maximum,int step) {
    const auto old=value;value=std::clamp(value,minimum,maximum);
    const bool pressed=target(id,r,true,"Click +/- or type digits; arrows adjust");
    const bool increase=(pressed && event_->button.x>=r.x+r.w-24) ||
        (focused(id) && (key(SDLK_UP)||key(SDLK_RIGHT)));
    const bool decrease=(pressed && event_->button.x<r.x+24) ||
        (focused(id) && (key(SDLK_DOWN)||key(SDLK_LEFT)));
    if(increase) value=static_cast<int>(std::min(static_cast<long long>(maximum),static_cast<long long>(value)+step));
    if(decrease) value=static_cast<int>(std::max(static_cast<long long>(minimum),static_cast<long long>(value)-step));
    if(!focused(id)||increase||decrease) {if(numeric_id_==id) {numeric_id_.clear();numeric_buffer_.clear();}}
    if(focused(id) && !consumed_ && event_ && event_->type==SDL_EVENT_KEY_DOWN && !event_->key.repeat) {
        const auto code=event_->key.key;
        if(code>=SDLK_0 && code<=SDLK_9) {
            if(numeric_id_!=id) {numeric_id_=id;numeric_buffer_.clear();}
            if(numeric_buffer_.size()<10) numeric_buffer_.push_back(static_cast<char>('0'+code-SDLK_0));
            consumed_=true;
        } else if(code==SDLK_BACKSPACE && numeric_id_==id) {
            if(!numeric_buffer_.empty()) numeric_buffer_.pop_back();
            consumed_=true;
        } else if(code==SDLK_RETURN && numeric_id_==id) {
            long long candidate=0;
            for(const auto digit:numeric_buffer_) candidate=candidate*10+(digit-'0');
            if(!numeric_buffer_.empty()) value=static_cast<int>(std::clamp(candidate,static_cast<long long>(minimum),static_cast<long long>(maximum)));
            numeric_id_.clear();numeric_buffer_.clear();consumed_=true;
        }
    }
    background_control(id,r,true);
    text(r.x+8,r.y+(r.h-8)/2,"-",accent);
    text(r.x+30,r.y+(r.h-8)/2,numeric_id_==id?numeric_buffer_:std::to_string(value));
    text(r.x+r.w-16,r.y+(r.h-8)/2,"+",accent);
    return old!=value;
}
void Ui::progress(SDL_FRect r,float fraction) {
    fill(r,panel);outline(r);
    fill({r.x+2,r.y+2,(r.w-4)*std::clamp(fraction,0.0F,1.0F),r.h-4},accent);
}
void Ui::scroll_panel(std::string_view id,SDL_FRect r,const std::vector<std::string>& lines,std::size_t& offset) {
    const auto rows=static_cast<std::size_t>(std::max(1.0F,std::floor((r.h-4)/14)));
    const auto max_offset=lines.size()>rows?lines.size()-rows:0;
    offset=std::min(offset,max_offset);
    (void)target(id,r,true,"Scroll with mouse wheel or arrow/page keys");
    if(focused(id)) {
        if(key(SDLK_UP) && offset>0) --offset;
        if(key(SDLK_DOWN) && offset<max_offset) ++offset;
        if(key(SDLK_PAGEUP)) offset=offset>rows?offset-rows:0;
        if(key(SDLK_PAGEDOWN)) offset=std::min(max_offset,offset+rows);
    }
    if(interactive_ && !consumed_ && event_ && event_->type==SDL_EVENT_MOUSE_WHEEL && contains(r,mouse_x_,mouse_y_)) {
        if(event_->wheel.y>0 && offset>0) --offset;
        if(event_->wheel.y<0 && offset<max_offset) ++offset;
        consumed_=true;
    }
    background_control(id,r,true);
    for(std::size_t i=offset;i<lines.size()&&i<offset+rows;++i)
        text(r.x+7,r.y+5+static_cast<float>(i-offset)*14,lines[i],ink,static_cast<int>((r.w-14)/8));
}
} // namespace retro
