// Real immutable player-frame exchange; no renderer, Player or driver instance.
#include <atomic>
#include <iostream>
#include <thread>
#include <type_traits>
#include <vector>
#include "core/game/Game_Frame_Exchange.h"
static int total=0, passed=0;
void check(const char* name, bool ok){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
#if __has_include("entities/effects/Status_Effect_Types.h")
static Game_Frame_View make_frame(std::uint64_t i){
    Game_Frame_View f;
    f.simulation_tick=i;
    f.logical_feet={float(i),float(i+1),float(i+2)};
    auto& p=f.player;
    p.health=int(i%20);p.max_health=20;p.food=int(i%19);p.max_food=20;
    p.air=float(i%16);p.max_air=15;
    p.xp_level=int(i);p.xp_progress=float(i%8)/8.f;
    p.alive=p.health>0;p.flying=i%2==0;p.invisible=i%3==0;p.survival=i%4==0;p.spectator=i%5==0;
    p.selected_block=std::uint16_t(i%250);p.selected_index=int(i%9);
    p.use_item=p.selected_block;p.use_slot=p.selected_index;
    p.bow_charge=float(i%4)/4.f;p.drink_progress=float(i%7)/10.f;
    p.night_vision_floor=i%2==0?.48f:0.f;
    const Effect_Slot slots[]={{Status_Effect::Speed,float(i+1),int(i%4)},{Status_Effect::Night_Vision,float(i+2),int(i%2)}};
    p.capture_effects(slots);
    return f;
}
static bool coherent(const Game_Frame_View& f){
    auto e=make_frame(f.simulation_tick);const auto& a=f.player;const auto& b=e.player;
    return f.logical_feet==e.logical_feet && a.health==b.health && a.max_health==b.max_health && a.food==b.food && a.max_food==b.max_food &&
        a.air==b.air && a.max_air==b.max_air && a.xp_level==b.xp_level && a.xp_progress==b.xp_progress &&
        a.alive==b.alive && a.flying==b.flying && a.invisible==b.invisible && a.survival==b.survival && a.spectator==b.spectator &&
        a.show_body()==(b.alive&&!b.invisible) && a.selected_block==b.selected_block && a.selected_index==b.selected_index &&
        a.use_item==b.use_item && a.use_slot==b.use_slot && a.bow_charge==b.bow_charge && a.drink_progress==b.drink_progress &&
        a.night_vision_floor==b.night_vision_floor && a.effects().size()==2 && a.effects()[0].effect==Status_Effect::Speed &&
        a.effects()[0].remaining==b.effects()[0].remaining && a.effects()[0].amplifier==b.effects()[0].amplifier &&
        a.effects()[1].effect==Status_Effect::Night_Vision && a.effects()[1].remaining==b.effects()[1].remaining;
}
#endif
int main(){
#if __has_include("entities/effects/Status_Effect_Types.h")
    static_assert(std::is_trivially_copyable_v<Game_Player_Frame_Status>);
    Game_Frame_Exchange x;
    check("no snapshot before world publication",!x.acquire());
    auto f=make_frame(17);x.publish(f);auto old=x.acquire();
    check("complete initial status",old&&coherent(*old));
    f.player.health=99;f.player.effect_slots[0].remaining=0;
    check("detached from mutable source",coherent(*old));
    x.publish(make_frame(18));
    check("retained old snapshot unchanged",old->simulation_tick==17&&coherent(*old)&&coherent(*x.acquire()));
    auto gen=old->world_generation;x.invalidate();
    check("invalidation drops current",!x.acquire());
    check("invalidation does not destroy retained status",coherent(*old));
    x.publish(make_frame(0));
    check("new generation starts clean",x.acquire()->world_generation==gen+1&&coherent(*x.acquire()));
    Game_Player_Frame_Status status;
    check("default status has no effects and invisible body",status.effects().empty()&&!status.show_body());
    std::array<Effect_Slot,status_effect_count+1> source{};
    for(unsigned i=0;i<source.size();++i){
        const unsigned index=i%status_effect_count;
        const auto effect=index<legacy_timed_status_count?static_cast<Status_Effect>(index):
            index==legacy_timed_status_count?Status_Effect::Weakness:
            index==legacy_timed_status_count+1?Status_Effect::Reef_Pressure:
            index==legacy_timed_status_count+2?Status_Effect::Updraft:Status_Effect::Haste;
        source[i]={effect,float(i+1),(effect==Status_Effect::Reef_Pressure||effect==Status_Effect::Updraft)?0:int(i%4)};
    }
    status.capture_effects(source);
    bool full=status.effects().size()==status_effect_count;
    for(unsigned i=0;i<status_effect_count;++i)full&=status.effects()[i].effect==source[i].effect&&status.effects()[i].remaining==source[i].remaining&&status.effects()[i].amplifier==source[i].amplifier;
    check("bounded capture retains every supported effect",full);
    source[0].remaining=0;
    check("effect span owned by snapshot",status.effects()[0].remaining==1);
    status.capture_effects({});check("empty capture clears visible effects",status.effects().empty());
    status.alive=true;status.invisible=true;check("invisibility hides alive body",!status.show_body());
    status.invisible=false;check("visible living body",status.show_body());
    status.alive=false;check("dead body hidden",!status.show_body());
    std::atomic<bool> stop=false,failed=false;std::atomic<int> ready=0;std::atomic<unsigned> observations=0;
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{
        ready.fetch_add(1);std::uint64_t last=0;
        while(!stop.load(std::memory_order_acquire)){
            auto v=x.acquire();if(!v)continue;
            if(v->world_generation!=gen+1||v->simulation_tick<last||!coherent(*v))failed=true;
            last=v->simulation_tick;++observations;
        }
    });
    while(ready.load()!=4)std::this_thread::yield();
    for(unsigned i=1;i<=20000;++i)x.publish(make_frame(i));
    stop.store(true,std::memory_order_release);for(auto& t:readers)t.join();
    check("4 readers, 20000 publications without mixed player state",!failed&&observations>0);
    check("last complete revision available",x.acquire()->simulation_tick==20000&&coherent(*x.acquire()));
    // Crown alone is equipment; a dose keeps its timer without a second icon.
    Game_Player_Frame_Status might_frame{};
    const std::array<Effect_Slot,1> timed_might{{{Status_Effect::Strength,70.f,1}}};
    might_frame.capture_effects(timed_might,true);
    check("timed Strength suppresses duplicate crown label",might_frame.effects().size()==1&&might_frame.effects()[0].remaining==70.f&&might_frame.effects()[0].amplifier==1);
    might_frame.capture_effects({},true);
    check("crown-only Strength remains visible",might_frame.effects().size()==1&&might_frame.effects()[0].remaining<0.f);
#else
    for(const char* name:{"no snapshot before world publication","complete initial status","detached from mutable source","retained old snapshot unchanged","invalidation drops current","invalidation does not destroy retained status","new generation starts clean","default status has no effects and invisible body","bounded capture retains every supported effect","effect span owned by snapshot","empty capture clears visible effects","invisibility hides alive body","visible living body","dead body hidden","4 readers, 20000 publications without mixed player state","last complete revision available","timed Strength suppresses duplicate crown label","crown-only Strength remains visible"}) check(name,false);
#endif
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
