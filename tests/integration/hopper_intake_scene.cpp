#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Entity_Store.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "world/logic/Hopper_Intake.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <tuple>
using B=Block_Types;using E=Block_Entity_Type;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack named(B b,int n,const char* label){Item_Stack s{b,n};s.custom_name=label;return s;}
static int count(const Block_Entity&e,const char* name){int n=0;for(const auto&s:e.slots)if(s.custom_name==name)n+=s.count;return n;}
static int count(const Dropped_Item_Manager& d,const char* name){int n=0;for(const auto&i:d.get_items())if(i.stack.custom_name==name)n+=i.stack.count;return n;}
static void pure(){
    const glm::ivec3 p{10,6,4};auto h=Block_Entity::make(E::Hopper);Dropped_Item_Manager d;
    auto add=[&](const char* label,V pos,int n=1){d.spawn(named(B::Dirt,n,label),pos,{},0);};
    add("High water",{10.5f,7.795f,4.5f});add("Edge",{9.90f,7.6f,4.5f});add("Touch only",{9.875f,7.6f,4.5f});
    add("Above roof",{10.5f,8.001f,4.5f});add("Below bowl",{10.5f,6.2f,4.5f});add("Bowl",{10.5f,6.65f,4.5f});
    auto idx=d.hopper_index();ck(d.collect_hopper(p,h,idx),"real intake");
    ck(count(h,"High water")==1&&count(h,"Edge")==1&&count(h,"Bowl")==1,"three real body overlaps");
    ck(count(d,"Touch only")==1&&count(d,"Above roof")==1&&count(d,"Below bowl")==1,"three outside controls");
    {
        Dropped_Item_Manager shared;shared.spawn(named(B::Stone,3,"Shared"),{10.f,7.5f,4.5f},{},0);
        auto l=Block_Entity::make(E::Hopper),r=Block_Entity::make(E::Hopper);const auto idx=shared.hopper_index();
        ck(shared.collect_hopper({9,6,4},l,idx),"first adjacent hopper");
        ck(!shared.collect_hopper(p,r,idx)&&count(l,"Shared")==3&&count(r,"Shared")==0,"no duplication adjacent index");
    }
    {
        Dropped_Item_Manager partial;partial.spawn(named(B::Dirt,3,"Partial"),{10.5f,7.8f,4.5f},{},0);
        auto h=Block_Entity::make(E::Hopper);for(auto&s:h.slots)s={B::Stone,64};h.slots[0]=named(B::Dirt,63,"Partial");
        ck(partial.collect_hopper(p,h,partial.hopper_index())&&count(h,"Partial")==64&&count(partial,"Partial")==2,"one accepted two retained");
    }
    ck(!Hopper_Intake::upper_open(B::Stone)&&Hopper_Intake::upper_open(B::Soul_Sand)&&Hopper_Intake::upper_open(B::Water),"full versus partial block");
    std::cout<<"PASS exact loose intake geometry, shared index and partial capacity.\n";
}
static void verify(const Block_Entity_Map& map,const Dropped_Item_Manager& d){
    for(const auto& [x,label,n]:{std::tuple{12,"Channel",4},std::tuple{18,"Floating",5},std::tuple{22,"Soul sand",6}}){
        auto it=map.find(glm::ivec3{x,6,4});ck(it!=map.end(),"saved hopper");
        std::cout<<label<<" collected "<<count(it->second,label)<<'\n';ck(count(it->second,label)==n&&count(d,label)==0,label);
    }
    auto blocked=map.find(glm::ivec3{26,6,4});ck(blocked!=map.end()&&count(blocked->second,"Blocked")==0&&count(d,"Blocked")==7,"full block prevents pickup");
    std::cout<<"PASS channel, high source and soul sand intake; covered hopper untouched.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    const auto stored=root/("block_entities_"+key+".json");
    if(mode=="verify"){
        Block_Entity_Map map;ck(Block_Entity_Store::load(stored,map),"saved containers");
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"saved drops");verify(map,d);return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Water hopper intake";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=10;s.player_z=18.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int i=0;i<8;++i){int x=5+i;grid.set(x,7,4,B::Water);grid.set_meta(x,7,4,uint8_t(i));grid.set(x,7,3,B::Stone);grid.set(x,7,5,B::Stone);}
    grid.set(4,7,4,B::Stone);grid.set(13,7,4,B::Stone);
    grid.set(18,7,4,B::Water);for(auto v:{glm::ivec2(1,0),{-1,0},{0,1},{0,-1}})grid.set(18+v.x,7,4+v.y,B::Stone);
    grid.set(22,7,4,B::Soul_Sand);grid.set(26,7,4,B::Stone);
    Block_Entity_Map map;for(int x:{12,18,22,26}){grid.set(x,6,4,B::Hopper);map.emplace(glm::ivec3{x,6,4},Block_Entity::make(E::Hopper));}
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key)&&Block_Entity_Store::save(stored,map),"grid and owners");
    Dropped_Item_Manager d;d.spawn(named(B::Dirt,4,"Channel"),{5.5f,7.4f,4.5f},{},0);
    d.spawn(named(B::Stone,5,"Floating"),{18.5f,7.795f,4.5f},{},0);
    d.spawn(named(B::Sand,6,"Soul sand"),{22.5f,7.876f,4.5f},{},0);
    d.spawn(named(B::Stick,7,"Blocked"),{26.5f,8.01f,4.5f},{},0);
    if(mode=="seed"){std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"seed drops");return 0;}
    pure();
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int i=0;i<240;++i){
        d.update(.05f,w,{16,10,18},1.8f,nullptr);auto idx=d.hopper_index();
        w.update_hoppers([&](glm::ivec3 p){return i<40&&p==glm::ivec3(18,6,4);},[&](glm::ivec3 p,Block_Entity& e){return d.collect_hopper(p,e,idx,&w);});
        if(i==39)ck(count(d,"Floating")==5&&count(*w.get_block_entity(18,6,4),"Floating")==0,"powered hopper remains locked");
    }
    Block_Entity_Map result;for(int x:{12,18,22,26}){const auto* e=w.get_block_entity(x,6,4);ck(e,"resident hopper");result.emplace(glm::ivec3{x,6,4},*e);}
    verify(result,d);
    ck(w.save_all(),"saved owner");
    std::stringstream data;d.save(data);Dropped_Item_Manager reopened;ck(reopened.load(data),"reopen drops");Block_Entity_Map persisted;ck(Block_Entity_Store::load(stored,persisted),"reopen hoppers");verify(persisted,reopened);
    std::cout<<"PASS native real chunk hopper scheduler, water flow, save.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
