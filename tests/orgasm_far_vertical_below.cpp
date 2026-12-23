#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/chunks/Orgasm_Far_Section_Mask.h"
#include <cassert>
#include <iostream>
#include "world/chunks/Orgasm_Far_Saved.h"
#include <thread>
using namespace Chunk_Residency;
int main(){
    Far_Horizon_Window w;w.x=-8;w.z=11;w.side=5;w.bits.resize(1);w.belowBits.resize(1);w.belowExclusive=3;
    w.set(-8,11);w.mark_below(-7,12);w.mark_below(-6,13);
    assert(w.contains(-8,11)&&!w.contains(-7,12));
    assert(w.below_only(-7,12)&&w.allows_below(-7,2,12)&&!w.allows_below(-7,3,12));
    assert(!w.allows_below(-8,2,11)&&!w.below_only(-9,12));
    {
        auto legacy=w;Far_Section_Mask old(legacy,false);
        assert(old.enable_below(legacy)==0&&!legacy.contains(-7,12));
        old.exclude_above_below(legacy);
    }
    Far_Section_Mask section(w,true);
    assert(section.enable_below(w)==2&&w.contains(-7,12)&&w.contains(-6,13));
    assert(section.set(-7,1,12)); // actual already drawn
    section.exclude_above_below(w);
    assert(section.contains(-7,1,12)&&!section.contains(-7,2,12)&&section.contains(-7,3,12));
    assert(section.contains(-6,3,13)&&!section.contains(-6,2,13));
    assert(!section.contains(-8,3,11)); // complete original proof not reduced
    const auto words=section.encode(w);
    assert(words[0]==Far_Section_Mask::magic&&words[3]==5);
    const unsigned k=w.index(-7,12);
    auto bit=[&](int y){unsigned i=y-Far_Section_Mask::minY;return bool(words[5+(25+31)/32+2*k+(i>>5)]&(1u<<(i&31)));};
    assert(bit(1)&&!bit(2)&&bit(3));
    assert(far_below_cutoff(5,2)==(far_vertical_below_enabled()?4:INT32_MIN));
    assert(far_below_cutoff(5,129)==INT32_MIN);
    const int conservative=far_below_cutoff(3,4);
    const int stationary=far_below_cutoff_at(3,4,120.f,0.f,.35f);
    assert(stationary==(far_vertical_below_enabled()&&far_adaptive_below_enabled()?3:conservative));
    assert(far_below_cutoff_at(3,4,100.f,0.f,.35f)==conservative);
    assert(far_below_cutoff_at(3,4,120.f,-100.f,.35f)==conservative);
    assert(far_below_cutoff_at(3,4,120.f,-10.f,.8f)==conservative);
    assert(far_below_cutoff_at(3,4,95.f,0.f,.35f)==conservative);
    assert(far_below_cutoff_at(3,129,120.f,0.f,.35f)==INT32_MIN);
    assert(far_below_cutoff_at(3,4,std::numeric_limits<float>::quiet_NaN(),0.f,.35f)==conservative);
    const int negative=far_below_cutoff_at(-1,4,-8.f,0.f,.35f);
    assert(negative==(far_vertical_below_enabled()&&far_adaptive_below_enabled()?-1:far_below_cutoff(-1,4)));
    Far_Saved_Lane lane;std::atomic<int> calls=0;
    const auto build=[&](std::stop_token){++calls;return std::make_shared<const Far_Saved_Frame>();};
    const auto t=std::chrono::steady_clock::now();
    lane.update(0,0,2,0,true,t,build,2);
    for(int i=0;i<100&&!lane.snapshot();++i){
        std::this_thread::sleep_for(std::chrono::milliseconds(1));lane.update(0,0,2,0,true,t,build,2);
    }
    assert(lane.snapshot()&&calls.load()==1);
    lane.update(0,0,2,0,true,t+std::chrono::seconds(2),build,3);
    for(int i=0;i<100&&calls.load()<2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(calls.load()==2);
    std::cout<<"below-only visual permission, exact draw, upper protected, negative coords, old path PASS\n";
}
