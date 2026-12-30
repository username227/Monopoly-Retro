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

// Small hard objects hitting a tabletop: sparse, short resonances rather
// than bands of sustained noise. Irregular gaps lengthen as the dice settle.
struct Impact {unsigned time_ms;float pitch,strength;};
void dice_rattle(std::vector<float>& out,float level) {
    constexpr unsigned duration_ms=650;
    constexpr std::array impacts{
        Impact{0,1080,0.78F},Impact{22,1510,0.54F},Impact{46,1220,0.73F},
        Impact{79,1790,0.45F},Impact{112,960,0.82F},Impact{152,1420,0.57F},
        Impact{196,1170,0.64F},Impact{249,1660,0.48F},Impact{309,1050,0.62F},
        Impact{382,1400,0.44F},Impact{465,920,0.54F},
        Impact{592,760,0.90F},Impact{633,880,1.0F}
    };
    out.assign(static_cast<unsigned>(rate)*duration_ms/1000U,0.0F);
    for(const auto& impact:impacts) {
        const auto start=static_cast<unsigned>(rate)*impact.time_ms/1000U;
        // A fast attack, two inharmonic resonances and a low tabletop knock.
        // All components die away within a few milliseconds; the final hits
        // are slightly heavier, not louder sustained noise.
        constexpr unsigned hit_samples=static_cast<unsigned>(rate)*17U/1000U;
        std::uint32_t seed=0x792a13U+impact.time_ms;
        for(unsigned i=0;i<hit_samples&&start+i<out.size();++i) {
            const float t=static_cast<float>(i)/static_cast<float>(rate);
            const float attack=std::min(1.0F,t*4500.0F);
            seed=seed*1664525U+1013904223U;
            const float noise=static_cast<float>((seed>>16U)&65535U)/32768.0F-1.0F;
            const float hard=std::exp(-t*340.0F)*(0.52F*std::cos(tau*impact.pitch*t)
                +0.25F*std::cos(tau*impact.pitch*2.61F*t));
            const float knock=0.18F*std::exp(-t*250.0F)*std::cos(tau*impact.pitch*0.39F*t);
            const float click=0.12F*std::exp(-t*2100.0F)*noise;
            const float tail=std::min(1.0F,static_cast<float>(hit_samples-i)/22.0F);
            out[start+i]+=level*impact.strength*attack*tail*(hard+knock+click);
        }
    }
}

// A heavy steel door impact with a short, separate latch clank. Inharmonic
// decaying resonances sound metallic rather than like a descending beep.
void cell_door(std::vector<float>& out,float level) {
    constexpr unsigned milliseconds=310;
    out.assign(static_cast<unsigned>(rate)*milliseconds/1000U,0.0F);
    const auto strike=[&](unsigned offset,float strength,float scale,float decay) {
        const auto start=static_cast<unsigned>(rate)*offset/1000U;
        std::uint32_t seed=0x51e21U+offset;
        for(unsigned i=0;start+i<out.size();++i) {
            const float t=static_cast<float>(i)/static_cast<float>(rate);
            if(t>0.16F) break;
            seed=seed*1664525U+1013904223U;
            const float noise=static_cast<float>((seed>>16U)&65535U)/32768.0F-1.0F;
            const float attack=std::min(1.0F,t*3800.0F);
            const auto mode=[&](float hz,float damp){return std::cos(tau*hz*scale*t)*std::exp(-t*damp*decay);};
            const float metal=0.37F*mode(118,42)+0.23F*mode(263,54)+0.18F*mode(487,36)
                +0.12F*mode(907,63)+0.10F*mode(1483,85);
            const float tail=std::min(1.0F,(0.16F-t)*500.0F);
            out[start+i]+=level*strength*attack*tail*(metal+0.20F*noise*std::exp(-t*1400.0F));
        }
    };
    strike(0,1.0F,1.0F,1.0F);
    strike(126,0.56F,2.25F,2.1F);
    strike(148,0.38F,1.75F,2.5F);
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
    // The arrival cue supersedes stale dice/step audio, even when the
    // player skips movement or switches to instant speed.
    if(cue==Cue::jail) (void)SDL_ClearAudioStream(stream_);
    else if(SDL_GetAudioStreamQueued(stream_)>rate*static_cast<int>(sizeof(float))/2) return;
    std::vector<float> samples;
    const float level=0.25F*static_cast<float>(std::min(volume_,100U))/100.0F;
    const auto part=[&](float a,float b,unsigned ms,bool noise=false){append(samples,{a,b,ms,noise},level);};
    switch(cue) {
    case Cue::dice: dice_rattle(samples,level);break;
    case Cue::step: part(740,520,25);break;
    case Cue::go: part(420,620,85);part(660,1000,100);break;
    case Cue::purchase: part(220,650,60,true);part(1350,1250,105);break;
    case Cue::receive: part(900,1250,110);break;
    case Cue::pay: part(650,280,125);break;
    case Cue::build: part(130,80,65,true);part(135,75,65,true);break;
    case Cue::bid: part(850,850,65);break;
    case Cue::gavel: part(160,65,130,true);break;
    case Cue::jail: cell_door(samples,level);break;
    case Cue::finish: if(victory) {part(430,760,140);part(760,1250,210);}else part(350,80,350);break;
    case Cue::count:return;
    }
    (void)SDL_PutAudioStreamData(stream_,samples.data(),static_cast<int>(samples.size()*sizeof(float)));
}
} // namespace retro
