#include "core/game/Weather_Cycle.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>

int main(){
    Thunderstorm::Clock clock;clock.reset(140);
    clock.command();
    for(unsigned i=1;i<14;++i)assert(!clock.tick(true));
    auto event=clock.tick(true);assert(event&&event->directed&&event->sequence==1);
    clock.tick(false);assert(!clock.active());
    for(unsigned i=0;i<2000;++i)assert(!clock.tick(true));
    Thunderstorm::Strike bolt;float last=2.f;
    for(unsigned n=0;n<=20;++n){
        bolt.age=n;const auto current=bolt.strength();
        assert(current>=0.f&&current<last+.00001f&&current<=1.f);
        assert((current>0.f)==(n<Thunderstorm::bolt_ticks));
        last=current;
    }

    struct PriorRain { // Same prior probabilities and random consumption.
        explicit PriorRain(uint32_t seed):rng(Thunderstorm::mix(seed^0x39a6bc19u)){next_time();}
        void next_time(){left=std::uniform_real_distribution<float>(180.f,480.f)(rng);}
        void step(){
            left-=.05f;if(left>0.f)return;
            const float clear=phase==Weather::Clear?.50f:phase==Weather::Cloudy?.35f:.30f;
            const float cloudy=phase==Weather::Clear?.35f:phase==Weather::Cloudy?.30f:.45f;
            const float rain=phase==Weather::Clear?.15f:phase==Weather::Cloudy?.35f:.25f;
            phase=static_cast<Weather>(std::discrete_distribution<int>{clear,cloudy,rain}(rng));
            next_time();
        }
        std::mt19937 rng;
        Weather phase=Weather::Clear;
        float left=0;
    };
    unsigned natural=0,ends_in_rain=0;
    for(unsigned seed=0;seed<180;++seed){
        PriorRain baseline(seed);Weather_Cycle w,replay;w.bind_world(seed);replay.bind_world(seed);
        uint64_t sequence=0;bool prior=false;
        for(unsigned n=1;n<14000;++n){
            baseline.step();
            const auto r=w.update(.05f),other=replay.update(.05f);
            assert(w.get_weather()==baseline.phase&&w.get_weather()==replay.get_weather());
            assert(w.thundering()==replay.thundering()&&bool(r)==bool(other));
            if(prior&&!w.thundering()&&w.get_weather()==Weather::Rain)++ends_in_rain;
            prior=w.thundering();
            if(w.thundering())assert(w.get_weather()==Weather::Rain);
            if(r){
                assert(!r->directed&&r->sequence==++sequence&&r->shape_seed==other->shape_seed);
                assert(w.get_weather()==Weather::Rain&&w.thundering());
                ++natural;
            }
        }
    }
    assert(natural>0&&ends_in_rain>0);
    Weather_Cycle w;w.bind_world(140);
    w.set_weather(Weather::Rain);
    for(int i=0;i<1600;++i)assert(!w.update(.05f)&&!w.thundering());
    w.set_thunder();
    for(int i=1;i<14;++i)assert(!w.update(.05f)&&w.thundering());
    event=w.update(.05f);assert(event&&event->directed);
    w.set_weather(Weather::Clear);
    assert(!w.update(.05f)&&!w.thundering());
    w.bind_world(140);
    assert(w.get_weather()==Weather::Clear&&!w.thundering()&&!w.update(.05f));
    std::cout<<"Natural seeded strikes and expirations; no perturbation of ordinary precipitation RNG.\n";
}
