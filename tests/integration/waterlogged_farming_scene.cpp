#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Reed_Rules.h"
#include "world/fluids/Waterlogged.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
namespace fs=std::filesystem;
static void ck(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
struct Case{V soil,water;B block;uint8_t meta;bool wet;};
static constexpr std::array<Case,6> cells{{
    {{4,6,5},{8,6,5},B::Oak_Slab,Waterlogged::bit,true},
    {{16,6,5},{19,7,5},B::Oak_Stairs,uint8_t(Waterlogged::bit|2),true},
    {{27,6,5},{28,6,5},B::Nether_Brick_Fence,Waterlogged::bit,true},
    {{4,6,21},{5,6,21},B::Kelp,0,true},
    {{16,6,21},{17,6,21},B::Oak_Slab,0,false},
    {{27,6,21},{28,5,21},B::Water,0,false}
}};
static constexpr V reed{6,7,13},dry_reed{22,7,13},up{0,1,0};
static constexpr V irrigation(V p){return p-up+V(1,0,0);}
template<class Read> void verify(Read get){
    for(auto c:cells){
        auto b=get(c.soil);std::cout<<"soil "<<c.soil.x<<","<<c.soil.z<<" type="<<unsigned(b)<<" expected wet="<<c.wet<<'\n';
        ck(c.wet?b==B::Farmland_Wet:b==B::Farmland,"hydration control");
        ck(get(c.water)==c.block,"water-bearing shape preserved");
    }
    ck(get(reed)==B::Reed&&get(dry_reed)==B::Air,"logged reed stays; dry unsupported removed");
}
int main(int argc,char** argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);std::string mode=argc==3?argv[2]:"native";
    World_File f(path/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        verify([&](V p){return b.get(p.x,p.y,p.z);});
        for(auto c:cells)ck(b.get_meta(c.water.x,c.water.y,c.water.z)==c.meta,"saved water metadata");
        std::cout<<"PASS persisted four wet soils and two dry controls; both reed supports\n";return 0;
    }
    ck(fs::create_directories(path),"fresh fixture");
    World_Settings s;s.name="Waterlogged Farming";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=13.5f;s.day_time=.75f;
    ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    auto set=[&](V p,B type,uint8_t m=0){b.set(p.x,p.y,p.z,type);b.set_meta(p.x,p.y,p.z,m);};
    Crop_Manager crops;
    for(auto c:cells){
        set(c.soil,B::Farmland);set(c.water,c.block,c.meta);
        if(c.water.y==7)for(auto d:Reed_Rules::sides)set(c.water+d,B::Stone);
        crops.register_farmland(c.soil,false);
    }
    for(auto p:{reed,dry_reed}){
        set(p-up,B::Sand);set(p,B::Reed);
        set(irrigation(p),B::Nether_Brick_Fence,p==reed?Waterlogged::bit:0);
        crops.register_reed(p);
    }
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"fixture save");
    if(mode=="seed"){std::ofstream out(path/"crops_superflat.txt");out<<crops.serialize();ck(bool(out),"crops save");return 0;}
    ck(mode=="native","mode");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(16,7,13);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    std::vector<V> changed;Dropped_Item_Manager drops;auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    for(auto c:cells)ck(Crop_Manager::has_water_nearby(w,c.soil)==c.wet,"initial moisture query");
    crops.update(2.f,w,changed);crops.update_reeds(.1f,w,drops,changed);verify(get);
    ck(crops.reed_count()==1,"dry reed removed");
    // Exact placement and growth through all water-bearing shapes, and loss
    // of the water bit without changing the block's material or orientation.
    const V p{17,12,13},q=irrigation(p);ck(w.set_plant_block_world(p-up,B::Sand,0),"soil");
    for(auto type:{B::Oak_Slab,B::Oak_Stairs,B::Nether_Brick_Fence,B::Kelp,B::Water}){
        const bool logged=Waterlogged::supports(get_block_props(type).shape);
        uint8_t meta=type==B::Oak_Stairs?2:0;
        if(logged){
            ck(w.set_plant_block_world(q,type,meta),"dry shape");
            ck(!crops.plant_reed_world(p,w),"dry cannot plant");
        }
        ck(w.set_plant_block_world(q,type,uint8_t(meta|(logged?Waterlogged::bit:0))),"water cell");
        ck(crops.plant_reed_world(p,w),"plant with water");
        crops.update_reeds(240.f,w,drops,changed);
        ck(get(p+up)==B::Reed,"growth");
        ck(w.set_plant_block_world(q,logged?type:B::Air,meta),"drain");
        for(int j=0;j<3;++j)crops.update_reeds(.1f,w,drops,changed);
        ck(get(p)==B::Air&&get(p+up)==B::Air,"cascade after drain");
    }
    ck(!Crop_Manager::has_water_nearby(w,V(100000,12,100000)),"unloaded ignored");
    auto c=cells[0];ck(w.set_block_meta_world(c.water.x,c.water.y,c.water.z,0),"drain slab");
    ck(!Crop_Manager::has_water_nearby(w,c.soil),"no water after drain");
    crops.update(45.f,w,changed);
    ck(get(c.soil)==B::Dirt,"drained empty soil dries");
    std::cout<<"PASS exact radius and height, wet/dry shapes, aquatic control, five reed placement/growth/drain cycles, unloaded ignored\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
