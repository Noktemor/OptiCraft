#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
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
    {
        // Seed both plots in a fresh chunk before loading it, avoiding the
        // runtime edit-publication budget while constructing the fixture.
        Chunk_Block_Grid fixture;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)fixture.set(x,7,z,B::Stone);
        for(int x=6;x<=15;++x)for(int z=7;z<=15;++z){
            bool wall=x==6||x==15||z==7||z==15;
            fixture.set(x,7,z,wall?B::Stone:B::Grass);
            for(int y=8;y<=9;++y)fixture.set(x,y,z,wall?B::Stone:B::Air);
        }
        for(int x=18;x<=28;++x)for(int z=7;z<=15;++z){
            bool wall=x==18||x==28||z==7||z==15;
            fixture.set(x,7,z,wall?B::Stone:B::Grass);
            for(int y=8;y<=9;++y)fixture.set(x,y,z,wall?B::Stone:B::Air);
        }
        assert(file.save_chunk(0,0,0,gen->get_storage_key(),fixture)&&file.flush_chunks(gen->get_storage_key()));
        Chunk_Manager w(1,false);load(w);
        const auto type=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
        std::stringstream initial;initial<<magic<<'\n';
        auto lamb=make({10,8,11},"Lamb");lamb.wool=true;lamb.wool_timer=0;
        lamb.breeding.make_baby();write(initial,lamb);
        for(int i=0;i<6;++i){
            auto adult=make({20+2*(i%3),8,9+4*(i/3)},("Adult"+std::to_string(i)).c_str());
            adult.wool=true;adult.wool_timer=0;write(initial,adult);
        }
        Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(initial);
        Mob_Player_View v;v.position={16.5f,8,11.5f};v.alive=false;v.overworld=false;
        Dropped_Item_Manager drops;
        const auto eaten=[&](int x1,int x2){
            int n=0;for(int x=x1;x<=x2;++x)for(int z=8;z<=14;++z)n+=type({x,7,z})==B::Dirt;
            return n;
        };
        int ticks=0;
        for(;ticks<2400&&(!eaten(7,14)||!eaten(19,27));++ticks)(void)m.update_tick(.05f,v,w,drops);
        auto r=records(m);assert(r.size()==7);
        const int lamb_bites=eaten(7,14),adult_bites=eaten(19,27);
        assert(lamb_bites>0&&adult_bites>0);
        const float remaining=r.at("Lamb").breeding.grow_left;
        const float elapsed=ticks*.05f;
        const float expected=std::max(0.f,lamb.breeding.grow_left-elapsed-lamb_bites*60.f);
        assert(std::abs(remaining-expected)<2.f);
        for(const auto& [name,animal]:r)assert(animal.wool&&animal.fleece_color==9);
        assert(drops.get_items().empty());
        assert(w.save_all());std::stringstream saved;m.save_wild(saved);m.shutdown();
        Mobs_Update reload;reload.load_wild(saved);auto after=records(reload);
        assert(after.at("Lamb").breeding.grow_left==remaining);
        reload.shutdown();
        std::cout<<"PASS "<<lamb_bites<<" lamb bites, "<<adult_bites<<" adult bites, "<<ticks
                 <<" ticks, expected remaining "<<expected<<", saved "<<remaining<<"\n";
    }
    std::cout<<"PASS unshorn grazing and lamb growth credit.\n";
}
