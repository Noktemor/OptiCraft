// Limited test stand: compile the production entity/frame types, no GL or Vulkan device.
#include "core/game/Game_Entity_Frame_Exchange.h"
#include "rendering/vulkan/entities/EntityDraw.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <limits>
#include <string>
#include <thread>
#include <vector>

struct Marker { std::uint64_t tick=0; };
struct Bar { std::uint64_t tick=0; };
struct Dropped { std::uint64_t tick=0; };
struct Emitter { std::uint64_t tick=0; std::vector<int> effects; float height=0; };
using Draw=OptiCraft::Vulkan::EntityDraw;
using Asset=OptiCraft::Vulkan::EntityAsset;
using Exchange=Game_Entity_Frame_Exchange<Marker,Bar,Dropped,Draw,Emitter>;
static int passed=0, total=0;
void check(const char* message,bool result){++total;if(result)++passed;std::cout<<(result?"PASS ":"FAIL ")<<message<<'\n';}

Draw make_draw(std::uint64_t tick,const std::shared_ptr<const Asset>& asset){
    Draw d;d.asset=asset;d.pose.model[0]=float(tick);d.pose.bones[0][0]=float(tick);
    d.pose.options={1.f,.25f,0.2f,0.f};d.hiddenMaterial=std::to_string(tick);return d;
}

// Same immutable frame sampled by both backends: positions may change only
// within the two confirmed ticks, with no index-based association.
struct MotionGL { int model=1; Entity_Visual_Motion motion; };
struct MotionItem {
    int kind=1;
    Entity_Visual_Motion motion;
    float visual_time=0,previous_visual_time=0;
    bool same_motion_kind(const MotionItem& o) const { return kind==o.kind; }
};
struct MotionItems { std::vector<MotionItem> items; };
using MotionExchange=Game_Entity_Frame_Exchange<Marker,Bar,MotionItems,Draw,Emitter,int,MotionGL>;
static void motion_tests(){
    Entity_Visual_Id first;
    auto id=first.get();
    Entity_Visual_Id copied(first);
    check("copy receives distinct render identity",copied.get()!=id);
    Entity_Visual_Id moved(std::move(first));
    check("move retains identity and moved-from object is new",moved.get()==id && first.get()!=id);
    copied=moved;
    check("copy assignment receives distinct identity",copied.get()!=id);
    copied=std::move(moved);
    check("move assignment retains identity",copied.get()==id);
    const auto asset=std::make_shared<Asset>();
    auto vk=[&](std::uint64_t id,float x){auto d=make_draw(0,asset);d.motion={id,{x,0,0}};d.pose.model[12]=x;return d;};
    auto gl=[](std::uint64_t id,float x){return MotionGL{1,{id,{x,0,0}}};};
    auto item=[](std::uint64_t id,float x,float time){return MotionItem{1,{id,{x,0,0}},time,time};};
    MotionExchange ex;
    const auto t=MotionExchange::Clock::time_point{}+std::chrono::seconds(1);
    auto publish=[&](std::uint64_t tick,std::uint64_t world,std::vector<Draw> vk_draws,
        std::vector<MotionGL> gl_draws,std::vector<MotionItem> items){
        ex.publish(tick,{}, {},MotionItems{std::move(items)},std::move(vk_draws),{}, {},false,
            std::move(gl_draws),world,.05,t);
    };
    publish(1,1,{vk(1,0),vk(2,10)},{gl(1,0),gl(2,10)},{item(10,0,2)});
    check("first frame snaps",ex.acquire()->motion_alpha_at(t)==1 && !ex.acquire()->mob_draws[0].motion.matched);
    publish(2,1,{vk(2,11),vk(1,1),vk(3,20)},{gl(2,11),gl(1,1)},{item(10,2,2.05f)});
    const auto held=ex.acquire();
    check("reordered draws use stable identity in GL and VK",held->mob_draws[0].motion.previous_offset[0]==-1 && held->mob_draws[1].motion.previous_offset[0]==-1 && held->gl_mob_draws[0].motion.previous_offset[0]==-1);
    check("new entity snaps",!held->mob_draws[2].motion.matched);
    check("item center and spin time retained",held->dropped_items.items[0].motion.previous_offset[0]==-2 && held->dropped_items.items[0].previous_visual_time==2.f);
    check("before sample clamps to beginning",held->motion_alpha_at(t-std::chrono::seconds(1))==0);
    check("after sample clamps to completed pose",held->motion_alpha_at(t+std::chrono::seconds(10))==1 && held->mob_draws[0].motion.offset_at(1)==std::array<float,3>{});
    const auto a=held->motion_alpha_at(t+std::chrono::milliseconds(25));
    check("midpoint in both backends",std::abs(a-.5f)<1e-6f && held->mob_draws[0].motion.offset_at(a)[0]==-.5f && held->gl_mob_draws[0].motion.offset_at(a)[0]==-.5f);
    int distinct=0;float last=-99;
    for(int i=0;i<=40;++i){auto x=held->mob_draws[1].pose.model[12]+held->mob_draws[1].motion.offset_at(held->motion_alpha_at(t+std::chrono::milliseconds(i)))[0];if(x!=last)++distinct;last=x;}
    check("41 distinct positions across 41 samples of one frame",distinct==41);
    std::cout<<"MOTION fixed_tick_positions_before=1 after="<<distinct<<" samples=41\n";
    publish(3,1,{vk(1,40),vk(2,12),vk(2,13)},{gl(1,40)},{item(10,3,2.1f)});
    check("large jump snaps",!ex.acquire()->mob_draws[0].motion.matched && !ex.acquire()->gl_mob_draws[0].motion.matched);
    check("duplicate current IDs snap both draws",!ex.acquire()->mob_draws[1].motion.matched && !ex.acquire()->mob_draws[2].motion.matched);
    auto switched=vk(1,41);switched.asset=std::make_shared<Asset>();
    auto changed=item(10,4,2.15f);changed.kind=2;
    publish(4,1,{vk(2,14),switched},{gl(1,41)},{changed});
    check("duplicate prior IDs cannot be matched",!ex.acquire()->mob_draws[0].motion.matched);
    check("changed model or item kind snaps",!ex.acquire()->mob_draws[1].motion.matched && !ex.acquire()->dropped_items.items[0].motion.matched);
    publish(6,1,{vk(2,15)},{gl(1,42)},{});
    check("missing tick snaps",ex.acquire()->motion_alpha_at(t)==1 && !ex.acquire()->mob_draws[0].motion.matched);
    publish(7,2,{vk(2,16)},{gl(1,43)},{});
    check("changed world identity snaps",!ex.acquire()->mob_draws[0].motion.matched);
    ex.invalidate();publish(8,2,{vk(2,17)},{gl(1,44)},{});
    check("invalidation cannot connect poses",!ex.acquire()->mob_draws[0].motion.matched);
    check("retained frame immutable after replacement",held->mob_draws[1].motion.matched && held->mob_draws[1].motion.previous_offset[0]==-1);
    auto bad=vk(2,std::numeric_limits<float>::infinity());publish(9,2,{bad},{},{});
    check("nonfinite pose never produces interpolated offset",!ex.acquire()->mob_draws[0].motion.matched);
}

int main(){
    Exchange exchange;
    check("initially unpublished",!exchange.acquire());
    auto asset=std::make_shared<Asset>();
    asset->vertices.push_back({});
    std::weak_ptr<const Asset> weak=asset;
    auto first_draw=make_draw(10,asset);
    exchange.publish(10,{{10}},{{10}},Dropped{10},{first_draw},{Emitter{10,{1,2,3},2.f}});
    auto retained=exchange.acquire();
    check("one atomic revision contains all five data channels",retained && retained->simulation_tick==10 &&
        retained->markers.size()==1 && retained->markers[0].tick==10 && retained->boss_bars[0].tick==10 &&
        retained->dropped_items.tick==10 && retained->mob_draws.size()==1 &&
        retained->mob_effects.size()==1 && retained->mob_effects[0].tick==10);
    check("model and one bone matrix captured",retained && retained->mob_draws[0].pose.model[0]==10.f &&
        retained->mob_draws[0].pose.bones[0][0]==10.f);
    check("CPU model asset shared rather than deep-copied",retained && retained->mob_draws[0].asset.get()==asset.get());
    check("hidden-material filter survives publication",retained && retained->mob_draws[0].hiddenMaterial=="10");
    check("captured effect slots remain intact",retained && retained->mob_effects[0].effects==std::vector<int>({1,2,3}));
    first_draw.pose.model[0]=-3.f;
    check("producer pose edits cannot alter published frame",retained && retained->mob_draws[0].pose.model[0]==10.f);
    auto transient=retained->mob_draws[0];transient.pose.options[2]=.5f;
    check("renderer ambient override cannot mutate snapshot",retained && retained->mob_draws[0].pose.options[2]==.2f &&
        transient.pose.options[2]==.5f);
    exchange.publish(11,{{11}},{{11}},Dropped{11},{make_draw(11,asset)},{Emitter{11,{5},3.f}});
    check("retained snapshot remains unchanged after a newer tick",retained &&
        retained->simulation_tick==10 && retained->mob_draws[0].hiddenMaterial=="10" &&
        exchange.acquire()->simulation_tick==11);
    check("new revision has correct animation matrix",exchange.acquire()->mob_draws[0].pose.bones[0][0]==11.f);
    auto old_generation=retained->world_generation;
    exchange.invalidate();
    check("world invalidation removes current snapshot",!exchange.acquire());
    check("in-flight snapshot remains valid across world switch",retained &&
        retained->mob_draws[0].asset && retained->world_generation==old_generation);
    exchange.publish(1,{{1}},{{1}},Dropped{1},{},{});
    check("new world changes generation and discards old drawings",exchange.acquire()->world_generation==old_generation+1 &&
        exchange.acquire()->mob_draws.empty());
    check("empty effects are valid",exchange.acquire()->mob_effects.empty());
    exchange.invalidate();
    asset.reset();first_draw.asset.reset();transient.asset.reset();
    check("in-flight reader retains CPU model after producer releases it",!weak.expired());
    retained.reset();
    check("CPU model released when last reader retires",weak.expired());

    // Race detector: five channels must never mix two sequentially published ticks.
    std::atomic<bool> start{false},stop{false},failed{false};
    std::atomic<int> ready{0},read_count{0};
    constexpr std::uint64_t writes=14000;
    std::vector<std::thread> readers;
    for(int n=0;n<4;++n) readers.emplace_back([&] {
        ready.fetch_add(1);
        while(!start.load(std::memory_order_acquire))std::this_thread::yield();
        std::uint64_t last=0;
        while(!stop.load(std::memory_order_acquire)) {
            auto handle=exchange.acquire();if(!handle)continue;
            const auto tick=handle->simulation_tick;
            if(handle->markers.size()!=1 || handle->boss_bars.size()!=1 ||
               handle->mob_draws.size()!=1 || handle->mob_effects.size()!=1 ||
               handle->markers[0].tick!=tick || handle->boss_bars[0].tick!=tick ||
               handle->dropped_items.tick!=tick || handle->mob_effects[0].tick!=tick ||
               handle->mob_effects[0].effects.size()!=2 ||
               handle->mob_draws[0].pose.model[0]!=float(tick) ||
               handle->mob_draws[0].pose.bones[0][0]!=float(tick) ||
               handle->mob_draws[0].hiddenMaterial!=std::to_string(tick) ||
               tick<last) failed.store(true);
            last=tick;read_count.fetch_add(1,std::memory_order_relaxed);
        }
    });
    while(ready.load()!=4)std::this_thread::yield();
    auto shared=std::make_shared<Asset>();
    exchange.publish(0,{{0}},{{0}},Dropped{0},{make_draw(0,shared)},{Emitter{0,{1,2},1}});
    start.store(true,std::memory_order_release);
    for(std::uint64_t i=1;i<=writes;++i)
        exchange.publish(i,{{i}},{{i}},Dropped{i},{make_draw(i,shared)},{Emitter{i,{1,2},1}});
    stop.store(true,std::memory_order_release);
    for(auto& t:readers)t.join();
    check("four readers never see a mixed five-channel tick",!failed.load() && read_count.load()>0);
    check("last tick visible",exchange.acquire()->simulation_tick==writes);
    check("last frame pose and effect have matching ticks",exchange.acquire()->mob_draws[0].pose.model[0]==float(writes) &&
        exchange.acquire()->mob_effects[0].tick==writes);

    // Costs must be measured, not inferred from the atomic pointer alone.
    constexpr int iterations=1500;
    constexpr std::size_t entities=192,emitters=32;
    std::vector<Draw> draws;std::vector<Emitter> sources;
    for(std::size_t i=0;i<entities;++i)draws.push_back(make_draw(i,shared));
    for(std::size_t i=0;i<emitters;++i)sources.push_back({i,{1,2,3},1.f});
    auto start_time=std::chrono::steady_clock::now();
    for(int i=0;i<iterations;++i)exchange.publish(i,{{std::uint64_t(i)}},{{std::uint64_t(i)}},
        Dropped{std::uint64_t(i)},draws,sources);
    const auto publish_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start_time).count()/iterations;
    start_time=std::chrono::steady_clock::now();std::uint64_t hash=0;
    for(int i=0;i<iterations;++i){auto h=exchange.acquire();hash+=h->mob_draws.size()+h->mob_effects.size()+h->simulation_tick;}
    const auto acquire_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start_time).count()/iterations;
    check("192 skeleton poses and 32 emitters published",exchange.acquire()->mob_draws.size()==entities &&
        exchange.acquire()->mob_effects.size()==emitters);
    check("large immutable frame remains readable",hash==std::uint64_t(iterations)*(entities+emitters+iterations-1));
    check("entity pose data is exactly CPU-only value type",sizeof(OptiCraft::Vulkan::EntityPose)==4192);
    std::cout<<"BENCH copies=192 emitters=32 publish_us="<<publish_us<<" acquire_us="<<acquire_us
             <<" payload_pose_bytes="<<(entities*sizeof(OptiCraft::Vulkan::EntityPose))<<'\n';
    motion_tests();
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
