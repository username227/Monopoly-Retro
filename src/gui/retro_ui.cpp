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
    palette_mode_=PaletteMode::dark;
    event_=e; consumed_=false; interactive_=true; current_.clear(); help_.clear(); edit_seen_=false;
    popup_seen_=popup_pointer_=false;
    if(e && e->type==SDL_EVENT_WINDOW_FOCUS_LOST) {dragging_=false;dismiss_dropdown();}
    if(e && e->type==SDL_EVENT_MOUSE_MOTION) {mouse_x_=e->motion.x;mouse_y_=e->motion.y;}
    if(e && e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {mouse_x_=e->button.x;mouse_y_=e->button.y;}
    if(e&&popup_) {
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN||e->type==SDL_EVENT_MOUSE_BUTTON_UP||e->type==SDL_EVENT_MOUSE_WHEEL) {
            const bool button=e->type!=SDL_EVENT_MOUSE_WHEEL;
            const float px=button?e->button.x:mouse_x_,py=button?e->button.y:mouse_y_;
            if(contains(popup_->rect,px,py)) popup_pointer_=consumed_=true;
            else if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN&&!contains(popup_->anchor,px,py)) dismiss_dropdown();
        }
        if(e->type==SDL_EVENT_KEY_DOWN&&!e->key.repeat&&e->key.key==SDLK_ESCAPE) {
            dismiss_dropdown();consumed_=true;
        }
    }
    if(e && e->type==SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key==SDLK_TAB) {
        dismiss_dropdown();
        advance_focus((e->key.mod&SDL_KMOD_SHIFT)!=0);consumed_=true;
    }
}
void Ui::end() {
    // Paint the expanded control after every ordinary control regardless of
    // its declaration order. Its pointer events were reserved at begin().
    if(popup_&&popup_seen_&&!dropdown_.empty()) {
        const auto palette=palette_mode_;
        palette_mode_=popup_->palette;
        const auto r=popup_->rect;
        fill(r,colors().control);outline(r,colors().accent);
        for(std::size_t i=0;i<popup_->items.size();++i) {
            const SDL_FRect row{r.x+1,r.y+1+static_cast<float>(i)*22,r.w-2,22};
            if(i==popup_->selected) fill(row,colors().border);
            text(row.x+6,row.y+7,popup_->items[i],i==popup_->selected?colors().selected_ink:colors().ink,static_cast<int>((row.w-12)/8));
        }
        palette_mode_=palette;
    } else dismiss_dropdown();
    if(std::find(current_.begin(),current_.end(),focus_)==current_.end())
        focus_=current_.empty()?"":current_.front();
    previous_=current_;
    if(!edit_seen_ || focus_!=edit_id_) clear_edit();
    if(auto* window=SDL_GetRenderWindow(renderer_)) {
        if(editing()&&!SDL_TextInputActive(window)) (void)SDL_StartTextInput(window);
        else if(!editing()&&SDL_TextInputActive(window)) (void)SDL_StopTextInput(window);
    }
    if(focus_!=numeric_id_) {numeric_id_.clear();numeric_buffer_.clear();}
}
void Ui::clear_edit() {edit_id_.clear();edit_snapshot_.clear();caret_=anchor_=scroll_=0;dragging_=false;}
bool Ui::dismiss_dropdown() {
    const bool was_open=!dropdown_.empty();
    dropdown_.clear();popup_.reset();return was_open;
}
void Ui::reset_focus() {clear_edit();focus_.clear();previous_.clear();dismiss_dropdown();numeric_id_.clear();numeric_buffer_.clear();}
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
    fill(r,palette_mode_==PaletteMode::light_center?colors().surface:colors().control);
    outline(r,colors().accent);fill({r.x+1,r.y+1,r.w-2,22},colors().border);
    text(r.x+10,r.y+8,title,colors().selected_ink,static_cast<int>((r.w-20)/8));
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
    fill(r,enabled?colors().control:colors().surface);
    outline(r,focused(id)?colors().focus:enabled?colors().border:colors().muted);
}
bool Ui::button(std::string_view id,SDL_FRect r,std::string_view label,bool enabled,std::string_view help) {
    const bool pressed=target(id,r,enabled,help);
    background_control(id,r,enabled);
    text(r.x+7,r.y+(r.h-8)/2,label,enabled?colors().ink:colors().muted,static_cast<int>((r.w-14)/8));
    return pressed || (enabled && focused(id) && key(SDLK_RETURN));
}
bool Ui::checkbox(std::string_view id,SDL_FRect r,std::string_view label,bool& value) {
    const bool pressed=target(id,r,true,{});
    const bool changed=pressed || (focused(id) && (key(SDLK_RETURN)||key(SDLK_SPACE)));
    if(changed) value=!value;
    background_control(id,{r.x,r.y,18,18},true);
    if(value) text(r.x+5,r.y+5,"X",colors().accent);
    text(r.x+26,r.y+5,label,colors().ink,static_cast<int>((r.w-26)/8));
    return changed;
}
bool Ui::list(std::string_view id,SDL_FRect r,const std::vector<std::string>& items,
              std::size_t& selected,std::size_t& offset,bool* activated,const std::vector<bool>* enabled) {
    if(activated) *activated=false;
    const auto old=selected;
    const auto rows=static_cast<std::size_t>(std::max(1.0F,std::floor((r.h-4)/22)));
    if(items.empty()) { selected=offset=0;background_control(id,r,false);return false; }
    selected=std::min(selected,items.size()-1);
    offset=std::min(offset,items.size()>rows?items.size()-rows:0);
    const bool pressed=target(id,r,true,{});
    if(pressed) {
        const auto row=static_cast<std::size_t>(std::max(0.0F,event_->button.y-r.y-2)/22);
        if(row<rows && offset+row<items.size()) {selected=offset+row;if(activated) *activated=event_->button.clicks>=2;}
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
        if(i==selected) fill({r.x+2,y,r.w-4,21},colors().border);
        text(r.x+7,y+7,items[i],enabled&&!(*enabled)[i]?colors().muted:i==selected?colors().selected_ink:colors().ink,static_cast<int>((r.w-14)/8));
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
    text(r.x+7,r.y+(r.h-8)/2,items[selected],colors().ink,static_cast<int>((r.w-36)/8));
    text(r.x+r.w-26,r.y+(r.h-8)/2,"v",colors().accent);
    if(dropdown_==id && focused(id)) {
        const SDL_FRect popup{r.x,r.y+r.h,r.w,static_cast<float>(items.size())*22+2};
        // A click inside a previously expanded popup is reserved before
        // any widget is evaluated, including widgets earlier in the frame.
        if(popup_pointer_&&event_->type==SDL_EVENT_MOUSE_BUTTON_DOWN&&event_->button.button==SDL_BUTTON_LEFT) {
            for(std::size_t i=0;i<items.size();++i) {
                const SDL_FRect row{popup.x+1,popup.y+1+static_cast<float>(i)*22,popup.w-2,22};
                if(contains(row,event_->button.x,event_->button.y)) {selected=i;dismiss_dropdown();break;}
            }
        }
        if(dropdown_==id) {
            popup_=Popup{popup,r,palette_mode_,items,selected};popup_seen_=true;
        }
    } else if(dropdown_==id) dismiss_dropdown();
    return old!=selected;
}
bool Ui::edit(std::string_view id,SDL_FRect r,std::string& value,std::size_t maximum,bool pressed,bool digits_only) {
    const auto old=value;
    const auto columns=static_cast<std::size_t>(std::max(1.0F,std::floor((r.w-14)/8)));
    const bool active=focused(id);
    if(active) {
        edit_seen_=true;
        if(edit_id_!=id || edit_snapshot_!=value) {
            clear_edit();edit_id_=id;caret_=anchor_=value.size();
            scroll_=!pressed&&value.size()>=columns?value.size()-columns+1:0;
        }
        const auto point=[&](float x) {
            const float column=std::floor((x-r.x-7)/8+0.5F);
            if(column<0) return scroll_>0?scroll_-1:std::size_t{0};
            return std::min(value.size(),scroll_+static_cast<std::size_t>(column));
        };
        const auto range=[&] {return std::minmax(caret_,anchor_);};
        const auto replace=[&](std::string_view input,bool erase_empty=false) {
            const auto [lo,hi]=range();
            std::string accepted;
            const auto remaining=value.size()-(hi-lo);
            for(const char c:input) {
                if(remaining+accepted.size()>=maximum) break;
                if(digits_only?(c>='0'&&c<='9'):(c>=32&&c<=126)) accepted.push_back(c);
            }
            if(accepted.empty()&&!erase_empty) return;
            value.replace(lo,hi-lo,accepted);caret_=anchor_=lo+accepted.size();
        };
        if(pressed) {
            const auto p=point(event_->button.x);
            caret_=p;
            if((SDL_GetModState()&SDL_KMOD_SHIFT)==0) anchor_=p;
            if(event_->button.clicks>=2) {
                const auto word=[](char c){return c!=' ';};
                anchor_=caret_;
                while(anchor_>0&&word(value[anchor_-1])) --anchor_;
                while(caret_<value.size()&&word(value[caret_])) ++caret_;
            }
            dragging_=true;
        } else if(event_&&!consumed_) {
            if(event_->type==SDL_EVENT_MOUSE_MOTION&&dragging_) {
                if((event_->motion.state&SDL_BUTTON_LMASK)!=0) caret_=point(event_->motion.x);
                else dragging_=false;
                consumed_=true;
            } else if(event_->type==SDL_EVENT_MOUSE_BUTTON_UP&&event_->button.button==SDL_BUTTON_LEFT&&dragging_) {
                dragging_=false;consumed_=true;
            } else if(event_->type==SDL_EVENT_TEXT_INPUT) {
                if(event_->text.text) replace(event_->text.text);
                consumed_=true;
            } else if(event_->type==SDL_EVENT_KEY_DOWN) {
                const auto code=event_->key.key;
                const bool ctrl=(event_->key.mod&SDL_KMOD_CTRL)!=0, shift=(event_->key.mod&SDL_KMOD_SHIFT)!=0;
                const auto move=[&](std::size_t p){caret_=p;if(!shift) anchor_=p;};
                const auto left=[&] {
                    auto p=caret_;
                    if(p>0) --p;
                    if(ctrl) {while(p>0&&value[p]==' ') --p;while(p>0&&value[p-1]!=' ') --p;}
                    return p;
                };
                const auto right=[&] {
                    auto p=caret_;
                    if(p<value.size()) ++p;
                    if(ctrl) {while(p<value.size()&&value[p]!=' ') ++p;while(p<value.size()&&value[p]==' ') ++p;}
                    return p;
                };
                bool handled=true;
                if(ctrl&&code==SDLK_A) {anchor_=0;caret_=value.size();}
                else if(ctrl&&(code==SDLK_C||code==SDLK_X)) {
                    const auto [lo,hi]=range();
                    if(lo!=hi&&SDL_SetClipboardText(value.substr(lo,hi-lo).c_str())&&code==SDLK_X) replace("",true);
                } else if(ctrl&&code==SDLK_V) {
                    if(char* clipboard=SDL_GetClipboardText()) {replace(clipboard);SDL_free(clipboard);}
                } else if(code==SDLK_LEFT) move(!shift&&caret_!=anchor_?range().first:left());
                else if(code==SDLK_RIGHT) move(!shift&&caret_!=anchor_?range().second:right());
                else if(code==SDLK_HOME) move(0);
                else if(code==SDLK_END) move(value.size());
                else if(code==SDLK_BACKSPACE||code==SDLK_DELETE) {
                    if(caret_==anchor_) anchor_=code==SDLK_BACKSPACE?left():right();
                    replace("",true);
                } else handled=false;
                if(handled) consumed_=true;
            }
        }
        // Reserve a pixel for the caret; keep selection and cursor in view.
        if(caret_<scroll_) scroll_=caret_;
        if(caret_>=scroll_+columns) scroll_=caret_-columns+1;
        scroll_=std::min(scroll_,value.size());
        edit_snapshot_=value;
    }
    background_control(id,r,true);
    const auto start=active?scroll_:std::size_t{0};
    const float x=r.x+7,y=r.y+(r.h-8)/2;
    const auto visible=value.substr(start,columns);
    if(active) {
        const auto lo=std::max(std::min(caret_,anchor_),start);
        const auto hi=std::min(std::max(caret_,anchor_),start+visible.size());
        if(lo<hi) fill({x+static_cast<float>(lo-start)*8,y-2,static_cast<float>(hi-lo)*8,12},colors().text_selection);
    }
    text(x,y,visible,colors().ink);
    if(active) fill({x+static_cast<float>(caret_-start)*8,y-2,1,12},colors().focus);
    return old!=value;
}
bool Ui::entry(std::string_view id,SDL_FRect r,std::string& value,std::size_t maximum,std::string_view help) {
    const bool pressed=target(id,r,true,help.empty()?"Type, drag to select, Ctrl+A/C/X/V, arrows, Home/End":help);
    return edit(id,r,value,maximum,pressed);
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
    text(r.x+5,r.y+(r.h-8)/2,enabled?items[selected]:"--",enabled?colors().ink:colors().muted,static_cast<int>(std::max(1.0F,(r.w-16)/8)));
    if(enabled) text(r.x+r.w-12,r.y+(r.h-8)/2,">",colors().accent);
    return old!=selected;
}
bool Ui::numeric(std::string_view id,SDL_FRect r,int& value,int minimum,int maximum,int step) {
    const auto old=value;value=std::clamp(value,minimum,maximum);
    const bool pressed=target(id,r,true,"Click +/- or edit number; Enter applies, up/down adjusts");
    const SDL_FRect field{r.x+24,r.y,r.w-48,r.h};
    const bool increase=(pressed&&event_->button.x>=r.x+r.w-24)||(focused(id)&&key(SDLK_UP));
    const bool decrease=(pressed&&event_->button.x<r.x+24)||(focused(id)&&key(SDLK_DOWN));
    if(increase) value=static_cast<int>(std::min(static_cast<long long>(maximum),static_cast<long long>(value)+step));
    if(decrease) value=static_cast<int>(std::max(static_cast<long long>(minimum),static_cast<long long>(value)-step));
    if(focused(id)) {
        if(numeric_id_!=id||increase||decrease) {numeric_id_=id;numeric_buffer_=std::to_string(value);}
        if(key(SDLK_RETURN)) {
            long long candidate=0;
            for(const auto digit:numeric_buffer_) candidate=candidate*10+(digit-'0');
            if(!numeric_buffer_.empty()) value=static_cast<int>(std::clamp(candidate,static_cast<long long>(minimum),static_cast<long long>(maximum)));
            numeric_buffer_=std::to_string(value);
        }
    }
    background_control(id,r,true);
    text(r.x+8,r.y+(r.h-8)/2,"-",colors().accent);
    text(r.x+r.w-16,r.y+(r.h-8)/2,"+",colors().accent);
    auto display=focused(id)?numeric_buffer_:std::to_string(value);
    (void)edit(id,field,display,10,pressed&&!increase&&!decrease,true);
    if(focused(id)) numeric_buffer_=std::move(display);
    return old!=value;
}
void Ui::progress(SDL_FRect r,float fraction) {
    fill(r,colors().control);outline(r);
    fill({r.x+2,r.y+2,(r.w-4)*std::clamp(fraction,0.0F,1.0F),r.h-4},colors().accent);
}
void Ui::scroll_panel(std::string_view id,SDL_FRect r,const std::vector<std::string>& lines,std::size_t& offset,bool centered) {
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
    const float top=centered&&lines.size()<=rows?
        r.y+(r.h-static_cast<float>(lines.size())*14)/2:r.y+5;
    for(std::size_t i=offset;i<lines.size()&&i<offset+rows;++i) {
        const float x=centered?std::max(r.x+7,r.x+(r.w-static_cast<float>(lines[i].size())*8)/2):r.x+7;
        text(x,top+static_cast<float>(i-offset)*14,lines[i],colors().ink,static_cast<int>((r.w-14)/8));
    }
}
} // namespace retro
