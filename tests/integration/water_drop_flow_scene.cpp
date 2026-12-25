#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "world/fluids/Waterlogged.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void add(Dropped_Item_Manager& drops,B b,int count,const char* name,V p){
    Item_Stack s{b,count};s.custom_name=name;drops.spawn(s,p,{},0);
}
static const Dropped_Item& get(const Dropped_Item_Manager& d,const char* name){
    for(const auto&i:d.get_items())if(i.stack.custom_name==name)return i;
    throw std::runtime_error(std::string("Missing drop ")+name);
}
static void verify(const Dropped_Item_Manager& d,bool native){
    const auto& e=get(d,"East");const auto& w=get(d,"West");const auto& still=get(d,"Still");const auto& falling=get(d,"Falling");const auto& dry=get(d,"Dry");
    for(const auto* p:{&e,&w,&still,&falling,&dry})std::cout<<p->stack.custom_name<<" count="<<p->stack.count<<" at "<<p->position.x<<','<<p->position.y<<','<<p->position.z<<'\n';
    ck(e.stack.count==4&&w.stack.count==5&&still.stack.count==6&&falling.stack.count==7&&dry.stack.count==8,"all physical stacks retained");
    ck(e.position.x>(native?11.f:6.7f),"east channel carries");ck(w.position.x<(native?20.f:24.3f),"west channel carries");
    ck(std::abs(still.position.x-16.5f)<.12f&&std::abs(still.position.z-13.5f)<.12f,"still water not drift");
    ck(falling.position.y<9.f,"falling water carries downward");
    ck(std::abs(dry.position.x-16.5f)<.05f&&std::abs(dry.position.z-17.5f)<.05f,"dry ground not drift");
    if(native)ck(get(d,"Plant current").position.x>9.5f,"waterlogged plant current continues");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    if(mode=="verify"){
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(in&&drops.load(in),"drop save");verify(drops,false);
        std::cout<<"PASS actual bidirectional channels, still/dry controls and falling shaft.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Water channels";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=12;s.player_z=22.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    auto channel=[&](int first,int direction,int z,bool plant){
        for(int i=0;i<8;++i){const int x=first+direction*i;
            grid.set(x,7,z,plant&&i==3?B::Kelp:B::Water);grid.set_meta(x,7,z,uint8_t(i));
            grid.set(x,7,z-1,B::Stone);grid.set(x,7,z+1,B::Stone);
        }
        grid.set(first-direction,7,z,B::Stone);grid.set(first+direction*8,7,z,B::Stone);
    };
    channel(5,1,4,false);channel(26,-1,4,false);channel(5,1,9,true);
    // Single source with four walls is still, not an inferred current.
    grid.set(16,7,13,B::Water);
    for(auto d:{glm::ivec2(1,0),{-1,0},{0,1},{0,-1}})grid.set(16+d.x,7,13+d.y,B::Stone);
    // Supported top source and a real falling column; native and actual
    // both begin in the interior of the shaft.
    for(int y=7;y<=13;++y){
        grid.set(26,y,13,B::Water);grid.set_meta(26,y,13,y==13?0:Block_Meta::fluid_falling_bit);
        for(auto d:{glm::ivec2(1,0),{-1,0},{0,1},{0,-1}})grid.set(26+d.x,y,13+d.y,B::Stone);
    }
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"channel floor");
    Dropped_Item_Manager drops;
    add(drops,B::Dirt,4,"East",{5.5f,7.4f,4.5f});
    add(drops,B::Stone,5,"West",{26.5f,7.4f,4.5f});
    add(drops,B::Stick,6,"Still",{16.5f,7.4f,13.5f});
    add(drops,B::Sand,7,"Falling",{26.5f,11.5f,13.5f});
    add(drops,B::Dirt,8,"Dry",{16.5f,7.4f,17.5f});
    add(drops,B::Stick,1,"Plant current",{8.3f,7.35f,9.5f});
    if(mode=="seed"){std::ofstream out(root/"dropped_items_superflat.txt");drops.save(out);ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int i=0;i<240;++i)drops.update(.05f,w,{16,12,22},1.8f,nullptr);
    verify(drops,true);
    std::stringstream saved;drops.save(saved);Dropped_Item_Manager reopened;ck(reopened.load(saved),"reopen");
    verify(reopened,true);
    std::cout<<"PASS native bidirectional water transport, plants, still source, shaft, dry and save.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
