#include "audio/WorldAudio.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
int main(){
    using namespace Audio;
    auto previous=synthesize(Sound::Bat,0);
    assert(previous.size()==unsigned(.22f*sampleRate)&&previous.front()==0&&previous.back()==0);
    auto peak=[](const auto& pcm){int q=0;for(int16_t v:pcm)q=std::max(q,std::abs(int(v)));return q;};
    assert(peak(previous)>1000&&peak(previous)<30000);
    for(unsigned i=1;i<variants;++i){
        auto next=synthesize(Sound::Bat,i);
        assert(next.size()==previous.size()&&peak(next)>1000&&next!=previous);
        previous=next;
    }
    assert(synthesize(Sound::Bird,0).size()>previous.size());
    assert(synthesize(Sound::Thunder,0).size()>previous.size());
    std::cout<<"PASS short original bat chirps, audible bounded amplitude, variant diversity\n";
}
