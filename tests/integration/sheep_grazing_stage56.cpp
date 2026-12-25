#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <map>
#include <sstream>
#include <thread>
#include <iostream>
using B=Block_Types;
using namespace Wild_Mob_Save;
using V=glm::ivec3;
Record make(V feet,const char* name,float dx=.5f){
    Record r;r.group=Group::Passive;r.kind=1;r.hp=8;
    r.position=glm::vec3(feet)+glm::vec3(dx,0,.5f);
    r.wool=false;r.wool_timer=.05f;r.fleece_color=9;r.custom_name=name;
    return r;
}
auto records(const Mobs_Update& m){
    std::stringstream file;m.save_wild(file);
    Store s;s.load(file);
    std::map<std::string,Record> found;
    s.each([&](const auto& r){if(!r.custom_name.empty())assert(found.emplace(r.custom_name,r).second);});
    return found;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto path=std::filesystem::path(argv[1]);std::filesystem::create_directories(path);
    const World_File file(path/"world.json");
    World_Settings st;st.name="grazing";st.seed=31337;st.generation_algorithm=6;st.dimension="superflat";assert(file.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(6);
    const auto load=[&](Chunk_Manager& w){
        w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
            w.update_player_position(14.5f,8.f,12.5f);std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
        assert(w.is_chunk_loaded(0,0,0));
    };
    const V turf{8,8,11},leaf{11,8,11},stone{14,8,11},flowers{17,8,11},removed{20,8,11},shared{23,8,11},high{26,13,11};
    const V down(0,1,0);
    std::stringstream persisted;
    {
        Chunk_Manager w(1,false);load(w);
        const auto type=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
        const auto put=[&](V p,B b){if(type(p)!=b)assert(w.set_plant_block_world(p,b));};
        for(int x=6;x<=28;++x)for(int z=9;z<=14;++z)put({x,7,z},B::Stone);
        for(auto p:{turf,leaf,flowers,removed,shared})put(p-down,B::Grass);
        put(leaf,B::Tall_Grass);put(flowers,B::Rose);
        // Airborne sheep can see turf, but must not bite before landing.
        put({26,7,11},B::Grass);
        std::stringstream initial;initial<<magic<<'\n';
        write(initial,make(turf,"Turf"));write(initial,make(leaf,"Plant"));
        write(initial,make(stone,"Stone"));write(initial,make(flowers,"Flowers"));
        write(initial,make(removed,"Removed"));write(initial,make(shared,"First",.45f));write(initial,make(shared,"Second",.55f));
        write(initial,make(high,"Air"));
        Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(initial);
        Mob_Player_View v;v.position={15.5f,8,13.5f};v.alive=false;v.overworld=false;
        Dropped_Item_Manager drops;
        for(int i=0;i<5;++i)(void)m.update_tick(.05f,v,w,drops);
        auto r=records(m);
        assert(r.size()==8&&r.at("Air").position.y>11.f);
        assert(type(turf-down)==B::Grass&&type(shared-down)==B::Grass&&!r.at("Turf").wool);
        // A player changes this patch after the chewing pose begins.
        put(removed-down,B::Stone);
        for(int i=0;i<17;++i)(void)m.update_tick(.05f,v,w,drops);
        r=records(m);
        assert(r.at("Turf").wool&&r.at("Plant").wool&&r.at("Turf").fleece_color==9&&r.at("Plant").fleece_color==9);
        // The test drop is high enough to be airborne, but not lethal under
        // the later shared mob fall-damage rules.
        assert(!r.at("Stone").wool&&!r.at("Removed").wool&&!r.at("Flowers").wool&&!r.at("Air").wool);
        assert(r.at("First").wool!=r.at("Second").wool);
        assert(type(turf-down)==B::Dirt&&type(shared-down)==B::Dirt);
        assert(type(leaf)==B::Air&&type(leaf-down)==B::Grass);
        assert(type(stone-down)==B::Stone&&type(removed-down)==B::Stone&&type(flowers)==B::Rose);
        assert(type({26,7,11})==B::Grass&&drops.get_items().empty());
        // Multiple further ticks must not eat the turf beneath an already
        // consumed tall grass patch once fleece has been restored.
        for(int i=0;i<6;++i)(void)m.update_tick(.05f,v,w,drops);
        assert(type(leaf-down)==B::Grass);
        assert(w.save_all());m.save_wild(persisted);m.shutdown();
    }
    {
        Chunk_Manager w(1,false);load(w);
        assert(w.get_block_world(turf.x,7,turf.z)==B::Dirt&&w.get_block_world(leaf.x,8,leaf.z)==B::Air);
        Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(persisted);
        auto loaded=records(m);
        assert(loaded.at("Turf").wool&&loaded.at("Turf").fleece_color==9&&
            !loaded.at("Stone").wool&&!loaded.at("Removed").wool);
        m.shutdown();
    }
    std::cout<<"PASS grass and tall grass, protected flowers, stone and airborne refusal, stale edit cancelled, one winner per turf, no drop, and save/reload.\n";
}
