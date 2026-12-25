#include "audio/WorldAudio.h"
#include <algorithm>
#include <cmath>
#include <limits>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace Audio {
namespace {
constexpr float pi=3.14159265358979323846f;
float noise(uint32_t& s){s^=s<<13;s^=s>>17;s^=s<<5;return float(s>>8)*(2.f/16777215.f)-1.f;}
float unit(float x){return std::clamp(x,0.f,1.f);}
constexpr unsigned index(Sound s){return static_cast<unsigned>(s);}
constexpr unsigned count=index(Sound::Count);
constexpr unsigned loopStart=index(Sound::Wind);
constexpr unsigned thunderIndex=index(Sound::Thunder);
static_assert(thunderIndex==loopStart+loops&&count==thunderIndex+2);
constexpr unsigned thunderBuffer=loopStart*variants+loops+recordTracks;
constexpr unsigned batBuffer=thunderBuffer+variants;
constexpr unsigned extraResonatorVoices=loopStart-index(Sound::Resonator_Bell);
bool finite(glm::vec3 p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
}
std::vector<int16_t> synthesize(Sound sound,unsigned variant){
    unsigned k=index(sound); if(k>=count)return {};
    const bool loop=k>=loopStart&&k<thunderIndex;
    constexpr float durations[]={.19f,.19f,.26f,.23f,.26f,.27f,.48f,.24f,.34f,1.35f,.65f,.75f,.5f,.85f,.65f,.5f,.8f,.65f,.09f,.16f,.32f,.24f,.22f,.33f,.55f,.55f,.27f,.30f,.25f,.48f,.38f,.85f,1.1f,.85f,.35f,.35f,.42f,.9f,.48f,.42f,1.05f,.95f,1.05f,1.1f,.26f,.48f,.55f,.42f,.22f,.12f,.24f,.85f,.38f,.31f,.22f,.19f,.23f,.20f,.34f,.44f,.24f,.18f,.40f,.30f,.29f,.42f,.45f,.85f,.52f,.34f,.85f,.78f,.46f,1.45f,.65f,.74f,.52f,.45f,.27f,.22f,.18f,.84f,.64f,.72f,.52f,.42f,4.f,4.f,4.f,4.f,32.f,1.72f,.22f};
    static_assert(sizeof(durations)/sizeof(float)==count);
    const float duration=durations[k]; const unsigned n=unsigned(duration*sampleRate);
    // Inserting instrument voices before the loop group must not change
    // the existing wind, rain, underwater or surf noise.
    const unsigned stableNoiseKey=loop?k-extraResonatorVoices:k;
    std::vector<int16_t> pcm(n); uint32_t rng=0x32fe74u+7919u*stableNoiseKey+107u*variant;
    if(sound==Sound::Thunder)rng=0xa6518c37u+0x24d53u*(variant%variants);
    float low=0,slow=0,phase=0,body=0;const float shift=1.f+.09f*(float(variant%variants)-1.5f);
    for(unsigned i=0;i<n;++i){
        float t=float(i)/sampleRate,u=t/duration,w=noise(rng);low+=.12f*(w-low);slow+=.012f*(w-slow);float high=w-low;
        float envelope=std::min(1.f,t/.009f)*std::pow(1.f-u,2.f),v=0;
        auto tone=[&](float f){phase+=2*pi*f*shift/sampleRate;return std::sin(phase);};
        switch(sound){
            case Sound::Grass:v=(.65f*high+.8f*low)*(.65f+.35f*std::sin(t*87.f))*envelope;break;
            case Sound::Stone:v=(.7f*high+.45f*tone(210.f))*envelope*std::exp(-10*t);break;
            case Sound::Sand:v=(.95f*high+.4f*low)*envelope*(.6f+.4f*std::sin(t*54));break;
            case Sound::Wood:v=(.45f*high+.65f*tone(120.f+70.f*std::exp(-20*t)))*envelope*std::exp(-8*t);break;
            case Sound::Snow:v=(.6f*high+.8f*low)*envelope*(.55f+.45f*std::sin(t*110));break;
            case Sound::Metal:v=(.22f*high+.45f*tone(680.f)+.25f*std::sin(2.71f*phase))*envelope;break;
            case Sound::Splash:v=(.65f*high+.85f*low+.16f*tone(160.f+900.f*u))*envelope;break;
            case Sound::Hit:v=(.4f*high+.75f*tone(130.f-65.f*u))*envelope;break;
            case Sound::Sting:v=(.4f*high+.4f*tone(750.f+700.f*std::sin(t*28.f)))*envelope;break;
            case Sound::Boom:v=(.35f*high+1.5f*slow+.75f*tone(85.f-50.f*u))*std::exp(-4*t)*envelope;break;
            case Sound::Bird:v=.65f*tone(1700.f+950.f*std::sin(t*18.f))*envelope*std::pow(std::max(0.f,std::sin(t*29.f)),2.f);break;
            case Sound::Bat:{
                // Two short downward ultrasonic-inspired chirps shifted into
                // the audible band. Independent of the existing bird samples.
                const float pulse=std::pow(std::max(0.f,std::sin(t*47.f)),5.f);
                v=(.58f*tone(4300.f-1900.f*u)+.07f*high)*envelope*pulse;break;
            }
            case Sound::Cricket:v=.4f*tone(3900.f)*envelope*std::pow(std::max(0.f,std::sin(t*44.f)),3.f);break;
            case Sound::Pig:case Sound::Cow:case Sound::Sheep:case Sound::Horse:case Sound::Hostile:{float f=sound==Sound::Cow?95.f:sound==Sound::Pig?180.f:sound==Sound::Sheep?240.f:sound==Sound::Horse?155.f:68.f;float a=tone(f*(1.f+.23f*std::sin(t*14.f)-.15f*u));v=(.53f*a+.19f*std::sin(2*phase)+.12f*std::sin(3*phase)+.28f*low)*envelope*(.75f+.25f*std::sin(t*37.f));break;}
            case Sound::Dolphin:v=.53f*tone(2100.f+1800.f*std::sin(t*9.f))*envelope*(.5f+.5f*std::sin(t*42.f));break;
            case Sound::Click:v=(.5f*high+.4f*tone(540.f))*envelope;break;
            case Sound::Pickup:v=(.50f*tone(520.f+850.f*u)+.16f*high)*envelope;break;
            case Sound::Glass:v=(.46f*high+.28f*tone(1800.f)+.20f*std::sin(1.57f*phase))*envelope*std::exp(-6*t);break;
            case Sound::Gravel:v=(.85f*high+.25f*low)*envelope*(.4f+.6f*std::abs(std::sin(t*93.f)));break;
            case Sound::Cloth:v=(.28f*high+1.1f*low)*envelope;break;
            case Sound::Ice:v=(.45f*high+.3f*tone(850.f+1500.f*u))*envelope;break;
            case Sound::Door:case Sound::Chest:v=(.5f*tone(95.f+160.f*u+30.f*std::sin(t*35.f))+.32f*high)*envelope*(.4f+.6f*std::abs(std::sin(t*19.f)));break;
            case Sound::Eat:v=(.72f*high+.65f*low)*envelope*(.3f+.7f*std::abs(std::sin(t*33.f)));break;
            case Sound::Swallow:v=(.45f*tone(190.f-100.f*u)+.65f*low)*envelope;break;
            case Sound::Throw:v=(.65f*high+.2f*tone(400.f-250.f*u))*envelope;break;
            case Sound::Potion:v=(.55f*high+.38f*tone(1600.f+700.f*std::sin(t*80.f))+.25f*low)*envelope;break;
            case Sound::Ignite:case Sound::Fire:v=(.85f*high+.65f*low)*envelope*(.3f+.7f*std::pow(std::abs(std::sin(t*70.f)),4.f));break;
            case Sound::Portal:v=(.50f*tone(85.f+160.f*u+35.f*std::sin(t*11.f))+.22f*std::sin(1.5f*phase)+.24f*low)*envelope;break;
            case Sound::Enchant:case Sound::Trade:case Sound::Craft:{float f=sound==Sound::Enchant?620.f:sound==Sound::Trade?420.f:240.f;v=(.45f*tone(f*(1.f+.5f*std::floor(u*3.f)))+.22f*std::sin(2.01f*phase)+.18f*high)*envelope;break;}
            case Sound::Hurt:case Sound::Death:v=(.52f*tone((sound==Sound::Death?170.f:210.f)*(1.f-.65f*u))+.35f*low+.2f*high)*envelope;break;
            case Sound::Skeleton:v=(.55f*high+.42f*tone(460.f))*envelope*std::pow(std::abs(std::sin(t*52.f)),4.f);break;
            case Sound::Spider:v=(.65f*high+.26f*tone(870.f-370.f*u))*envelope;break;
            case Sound::Colossus:case Sound::Stalker:case Sound::Moon:case Sound::Sun:{float f=sound==Sound::Colossus?49.f:sound==Sound::Stalker?88.f:sound==Sound::Moon?440.f:330.f;v=(.49f*tone(f*(1.f+.2f*std::sin(t*13.f)))+.23f*std::sin(1.5f*phase)+.35f*slow)*envelope;break;}
            case Sound::Fish:case Sound::Jelly:case Sound::Squid:case Sound::Turtle:v=(.45f*tone(130.f+600.f*u+80.f*float(k%4))+.55f*low)*envelope*(.3f+.7f*std::abs(std::sin(t*39.f)));break;
            case Sound::Hoof:v=(.62f*tone(140.f)+.48f*high)*envelope*std::exp(-9*t);break;
            case Sound::Switch:v=(.65f*high+.35f*tone(880.f))*envelope;break;
            case Sound::Experience:v=(.55f*tone(850.f+750.f*u)+.18f*std::sin(2.01f*phase))*envelope;break;
            case Sound::LevelUp:v=(.54f*tone(440.f*std::pow(1.2599f,std::floor(u*5.f)))+.20f*std::sin(2.f*phase))*envelope;break;
            case Sound::Furnace:v=(.5f*high+.32f*tone(300.f+100.f*u)+.4f*low)*envelope;break;
            case Sound::Piston:v=(.72f*tone(110.f+240.f*std::sin(pi*u))+.52f*high)*envelope;break;
            case Sound::Drop:v=(.45f*high+.30f*tone(340.f-160.f*u))*envelope;break;
            case Sound::Trash:v=(.35f*high+.48f*tone(410.f-260.f*u))*envelope;break;
            case Sound::InventoryOpen:v=(.32f*high+.36f*low+.32f*tone(260.f+170.f*u))*envelope;break;
            case Sound::InventoryClose:v=(.42f*low+.45f*tone(310.f-200.f*u))*envelope;break;
            case Sound::Equip:v=(.48f*high+.38f*tone(740.f)+.20f*std::sin(2.51f*phase))*envelope;break;
            case Sound::ToolBreak:v=(.72f*high+.28f*tone(420.f-280.f*u))*envelope*(.3f+.7f*std::abs(std::sin(t*51.f)));break;
            case Sound::BlockCrack:v=(.75f*high+.26f*low)*envelope*std::exp(-5*t);break;
            case Sound::Jump:v=(.42f*low+.30f*high+.32f*tone(140.f+90.f*u))*envelope;break;
            case Sound::Lava:v=(.55f*low+.28f*tone(120.f+210.f*std::sin(pi*u))+.23f*high)*envelope;break;
            case Sound::Mud:v=(.9f*low+.28f*tone(110.f+100.f*u))*envelope;break;
            case Sound::Slime:v=(.55f*tone(160.f+400.f*std::sin(pi*u))+.5f*low)*envelope;break;
            case Sound::Crystal:v=(.42f*tone(1700.f)+.25f*std::sin(1.41f*phase)+.17f*high)*envelope;break;
            case Sound::Axolotl:v=(.45f*low+.24f*tone(210.f+520.f*u))*envelope;break;
            case Sound::Cat:v=(.62f*tone(520.f+220.f*std::sin(pi*u)-220.f*u)+.20f*std::sin(2.f*phase)+.12f*low)*envelope;break;
            case Sound::Dog:v=(.5f*tone(150.f+170.f*std::exp(-14.f*t))+.28f*std::sin(2.f*phase)+.35f*low)*envelope;break;
            case Sound::Rabbit:v=(.4f*tone(690.f+250.f*u)+.4f*high)*envelope;break;
            case Sound::GiantJelly:v=(.55f*tone(85.f+95.f*std::sin(pi*u))+.6f*slow)*envelope;break;
            case Sound::SlimeJelly:v=(.5f*tone(110.f+360.f*std::sin(pi*u))+.5f*low)*envelope;break;
            case Sound::Chicken:v=(.45f*tone(470.f+240.f*std::sin(t*32.f))+.23f*std::sin(2.f*phase)+.23f*low)*envelope*(.25f+.75f*std::pow(std::abs(std::sin(t*22.f)),3.f));break;
            case Sound::Music:{
                // Original sparse ambient piece; four 8-second chords with staggered plucks.
                // Absolute note phases + per-note attack/release, no per-frame synthesis.
                constexpr int notes[4][4]={{48,55,64,71},{45,52,60,67},{41,48,57,64},{43,50,59,62}};
                unsigned chord=std::min(3u,unsigned(t/8.f));float local=t-float(chord)*8.f;
                for(unsigned j=0;j<4;++j){float age=local-float(j)*.62f;if(age<0.f)continue;
                    float f=440.f*std::exp2(float(notes[chord][j]-69)/12.f);
                    float env=std::min(1.f,age/.18f)*std::exp(-age*(j==0?.22f:.46f))*std::min(1.f,(8.f-local)/1.2f);
                    float a=2*pi*f*age;
                    v+=env*(.24f*std::sin(a)+.075f*std::sin(2.f*a)+.025f*std::sin(3.f*a));
                }
                v*=std::min({1.f,t/1.2f,(duration-t)/1.5f});break;
            }
            case Sound::SporeCrawler:v=(.45f*low+.2f*tone(72.f+140.f*u)+.18f*high)*envelope*(.25f+.75f*std::pow(std::abs(std::sin(pi*(3.f*u+4.f*u*u))),3.f));break;
            case Sound::RiftScarab:v=(.30f*tone(640.f-280.f*u)+.22f*std::sin(1.71f*phase)+.16f*std::sin(2.53f*phase)+.12f*high)*envelope;break;
            case Sound::Witch:v=(.52f*tone(320.f+150.f*std::sin(t*22.f))+.23f*std::sin(2.f*phase)+.2f*low)*envelope*(.5f+.5f*std::abs(std::sin(t*20.f)));break;
            // Исходные синтезированные формы: высота задаётся голосу,
            // а не случайному варианту семпла.
            case Sound::Resonator_Harp: {
                const float a=2*pi*184.9972f*t;
                v=(.63f*std::sin(a)+.23f*std::sin(2.f*a)*std::exp(-5.f*t)+.11f*std::sin(3.f*a))*envelope;
                break;
            }
            case Sound::Resonator_Bass: {
                const float a=2*pi*92.4986f*t;
                v=(.7f*std::sin(a)+.22f*std::sin(2.f*a)+.08f*std::sin(4.f*a))*envelope;
                break;
            }
            case Sound::Resonator_Drum:v=(.72f*std::sin(2*pi*(78.f*t+2.6f*(1.f-std::exp(-25.f*t))))+.16f*low)*envelope;break;
            case Sound::Resonator_Snare:v=(.70f*high+.23f*std::sin(2*pi*190.f*t))*envelope*std::exp(-6.f*t);break;
            case Sound::Resonator_Tick:v=(.33f*high+.35f*std::sin(2*pi*1160.f*t)+.14f*std::sin(2*pi*1810.f*t))*envelope*std::exp(-12.f*t);break;
            // Original additive timbres. The nominal note matches the old
            // resonator (or an octave of it); semitone pitch is set at playback.
            // No recorded samples and no per-event synthesis.
            case Sound::Resonator_Bell: {
                const float a=2*pi*369.9944f*t;
                v=(.55f*std::sin(a)*std::exp(-1.35f*t)
                    +.24f*std::sin(2.61f*a)*std::exp(-5.8f*t)
                    +.15f*std::sin(4.19f*a)*std::exp(-10.f*t)
                    +.055f*std::sin(5.42f*a)*std::exp(-22.f*t))*envelope;
                break;
            }
            case Sound::Resonator_Flute: {
                const float a=2*pi*369.9944f*t+.075f*std::sin(2*pi*5.1f*t);
                const float breath=std::min(1.f,t/.040f);
                v=(.72f*std::sin(a)+.14f*std::sin(2.f*a)+.033f*std::sin(4.f*a))
                    *breath*envelope;
                break;
            }
            case Sound::Resonator_Chime: {
                const float a=2*pi*739.9888f*t;
                v=(.59f*std::sin(a)*std::exp(-2.1f*t)
                    +.23f*std::sin(2.19f*a)*std::exp(-8.1f*t)
                    +.069f*std::sin(3.42f*a)*std::exp(-19.f*t))*envelope;
                break;
            }
            case Sound::Resonator_Guitar: {
                const float a=2*pi*184.9972f*t;
                v=(.62f*std::sin(a)*std::exp(-1.75f*t)
                    +.21f*std::sin(2.f*a)*std::exp(-5.3f*t)
                    +.12f*std::sin(3.f*a)*std::exp(-12.f*t)
                    -.072f*std::sin(5.f*a)*std::exp(-20.f*t))*envelope;
                break;
            }
            case Sound::Resonator_Xylophone: {
                const float a=2*pi*369.9944f*t;
                v=(.77f*std::sin(a)*std::exp(-5.f*t)
                    +.23f*std::sin(3.83f*a)*std::exp(-18.f*t)
                    +.085f*std::sin(5.92f*a)*std::exp(-41.f*t))*envelope;
                break;
            }
            case Sound::Thunder: {
                // Original filtered-noise crack and three overlapping rolls.
                // Shape envelopes continuously; the tail returns gently to zero.
                body+=.034f*(w-body);
                const auto roll=[](float age,float attack,float decay){
                    if(age<=0.f)return 0.f;
                    const float ramp=unit(age/attack);
                    return ramp*ramp*(3.f-2.f*ramp)*std::exp(-age*decay);
                };
                const float crack=roll(t,.014f,21.f);
                const float main=roll(t,.10f,2.15f);
                const float echo=roll(t-(.265f+.025f*float(variant%variants)),.19f,2.65f);
                const float distant=roll(t-.72f,.15f,3.8f);
                const float fade=unit((duration-t)/.29f);
                const float grit=.23f*(low-body)+.065f*high;
                const float air=.38f*std::sin(2*pi*(70.f*t+4.f*(1.f-std::exp(-4.f*t)))*shift)+1.55f*body+1.8f*slow;
                v=(crack*(.10f*high+.85f*(low-slow))+
                    (.83f*main+.49f*echo+.24f*distant)*(air+grit))*fade*fade;
                break;
            }
            case Sound::Wind:v=(1.6f*slow+.24f*low)*(.65f+.22f*std::sin(2*pi*u)+.13f*std::sin(6*pi*u));break;
            case Sound::Rain:v=.48f*high+.35f*low;break;
            case Sound::Underwater:v=1.8f*slow+.22f*low+.10f*std::sin(2*pi*43.f*t);break;
            case Sound::Surf:v=(.85f*low+.36f*high+1.2f*slow)*(.20f+.80f*std::pow(.5f+.5f*std::sin(2*pi*u),2.f));break;
            default:break;
        }
        // The short fade at both ends makes static loops click-free.
        if(loop)v*=std::min({1.f,t/.025f,(duration-t)/.025f});
        pcm[i]=static_cast<int16_t>(std::clamp(v*.68f,-.96f,.96f)*32767.f);
    }
    return pcm;
}
// Three original 32-step phrases. Each track has a different melody, pulse,
// harmonic ground and timbre; all are finite, with a silent start/end.
std::vector<int16_t> synthesizeRecord(unsigned track){
    if(track>=recordTracks)return {};
    constexpr int rest=-1;
    constexpr std::array<std::array<int,32>,recordTracks> notes{{
        {72,76,79,rest,81,79,76,74,69,72,76,rest,79,76,74,rest,
         71,74,77,79,84,81,79,76,74,76,79,rest,76,72,69,rest},
        {62,rest,69,74,65,rest,77,74,67,70,rest,74,77,79,rest,74,
         61,69,73,rest,73,77,81,77,74,69,65,67,62,65,69,rest},
        {64,67,rest,64,71,rest,70,67,62,65,67,rest,69,68,65,rest,
         60,64,rest,67,72,71,67,rest,59,63,66,69,67,64,62,rest}
    }};
    constexpr int bass[][4]={{48,45,50,43},{50,46,45,50},{40,38,36,35}};
    constexpr float stepSeconds[]={.48f,.58f,.41f};
    const unsigned step=unsigned(stepSeconds[track]*sampleRate);
    std::vector<int16_t> pcm(step*32);
    const auto freq=[](int note){return 440.f*std::exp2(float(note-69)/12.f);};
    for(unsigned n=0;n<32;++n){
        const auto note=notes[track][n];
        const float main=note==rest?0.f:freq(note);
        const float low=freq(bass[track][n/8]);
        for(unsigned i=0;i<step;++i){
            const float t=float(i)/sampleRate,phase=t*2.f*pi;
            const float edge=std::min({1.f,t*160.f,float(step-i-1)*160.f/sampleRate});
            const float body=std::exp(-t*(track==1?3.8f:6.2f));
            const float pulse=main>0.f?std::sin(phase*main)+.34f*std::sin(phase*main*(track==1?2.75f:2.f))+
                .12f*std::sin(phase*main*(track==2?4.f:3.f)):0.f;
            const float pedal=std::sin(phase*low)+.25f*std::sin(phase*low*2.f);
            const float downbeat=n%4==0?1.f:.3f;
            const float end=std::min(1.f,float(pcm.size()-(n*step+i)-1)/(sampleRate*.22f));
            pcm[n*step+i]=int16_t((.38f*pulse+.25f*downbeat*pedal)*edge*body*end*30000.f);
        }
    }
    return pcm;
}

struct WorldAudio::Backend {
#ifdef _WIN32
    HMODULE lib=nullptr;
    void* symbol(const char* n){return reinterpret_cast<void*>(GetProcAddress(lib,n));}
    bool open(){lib=LoadLibraryA("OpenAL32.dll");return lib!=nullptr;}
    void close(){if(lib)FreeLibrary(lib);}
#else
    void* lib=nullptr;
    void* symbol(const char* n){return dlsym(lib,n);}
    bool open(){lib=dlopen("libopenal.so.1",RTLD_NOW|RTLD_LOCAL);if(!lib)lib=dlopen("libopenal.so",RTLD_NOW|RTLD_LOCAL);return lib!=nullptr;}
    void close(){if(lib)dlclose(lib);}
#endif
    using U=unsigned int;using I=int;using F=float;using B=char;
    void* device=nullptr;void* context=nullptr;
#define FN(ret,name,args) ret (*name) args=nullptr;
    FN(void*,alGetProcAddress,(const char*)) FN(B,alcIsExtensionPresent,(void*,const char*)) FN(void,alSource3i,(U,I,I,I,I))
    FN(void,alGenFilters,(I,U*)) FN(void,alDeleteFilters,(I,const U*)) FN(void,alFilteri,(U,I,I)) FN(void,alFilterf,(U,I,F))
    FN(void,alGenEffects,(I,U*)) FN(void,alDeleteEffects,(I,const U*)) FN(void,alEffecti,(U,I,I)) FN(void,alEffectf,(U,I,F))
    FN(void,alGenAuxiliaryEffectSlots,(I,U*)) FN(void,alDeleteAuxiliaryEffectSlots,(I,const U*)) FN(void,alAuxiliaryEffectSloti,(U,I,I)) FN(void,alAuxiliaryEffectSlotf,(U,I,F))
    FN(void*,alcOpenDevice,(const char*)) FN(void*,alcCreateContext,(void*,const I*)) FN(B,alcMakeContextCurrent,(void*)) FN(void,alcDestroyContext,(void*)) FN(B,alcCloseDevice,(void*))
    FN(void,alGenBuffers,(I,U*)) FN(void,alDeleteBuffers,(I,const U*)) FN(void,alBufferData,(U,I,const void*,I,I))
    FN(void,alGenSources,(I,U*)) FN(void,alDeleteSources,(I,const U*)) FN(void,alSourcei,(U,I,I)) FN(void,alSourcef,(U,I,F)) FN(void,alSource3f,(U,I,F,F,F)) FN(void,alSourcePlay,(U)) FN(void,alSourceStop,(U)) FN(void,alGetSourcei,(U,I,I*)) FN(void,alListener3f,(I,F,F,F)) FN(void,alListenerfv,(I,const F*)) FN(void,alListenerf,(I,F)) FN(I,alGetError,()) FN(void,alDistanceModel,(I))
#undef FN
    std::array<U,batBuffer+variants> buffers{};
    std::array<U,voices+loops+1> sources{};
    struct Slot {bool active=false;unsigned priority=0;uint64_t serial=0;glm::vec3 pos{};float gain=1.f,blocked=0.f;bool relative=false;};
    std::array<U,voices> filters{}; U effect=0,aux=0; bool efx=false;
    void initEffects(){
        alGetProcAddress=reinterpret_cast<decltype(alGetProcAddress)>(symbol("alGetProcAddress"));
        alcIsExtensionPresent=reinterpret_cast<decltype(alcIsExtensionPresent)>(symbol("alcIsExtensionPresent"));
        if(!alGetProcAddress||!alcIsExtensionPresent||!alcIsExtensionPresent(device,"ALC_EXT_EFX"))return;
#define OPT(n) n=reinterpret_cast<decltype(n)>(alGetProcAddress(#n));if(!n)return;
        OPT(alSource3i) OPT(alGenFilters) OPT(alDeleteFilters) OPT(alFilteri) OPT(alFilterf) OPT(alGenEffects) OPT(alDeleteEffects) OPT(alEffecti) OPT(alEffectf) OPT(alGenAuxiliaryEffectSlots) OPT(alDeleteAuxiliaryEffectSlots) OPT(alAuxiliaryEffectSloti) OPT(alAuxiliaryEffectSlotf)
#undef OPT
        alGenFilters(I(filters.size()),filters.data()); for(auto f:filters)alFilteri(f,0x8001,1);
        alGenEffects(1,&effect);alEffecti(effect,0x8001,1);alEffectf(effect,3,.36f);alEffectf(effect,4,.58f);alEffectf(effect,5,1.8f);
        alGenAuxiliaryEffectSlots(1,&aux);alAuxiliaryEffectSloti(aux,1,I(effect));alAuxiliaryEffectSlotf(aux,2,0.f);efx=alGetError()==0;
    }
    std::array<Slot,voices> slots{};uint64_t serial=0;
    bool ready=false,recordActive=false;
    bool init(){
        if(!open())return false;
#define LOAD(n) n=reinterpret_cast<decltype(n)>(symbol(#n));if(!n)return false;
        LOAD(alcOpenDevice) LOAD(alcCreateContext) LOAD(alcMakeContextCurrent) LOAD(alcDestroyContext) LOAD(alcCloseDevice) LOAD(alGenBuffers) LOAD(alDeleteBuffers) LOAD(alBufferData) LOAD(alGenSources) LOAD(alDeleteSources) LOAD(alSourcei) LOAD(alSourcef) LOAD(alSource3f) LOAD(alSourcePlay) LOAD(alSourceStop) LOAD(alGetSourcei) LOAD(alListener3f) LOAD(alListenerfv) LOAD(alListenerf) LOAD(alGetError) LOAD(alDistanceModel)
#undef LOAD
        device=alcOpenDevice(nullptr);if(!device)return false;context=alcCreateContext(device,nullptr);if(!context||!alcMakeContextCurrent(context))return false;
        alGenBuffers(I(buffers.size()),buffers.data());if(alGetError())return false;
        for(unsigned k=0;k<thunderIndex;++k)for(unsigned j=0;j<(k<loopStart?variants:1u);++j){auto pcm=synthesize(Sound(k),j);unsigned at=k<loopStart?k*variants+j:loopStart*variants+k-loopStart;alBufferData(buffers[at],0x1101,pcm.data(),I(pcm.size()*sizeof(int16_t)),sampleRate);if(alGetError())return false;}
        for(unsigned track=0;track<recordTracks;++track){
            auto pcm=synthesizeRecord(track);
            alBufferData(buffers[loopStart*variants+loops+track],0x1101,pcm.data(),I(pcm.size()*sizeof(int16_t)),sampleRate);
            if(alGetError())return false;
        }
        for(unsigned variant=0;variant<variants;++variant){
            const auto pcm=synthesize(Sound::Thunder,variant);
            alBufferData(buffers[thunderBuffer+variant],0x1101,pcm.data(),I(pcm.size()*sizeof(int16_t)),sampleRate);
            if(alGetError())return false;
        }
        for(unsigned variant=0;variant<variants;++variant){
            const auto pcm=synthesize(Sound::Bat,variant);
            alBufferData(buffers[batBuffer+variant],0x1101,pcm.data(),I(pcm.size()*sizeof(int16_t)),sampleRate);
            if(alGetError())return false;
        }
        alGenSources(I(sources.size()),sources.data());if(alGetError())return false;
        alDistanceModel(0xD002); // inverse distance clamped
        for(unsigned i=0;i<voices;++i){alSourcef(sources[i],0x1020,3.f);alSourcef(sources[i],0x1021,1.25f);alSourcef(sources[i],0x1023,48.f);}
        for(unsigned i=0;i<loops;++i){auto s=sources[voices+i];alSourcei(s,0x202,1);alSourcei(s,0x1007,1);alSourcei(s,0x1009,I(buffers[loopStart*variants+i]));alSourcef(s,0x100A,0.f);}
        ready=alGetError()==0;if(ready)initEffects();return ready;
    }
    ~Backend(){if(context){if(alcMakeContextCurrent(context)){for(auto s:sources)if(s){alSourceStop(s);alDeleteSources(1,&s);}if(aux&&alDeleteAuxiliaryEffectSlots)alDeleteAuxiliaryEffectSlots(1,&aux);if(effect&&alDeleteEffects)alDeleteEffects(1,&effect);if(alDeleteFilters)for(auto f:filters)if(f)alDeleteFilters(1,&f);for(auto v:buffers)if(v)alDeleteBuffers(1,&v);alcMakeContextCurrent(nullptr);}alcDestroyContext(context);}if(device)alcCloseDevice(device);close();}
};
WorldAudio::WorldAudio()=default;WorldAudio::~WorldAudio()=default;
bool WorldAudio::initialize(){if(b)return b->ready;auto next=std::make_unique<Backend>();if(!next->init())return false;b=std::move(next);setVolume(volume_);return true;}
bool WorldAudio::available()const noexcept{return b&&b->ready;}
void WorldAudio::shutdown(){b.reset();gains_.fill(0.f);underwater_=false;room_=0.f;refresh_=0;setWorldProbe(nullptr,nullptr);}
void WorldAudio::reset(){beginTick();underwater_=false;room_=0;refresh_=0;if(b&&b->efx)b->alAuxiliaryEffectSlotf(b->aux,2,0.f);gains_.fill(0.f);if(!b)return;stopRecord();for(auto s:b->sources)b->alSourceStop(s);for(auto& s:b->slots)s={};}
void WorldAudio::setVolume(float v){if(!std::isfinite(v))return;volume_=unit(v);if(b){b->alListenerf(0x100A,volume_);if(volume_==0.f)reset();}}
void WorldAudio::listener(glm::vec3 eye,glm::vec3 front,glm::vec3 up){if(!finite(eye)||!finite(front)||!finite(up))return;eye_=eye;if(!b)return;float orientation[]={front.x,front.y,front.z,up.x,up.y,up.z};b->alListener3f(0x1004,eye.x,eye.y,eye.z);b->alListenerfv(0x100F,orientation);}
void WorldAudio::play(Sound sound,glm::vec3 pos,float gain,unsigned priority,bool relative,float precise_pitch){if(!b||volume_<=0.f||(index(sound)>=loopStart&&sound!=Sound::Thunder&&sound!=Sound::Bat)||!finite(pos)||!std::isfinite(gain)||gain<=0)return;glm::vec3 d=pos-eye_;if(!relative&&glm::dot(d,d)>48.f*48.f)return;
    auto& budget=priority>=3?critical_:ordinary_;if(budget>=8){++dropped_;return;}++budget;
    unsigned chosen=voices;for(unsigned i=0;i<voices;++i){auto& slot=b->slots[i];if(slot.active){int state=0;b->alGetSourcei(b->sources[i],0x1010,&state);if(state!=0x1012)slot.active=false;}if(!slot.active){chosen=i;break;}if(slot.priority<priority&&(chosen==voices||slot.priority<b->slots[chosen].priority||(slot.priority==b->slots[chosen].priority&&slot.serial<b->slots[chosen].serial)))chosen=i;}
    if(chosen==voices){++dropped_;return;}++played_;auto s=b->sources[chosen];b->alSourceStop(s);random_^=random_<<13;random_^=random_>>17;random_^=random_<<5;b->alSourcei(s,0x1009,int(b->buffers[(sound==Sound::Bat?batBuffer:sound==Sound::Thunder?thunderBuffer:index(sound)*variants)+random_%variants]));b->alSourcei(s,0x202,relative?1:0);b->alSource3f(s,0x1004,pos.x,pos.y,pos.z);b->alSourcef(s,0x1003,std::isfinite(precise_pitch)&&precise_pitch>0.f?
        std::clamp(precise_pitch,.25f,4.f):.94f+.12f*float((random_>>8)&255u)/255.f);b->slots[chosen]={true,priority,++b->serial,pos,unit(gain),relative?0.f:obstruction(pos),relative};applyAcoustics(chosen);b->alSourcePlay(s);
}
bool WorldAudio::effectsAvailable()const noexcept{return b&&b->efx;}
float traceObstruction(glm::vec3 eye,glm::vec3 pos,void* world,int (*probe)(void*,glm::ivec3)){
    if(!probe||!world||!finite(eye)||!finite(pos))return 0.f;
    glm::vec3 d=pos-eye;float len=glm::length(d);if(len<1.1f||len>48.f)return 0.f;
    // Amanatides-Woo traversal: step all tied axes to avoid treating a cell
    // merely touched at an edge/corner as an acoustic wall.
    glm::ivec3 cell(glm::floor(eye)),end(glm::floor(pos)),step(0);glm::vec3 next(1e20f),delta(1e20f);
    for(int a=0;a<3;++a)if(std::abs(d[a])>1e-6f){step[a]=d[a]>0?1:-1;delta[a]=1.f/std::abs(d[a]);next[a]=(float(cell[a]+(step[a]>0?1:0))-eye[a])/d[a];}
    unsigned walls=0;for(unsigned k=0;k<88;++k){float t=std::min({next.x,next.y,next.z});if(t>=1.f)break;
        for(int a=0;a<3;++a)if(next[a]<=t+1e-7f){cell[a]+=step[a];next[a]+=delta[a];}
        if(cell==end)break;int v=probe(world,cell);if(v>0&&++walls>=3)break;}
    return float(walls)/3.f;
}
float WorldAudio::obstruction(glm::vec3 pos){
    if(!probe_||!world_||!probeBudget_)return 0.f;
    auto d=pos-eye_;if(glm::dot(d,d)<1.21f)return 0.f;
    --probeBudget_;return traceObstruction(eye_,pos,world_,probe_);
}
void WorldAudio::applyAcoustics(unsigned i){auto& v=b->slots[i];auto s=b->sources[i];float wet=underwater_&&!v.relative?1.f:0.f;float blocked=v.blocked;float gain=v.gain*(1.f-.65f*blocked)*(1.f-.28f*wet);b->alSourcef(s,0x100A,gain);if(b->efx){auto f=b->filters[i];b->alFilterf(f,1,1.f);b->alFilterf(f,2,std::max(.07f,(1.f-.82f*blocked)*(1.f-.87f*wet)));b->alSourcei(s,0x20005,int(f));b->alSource3i(s,0x20006,v.relative?0:int(b->aux),0,0);}}
void WorldAudio::acoustics(bool underwater,float enclosure,float dt){if(!b||volume_<=0)return;underwater_=underwater;room_+=(unit(enclosure)*(underwater?.35f:1.f)-room_)*unit(dt*3.f);if(b->efx)b->alAuxiliaryEffectSlotf(b->aux,2,room_*.65f);for(unsigned j=0;j<4;++j){unsigned i=refresh_++%voices;auto& v=b->slots[i];if(!v.active)continue;int state=0;b->alGetSourcei(b->sources[i],0x1010,&state);if(state!=0x1012){v.active=false;continue;}if(!v.relative&&probeBudget_)v.blocked=obstruction(v.pos);applyAcoustics(i);}}
bool WorldAudio::playRecord(unsigned track,glm::vec3 position) noexcept{
    if(!b||volume_<=0.f||track>=recordTracks||!finite(position))return false;
    auto source=b->sources.back();
    b->alSourceStop(source);
    b->alSourcei(source,0x1009,int(b->buffers[loopStart*variants+loops+track]));
    b->alSource3f(source,0x1004,position.x,position.y,position.z);
    b->alSourcef(source,0x1020,2.5f);
    b->alSourcef(source,0x1021,1.45f);
    b->alSourcef(source,0x1023,32.f);
    b->alSourcef(source,0x100A,.82f);
    b->alSourcePlay(source);
    b->recordActive=true;
    if(!recordPlaying()){stopRecord();return false;}
    return true;
}
void WorldAudio::stopRecord() noexcept{
    if(b&&b->recordActive){b->alSourceStop(b->sources.back());b->recordActive=false;}
}
bool WorldAudio::recordPlaying() const noexcept{
    if(!b||!b->recordActive)return false;
    int state=0;b->alGetSourcei(b->sources.back(),0x1010,&state);
    return state==0x1012;
}
void WorldAudio::ambience(float dt,float wind,float rain,float underwater,float surf,float music){if(!b||volume_<=0.f)return;if(b->recordActive)music*=.2f;const float targets[]={unit(wind)*(1-unit(underwater)),unit(rain)*(1-unit(underwater)),unit(underwater),unit(surf)*(1-unit(underwater)),unit(music)*(1-.65f*unit(underwater))};for(unsigned i=0;i<loops;++i){auto s=b->sources[voices+i];float target=targets[i]* (i==0?.22f:i==1?.27f:i==2?.35f:i==3?.38f:.22f);float g=gains_[i]+(target-gains_[i])*unit(dt*3.f);if(g<.001f&&target==0.f){if(gains_[i]>0.f)b->alSourceStop(s);gains_[i]=0;continue;}if(gains_[i]==0.f){b->alSourcef(s,0x100A,0.f);b->alSourcePlay(s);}gains_[i]=g;b->alSourcef(s,0x100A,g);}}
}
