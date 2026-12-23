#include "audio/Resonator_Timbre.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>

using B=Block_Types;
using S=Audio::Sound;
using Copper_Resonator::timbre;
static double energy_at(std::span<const int16_t> pcm,double f){
    const double step=6.283185307179586*f/double(Audio::sampleRate);
    double real=0.,imag=0.;
    for(size_t i=0;i<pcm.size();++i){
        const double phase=double(i)*step;
        real+=double(pcm[i])*std::cos(phase);
        imag+=double(pcm[i])*std::sin(phase);
    }
    return real*real+imag*imag;
}
int main(){
    constexpr B gold=static_cast<B>(258),clay=static_cast<B>(800),glass=static_cast<B>(260);
    const auto pick=Tool_Type::Pickaxe,axe=Tool_Type::Axe,other=Tool_Type{};
    assert(timbre(gold,pick)==S::Resonator_Bell);
    assert(timbre(clay,other)==S::Resonator_Flute);
    assert(timbre(B::Ice,pick)==S::Resonator_Chime);
    assert(timbre(B::Nether_Fossil,pick)==S::Resonator_Xylophone);
    assert(timbre(B::White_Wool,other)==S::Resonator_Guitar);
    assert(timbre(static_cast<B>(262),other)==S::Resonator_Guitar);
    for(unsigned id=463;id<=476;++id)assert(timbre(static_cast<B>(id),other)==S::Resonator_Guitar);
    assert(timbre(B::Oak_Log,axe)==S::Resonator_Bass);
    assert(timbre(B::Stone,pick)==S::Resonator_Drum);
    assert(timbre(B::Sand,other)==S::Resonator_Snare&&timbre(B::Gravel,other)==S::Resonator_Snare);
    assert(timbre(glass,pick)==S::Resonator_Tick&&timbre(B::Air,other)==S::Resonator_Harp);
    constexpr std::array voices{S::Resonator_Bell,S::Resonator_Flute,S::Resonator_Chime,
                                S::Resonator_Guitar,S::Resonator_Xylophone};
    constexpr std::array nominal{369.9944,369.9944,739.9888,184.9972,369.9944};
    std::array<std::vector<int16_t>,voices.size()> samples;
    for(size_t j=0;j<voices.size();++j){
        auto& pcm=samples[j];
        pcm=Audio::synthesize(voices[j],0);
        assert(pcm.size()>Audio::sampleRate/4&&pcm.size()<Audio::sampleRate);
        assert(pcm.front()==0&&pcm.back()==0);
        for(unsigned variant=1;variant<Audio::variants;++variant)
            assert(pcm==Audio::synthesize(voices[j],variant));
        uint64_t energy=0;
        for(int16_t v:pcm){assert(std::abs(int(v))<31000);energy+=uint64_t(int64_t(v)*v);}
        assert(energy/pcm.size()>1000000);
        assert(energy_at(pcm,nominal[j])>5.*energy_at(pcm,nominal[j]*std::exp2(1./12.)));
        for(size_t k=0;k<j;++k)assert(pcm!=samples[k]);
    }
    std::cout<<"PASS: five distinct deterministic pitched voices, 16 wool colors, all previous material mappings.\n";
}

