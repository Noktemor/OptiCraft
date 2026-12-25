#include "entities/effects/Festival_Light.h"
#include <cassert>
#include <limits>
int main(){
    using namespace Festival_Light;
    const glm::vec3 origin(-.5f,63.6f,-32.25f);
    int probes=0;
    assert(!clear_column(origin,-64,319,[&](int x,int y,int z){
        assert(x==-1&&z==-33&&y==63+probes);++probes;return y!=64;
    })&&probes==2);
    probes=0;
    assert(clear_column(origin,-64,319,[&](int x,int y,int z){
        assert(x==-1&&z==-33&&y==63+probes);++probes;return true;
    })&&probes==13);
    assert(!clear_column(glm::vec3(0,310.f,0),-64,319,[](int,int,int){assert(false);return true;}));
    assert(!clear_column(glm::vec3(std::numeric_limits<float>::quiet_NaN(),0,0),-64,319,[](int,int,int){assert(false);return true;}));
    State state;
    int spent=0,published=0;
    const auto yes=[](glm::vec3){return true;};
    const auto no=[](glm::vec3){return false;};
    const auto consume=[&]{++spent;return true;};
    const auto abort=[] {return false;};
    const auto burst=[&](const Flight& e){assert(e.origin==origin);++published;};
    assert(state.launch(Tone::Amber,origin,16,no,consume)==Result::Blocked&&!spent);
    assert(state.launch(Tone::Amber,origin,16,yes,abort)==Result::Aborted&&state.frame().count==0);
    Frame presented;
    for(uint64_t t=16;t<=16+capacity*rearm_ticks+lifetime_ticks;++t){
        const auto age=t-16;
        if(age<capacity*rearm_ticks&&age%rearm_ticks==0){
            const auto i=size_t(age/rearm_ticks);
            assert(state.launch(Tone(i%3),origin,t,yes,consume)==Result::Launched);
            assert(state.launch(Tone::Ruby,origin,t,yes,consume)==Result::Busy);
        }
        if(age==capacity*rearm_ticks){
            assert(state.frame().count==capacity&&spent==int(capacity));
            assert(state.launch(Tone::Ruby,origin,t,yes,consume)==Result::Busy&&spent==int(capacity));
            presented=state.frame();
        }
        const int before=published;
        state.step(t,burst);
        const int after=published;
        state.step(t,burst);
        assert(published==after&&after-before<=1);
    }
    assert(!state.frame().count&&presented.count==capacity&&published==int(capacity));
    state.reset();
    assert(state.launch(Tone::Azure,origin,std::numeric_limits<uint64_t>::max()-1,yes,consume)==Result::Launched);
    state.step(0,burst);assert(!state.frame().count);
    state.reset();
    assert(state.launch(Tone::Amber,origin,0,yes,consume)==Result::Launched);
    state.reset();spent=published=0;
    assert(tone_for(Block_Types::Amber_Festival_Light)==Tone::Amber);
    assert(tone_for(Block_Types::Azure_Festival_Light)==Tone::Azure);
    assert(tone_for(Block_Types::Ruby_Festival_Light)==Tone::Ruby);
    assert(!tone_for(Block_Types::Stone));
    // Independent machine edges can publish together, but an obstructed or
    // unadmitted outlet spends nothing and does not delay manual launch.
    assert(state.launch(Tone::Amber,origin,10,no,consume,true)==Result::Blocked);
    assert(state.launch(Tone::Azure,origin,10,yes,abort,true)==Result::Aborted);
    assert(state.launch(Tone::Amber,origin,10,yes,consume,true)==Result::Launched);
    assert(state.launch(Tone::Azure,origin,10,yes,consume,true)==Result::Launched);
    assert(state.launch(Tone::Ruby,origin,10,yes,consume)==Result::Launched);
    assert(state.launch(Tone::Ruby,origin,10,yes,consume)==Result::Busy);
    for(int i=3;i<int(capacity);++i)assert(state.launch(Tone(i%3),origin,10,yes,consume,true)==Result::Launched);
    assert(state.launch(Tone::Amber,origin,10,yes,consume,true)==Result::Busy&&spent==int(capacity));
    state.step(10+ascent_ticks,burst);state.step(10+ascent_ticks,burst);
    assert(published==int(capacity));
    state.step(10+lifetime_ticks,burst);assert(!state.frame().count);
    assert(state.launch(Tone::Amber,origin,10+lifetime_ticks,yes,consume,true)==Result::Launched);
}
