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

// A mechanical cash register: drawer latch and sliding mechanism followed
// by a struck metal bell. The bell's inharmonic modes decay independently
// while the drawer settles, rather than playing a sequence of notes.
constexpr unsigned register_duration_ms=1050;
void cash_register(std::vector<float>& out,float level) {
    constexpr unsigned duration_ms=register_duration_ms;
    out.assign(static_cast<unsigned>(rate)*duration_ms/1000U,0.0F);
    struct Click {unsigned offset;float strength,pitch;};
    constexpr std::array clicks{
        Click{0,1.0F,440},Click{18,0.45F,710},Click{42,0.32F,570},
        Click{67,0.75F,345},Click{101,0.24F,590}
    };
    for(const auto& click:clicks) {
        const auto start=static_cast<unsigned>(rate)*click.offset/1000U;
        std::uint32_t seed=0xbca921U+click.offset;
        float previous=0;
        for(unsigned i=0;i<static_cast<unsigned>(rate)*45U/1000U;++i) {
            const float t=static_cast<float>(i)/static_cast<float>(rate);
            seed=seed*1664525U+1013904223U;
            const float noise=static_cast<float>((seed>>16U)&65535U)/32768.0F-1.0F;
            const float transient=(noise-previous)*0.30F*std::exp(-t*175.0F);
            previous=noise;
            const float clack=std::exp(-t*115.0F)*(0.45F*std::cos(tau*click.pitch*t)
                +0.23F*std::cos(tau*click.pitch*2.37F*t));
            out[start+i]+=click.strength*std::min(1.0F,t*6500.0F)*(transient+clack);
        }
    }
    struct BellMode {float hz,amplitude,damping;};
    constexpr std::array bell{
        BellMode{1560,0.52F,3.5F},BellMode{2360,0.28F,5.5F},
        BellMode{3410,0.22F,9},BellMode{4870,0.11F,18},BellMode{6380,0.05F,28}
    };
    const auto strike=static_cast<unsigned>(rate)*56U/1000U;
    for(std::size_t i=strike;i<out.size();++i) {
        const float t=static_cast<float>(i-strike)/static_cast<float>(rate);
        float ring=0;
        for(const auto& mode:bell)
            ring+=mode.amplitude*std::cos(tau*mode.hz*t)*std::exp(-t*mode.damping);
        out[i]+=0.95F*std::min(1.0F,t*8500.0F)*ring;
    }
    float peak=0;
    for(const auto sample:out) peak=std::max(peak,std::abs(sample));
    const float gain=peak>0?level*2.0F/peak:0.0F;
    constexpr auto fade=static_cast<unsigned>(rate)*130U/1000U;
    for(std::size_t i=0;i<out.size();++i)
        out[i]*=gain*std::min(1.0F,static_cast<float>(out.size()-1U-i)/static_cast<float>(fade));
}

// Steel against steel: one abrupt heavy slam, bar/frame vibration, and
// a much shorter latch bounce. Wide, inharmonic modes with independent
// damping and phase avoid the pitched electronic "descending beep" sound.
void cell_door(std::vector<float>& out,float level) {
    constexpr unsigned milliseconds=540;
    out.assign(static_cast<unsigned>(rate)*milliseconds/1000U,0.0F);
    struct Mode {float hz,amplitude,damping,phase;};
    constexpr std::array modes{
        Mode{156,0.23F,85,0.1F},Mode{291,0.17F,57,1.4F},
        Mode{539,0.31F,24,0.4F},Mode{813,0.28F,31,2.2F},
        Mode{1171,0.21F,17,1.1F},Mode{1637,0.25F,24,0.8F},
        Mode{2093,0.16F,29,2.9F},Mode{2879,0.14F,40,1.9F},
        Mode{3761,0.10F,52,0.2F},Mode{4837,0.08F,74,2.5F}
    };
    const auto strike=[&](unsigned offset,float strength,float scale,float damping) {
        const auto start=static_cast<unsigned>(rate)*offset/1000U;
        std::uint32_t seed=0x51e21U+offset;
        float previous=0;
        for(unsigned i=0;start+i<out.size();++i) {
            const float t=static_cast<float>(i)/static_cast<float>(rate);
            seed=seed*1664525U+1013904223U;
            const float noise=static_cast<float>((seed>>16U)&65535U)/32768.0F-1.0F;
            // Bright, broadband contact transient plus the weight of the door.
            const float contact=(noise-previous)*0.48F*std::exp(-t*270.0F*damping);
            previous=noise;
            const float weight=0.40F*std::cos(tau*87.0F*t)*std::exp(-t*85.0F*damping);
            float metal=0;
            for(const auto& mode:modes)
                metal+=mode.amplitude*std::sin(tau*mode.hz*scale*t+mode.phase)
                    *std::exp(-t*mode.damping*damping);
            const float attack=std::min(1.0F,t*6500.0F);
            out[start+i]+=strength*attack*(contact+weight+metal);
        }
    };
    strike(0,1.0F,1.0F,1.0F);      // frame slam
    strike(13,0.44F,1.07F,1.8F);   // bars flex against the frame
    strike(32,0.26F,0.96F,2.8F);
    strike(78,0.55F,1.21F,2.4F);   // latch snaps home
    strike(101,0.24F,1.35F,3.5F);  // short latch bounce

    // Quiet early reflections suggest a hard cell wall without a long echo.
    constexpr auto delay1=static_cast<unsigned>(rate)*19U/1000U;
    constexpr auto delay2=static_cast<unsigned>(rate)*43U/1000U;
    for(auto i=out.size();i-->delay1;) {
        out[i]+=0.17F*out[i-delay1];
        if(i>=delay2) out[i]+=0.10F*out[i-delay2];
    }
    float peak=0;
    for(auto& sample:out) peak=std::max(peak,std::abs(sample));
    // A jail impact is intentionally more prominent than a token step.
    // Fade the near-silent tail and bound the peak even at maximum volume.
    const auto gain=peak>0?level*3.2F/peak:0.0F; // jail only; max peak 0.8 at full volume
    constexpr auto fade=static_cast<unsigned>(rate)*50U/1000U;
    for(std::size_t i=0;i<out.size();++i)
        out[i]*=gain*std::min(1.0F,static_cast<float>(out.size()-1U-i)/static_cast<float>(fade));
}

}
Effects::~Effects() {if(stream_) SDL_DestroyAudioStream(stream_);}
void Effects::configure(const property_game::app::Preferences& settings) {
    if(stream_&&(volume_!=settings.volume||mask_!=settings.sound_mask||enabled_!=settings.sound)) {
        (void)SDL_ClearAudioStream(stream_);
        go_priority_until_=0;
    }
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
    // Do not queue stale footsteps behind the register, or interrupt its bell.
    if(cue==Cue::step&&SDL_GetTicks()<go_priority_until_) return;
    // The arrival cue supersedes stale dice/step audio, even when the
    // player skips movement or switches to instant speed.
    if(cue==Cue::jail||cue==Cue::go) {
        (void)SDL_ClearAudioStream(stream_);
        go_priority_until_=cue==Cue::go?SDL_GetTicks()+register_duration_ms:0;
    }
    else if(SDL_GetAudioStreamQueued(stream_)>rate*static_cast<int>(sizeof(float))/2) return;
    std::vector<float> samples;
    const float level=0.25F*static_cast<float>(std::min(volume_,100U))/100.0F;
    const auto part=[&](float a,float b,unsigned ms,bool noise=false){append(samples,{a,b,ms,noise},level);};
    switch(cue) {
    case Cue::dice: dice_rattle(samples,level);break;
    case Cue::step: part(740,520,25);break;
    case Cue::go: cash_register(samples,level);break;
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
