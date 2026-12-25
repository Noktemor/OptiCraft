// Actual Crop_Manager, world edits and physical drops.
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Cactus_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <cmath>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    const V up{0,1,0},side{1,0,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    Crop_Manager seed;Dropped_Item_Manager drops;std::vector<V> changed;
    std::vector<V> cacti;
    // 6 layers with 100 separated plant sites per exact section.
    for(int y=226;y<=246;y+=4)for(int z=2;z<=29;z+=3)for(int x=2;x<=29;x+=3){
        V p{x,y,z};set(p-up,B::Sand);
        set(p+up,B::Air);set(p+2*up,B::Air);
        if((x+z)%2){set(p-up+side,B::Water);set(p,B::Reed);seed.register_reed(p);}
        else{set(p,B::Cactus);seed.register_cactus(p);cacti.push_back(p);}
    }
    ck(seed.reed_count()+seed.cactus_count()==600,"600 tracked plants");
    const auto initial=seed.serialize();
    auto run=[&](bool batch){
        Crop_Manager owner;owner.deserialize(initial);
        const auto start=std::chrono::steady_clock::now();
        for(int i=0;i<600;++i){
            if(batch)owner.tick_stack_plants(1.f/60.f,w,drops,changed);
            else{owner.update_reeds(1.f/60.f,w,drops,changed);owner.update_cacti(1.f/60.f,w,drops,changed);}
        }
        auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        ck(owner.reed_count()+owner.cactus_count()==600&&changed.empty(),"no premature growth or loss");
        // All columns accrue ten seconds of resident simulation (within float summation tolerance).
        std::istringstream in(owner.serialize());std::string row;
        int count=0;
        while(std::getline(in,row)){
            std::istringstream fields(row);char kind;V p;float elapsed;
            if(!(fields>>kind)||kind=='T')continue;
            ck(bool(fields>>p.x>>p.y>>p.z>>elapsed)&&std::abs(elapsed-10.f)<.001f,"timer equivalent");
            ++count;
        }
        ck(count==600,"all timers");
        std::cout<<(batch?"batch":"direct")<<" ms="<<ms<<" plants=600 steps=600\n";
    };
    for(int i=0;i<3;++i){run(false);run(true);run(true);run(false);}
    Crop_Manager owner;owner.deserialize(initial);
    owner.tick_stack_plants(.04f,w,drops,changed);
    auto saved=owner.serialize();ck(saved.starts_with("T "),"fractional batch persisted");
    Crop_Manager loaded;loaded.deserialize(saved);
    loaded.tick_stack_plants(.06f,w,drops,changed);
    ck(!loaded.serialize().starts_with("T "),"restored batch flushed");
    const auto p=cacti.front();set(p+side,B::Stone);
    loaded.tick_stack_plants(.099f,w,drops,changed);ck(get(p)==B::Cactus,"bounded delay before pulse");
    loaded.tick_stack_plants(.001f,w,drops,changed);ck(get(p)==B::Air,"support invalidated within 100ms simulation");
    ck(drops.get_items().size()==1&&drops.get_items().front().stack.type==B::Cactus,"exact one drop");
    std::cout<<"PASS 600 timers, fractional checkpoint, support removal within 100ms and one drop\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
