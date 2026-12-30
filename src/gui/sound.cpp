#include "sound.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace retro {
namespace {
constexpr int rate=22050;
constexpr float tau=6.28318530718F;
struct Part { float start,end; unsigned milliseconds; bool noise{}; };
void append(std::vector<float>& out,Part p,float volume) {
    const auto count=static_cast<unsigned>(rate)*p.milliseconds/1000U;
    float phase=0;
    std::uint32_t seed=0x12345678U;
    for(unsigned i=0;i<count;++i) {
        const float t=static_cast<float>(i)/static_cast<float>(count);
        phase+=tau*(p.start+(p.end-p.start)*t)/static_cast<float>(rate);
        seed=seed*1664525U+1013904223U;
        const float noise=static_cast<float>((seed>>16U)&65535U)/32768.0F-1.0F;
        const float edge=std::min({1.0F,t*25.0F,(1.0F-t)*8.0F});
        const float wave=std::sin(phase);
        out.push_back(volume*edge*(p.noise?0.65F*noise+0.35F*wave:0.8F*wave+0.2F*std::sin(phase*3.0F)));
    }
}
}
Effects::~Effects() {if(stream_) SDL_DestroyAudioStream(stream_);}
void Effects::configure(const property_game::app::Preferences& settings) {
    if(stream_&&(volume_!=settings.volume||mask_!=settings.sound_mask||enabled_!=settings.sound))
        (void)SDL_ClearAudioStream(stream_);
    volume_=settings.volume;mask_=settings.sound_mask;enabled_=settings.sound;
}
void Effects::play(Cue cue,const property_game::app::Preferences& settings,bool victory) {
    configure(settings);
    if(!enabled_||volume_==0||(mask_&(1U<<static_cast<unsigned>(cue)))==0) return;
    if(!attempted_) {
        attempted_=true;
        if(SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            SDL_AudioSpec spec{};spec.format=SDL_AUDIO_F32;spec.channels=1;spec.freq=rate;
            stream_=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,nullptr,nullptr);
            if(stream_) (void)SDL_ResumeAudioStreamDevice(stream_);
        }
    }
    if(!stream_) return; // unavailable audio never prevents play
    if(SDL_GetAudioStreamQueued(stream_)>rate*static_cast<int>(sizeof(float))/2) return;
    std::vector<float> samples;
    const float level=0.25F*static_cast<float>(std::min(volume_,100U))/100.0F;
    const auto part=[&](float a,float b,unsigned ms,bool noise=false){append(samples,{a,b,ms,noise},level);};
    switch(cue) {
    case Cue::dice: for(unsigned i=0;i<7;++i) part(440,140,55,true);break;
    case Cue::step: part(740,520,25);break;
    case Cue::go: part(420,620,85);part(660,1000,100);break;
    case Cue::purchase: part(220,650,60,true);part(1350,1250,105);break;
    case Cue::receive: part(900,1250,110);break;
    case Cue::pay: part(650,280,125);break;
    case Cue::build: part(130,80,65,true);part(135,75,65,true);break;
    case Cue::bid: part(850,850,65);break;
    case Cue::gavel: part(160,65,130,true);break;
    case Cue::jail: part(550,140,150);part(950,90,150,true);break;
    case Cue::finish: if(victory) {part(430,760,140);part(760,1250,210);}else part(350,80,350);break;
    case Cue::count:return;
    }
    (void)SDL_PutAudioStreamData(stream_,samples.data(),static_cast<int>(samples.size()*sizeof(float)));
}
} // namespace retro
