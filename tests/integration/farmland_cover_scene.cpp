#include "world/crafting/Crop_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
namespace fs=std::filesystem;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static constexpr B glass=static_cast<B>(260),gate=static_cast<B>(266);
static constexpr std::array<B,6> covers{B::Stone,glass,B::Stone_Slab,gate,B::Air,B::Wheat_Crop_0};
static constexpr V soil(unsigned i){return V{4+4*int(i),6,8};}
template<class Get> static void verify(Get get){
    for(unsigned i=0;i<covers.size();++i){
        const V p=soil(i);
        const B type=get(p);
        std::cout<<i<<" soil "<<unsigned(type)<<" cover "<<unsigned(get(p+V(0,1,0)))<<'\n';
        ck(i<3?type==B::Dirt:Crop_Manager::is_farmland(type),"solid stone/glass/slab only");
        if(i!=5)ck(get(p+V(0,1,0))==covers[i],"cover preserved");
        else ck(Crop_Manager::is_crop_block(get(p+V(0,1,0))),"crop retained");
    }
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(get_block_props(glass).is_solid&&get_block_props(gate).shape==Block_Shape::FenceGate&&get_block_props(B::Stone_Slab).is_solid,"registry fixture");
    const auto path=fs::absolute(argv[1]);const std::string mode=argc==3?argv[2]:"native";
    auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    World_File f(path/"world.json");
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        verify([&](V p){return b.get(p.x,p.y,p.z);});
        std::cout<<"PASS persisted farmland cover\n";return 0;
    }
    ck(mode=="native"||mode=="seed","mode");ck(fs::create_directories(path),"fresh fixture");
    World_Settings s;s.name="Farmland Cover";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;s.day_time=.75f;
    ck(f.save(s),"world settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    Crop_Manager crops;
    for(unsigned i=0;i<covers.size();++i){
        V p=soil(i);
        b.set(p.x,p.y,p.z,i==0?B::Farmland:B::Farmland_Wet);
        b.set(p.x,p.y,p.z+1,B::Water);
        b.set(p.x,p.y+1,p.z,covers[i]);
        crops.register_farmland(p,i!=0);
    }
    crops.plant(soil(5)+V(0,1,0),Crop_Kind::Wheat);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"saved fixture");
    if(mode=="seed"){
        std::ofstream out(path/"crops_superflat.txt");out<<crops.serialize();ck(bool(out),"crop state");return 0;
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+40s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(16,7,17);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    std::vector<V> changed;auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    crops.update(2.f,w,changed,true);
    verify(get);ck(changed.size()==3,"exact three soil changes");
    crops.update(2.f,w,changed,true);ck(changed.size()==3,"no repeated edits");
    Crop_Manager saved;saved.deserialize(crops.serialize());saved.update(2.f,w,changed,true);
    ck(changed.size()==3,"reload does not repeat edits");
    ck(w.set_block_world(soil(4).x,7,8,B::Stone),"new overhead block");
    saved.update(2.f,w,changed,true);ck(get(soil(4))==B::Dirt&&changed.size()==4,"later placement invalidates existing watered soil");
    std::cout<<"PASS dry/wet cover, gate/air/crop controls, reload and later placement\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
