#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/structures/End_City.h"
#include "world/structures/End_City_Loot.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "entities/player/Player.h"
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
using B=Block_Types;
using V=glm::ivec3;
void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<until){
   w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
int main(int argc,char** argv){
 using namespace End_City;
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const auto out=std::filesystem::path(argv[1]);std::filesystem::create_directories(out);
 auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::End);gen->set_generation_algorithm(6);
 std::vector<uint32_t> words,repeat,native;
 Generation_Overlay central(0,2,0,words);gen->place_end_city_in_chunk(central);assert(words.empty());
 std::optional<V> chest;
 for(int cx=32;cx<80&&!chest;++cx)for(int cz=-24;cz<=24&&!chest;++cz){
   Generation_Overlay test(cx,2,cz,words);gen->place_end_city_in_chunk(test);
   if(words.empty())continue;
   Generation_Overlay again(cx,2,cz,repeat);gen->place_end_city_in_chunk(again);assert(words==repeat);
   Generation_Overlay both(cx,2,cz,native,nullptr,nullptr,true);
   collect_generation_overlay(*gen,both);
   assert(native.size()>=8192+words.size());
   assert(std::search(native.begin()+8192,native.end(),words.begin(),words.end())!=native.end());
   test.replay([&](int x,int y,int z,B id){
      if(id==B::Chest){V p=V{cx,2,cz}*32+V{x,y,z};if(gen->end_city_chest_at(p.x,p.y,p.z))chest=p;}
   },[](int,int,int,uint8_t){});
 }
 assert(chest);
 std::optional<Site> found;
 for(unsigned turn=0;turn<4&&!found;++turn)for(const int v:{1,3}){
   const auto d=rotate(14,v,turn);
   Site alt{chest->x-d.x,chest->z-d.z,chest->y-7,turn};
   const auto other=world(alt,14,v==1?3:1);
   if(gen->end_city_chest_at(other.x,chest->y,other.z))found=alt;
 }
 assert(found);const auto& city=*found;
 std::cout<<"Found "<<city.x<<','<<city.y<<','<<city.z<<" yaw="<<city.turn<<" chest "<<chest->x<<','<<chest->y<<','<<chest->z<<'\n';
 World_Settings st;st.seed=31337;st.generation_algorithm=6;st.dimension="end";
 World_File file(out/"end.json");assert(file.save(st));
 const auto pos=[&](int u,int y,int v){const auto q=world(city,u,v);return V{q.x,city.y+y,q.z};};
 const auto platform=pos(5,6,2);
 for(int reload=0;reload<2;++reload){
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,gen->get_storage_key());chunks.set_vertical_radius(1);
    auto block=[&](V p){load(chunks,p);return chunks.get_block_world(p.x,p.y,p.z);};
    assert(block(platform)==(reload?B::Air:B::Purpur_Block));
    assert(block(pos(-4,1,2))==B::Air);assert(block(pos(-8,-1,2))==B::Purpur_Stairs);
    assert(block(pos(9,7,2))==B::Air&&block(pos(14,8,1))==B::Air);
    assert(block(pos(14,7,2))==End_City::end_rod&&block(pos(4,20,4))==End_City::end_rod);
    assert(block(pos(-3,17,1))==B::Purpur_Stairs&&block(pos(-3,17,2))==B::Purpur_Block);
    Player player;
    struct Tread{int u,y,v,dir;};
    std::vector<Tread> steps;
    for(int u=-3;u<=2;++u)steps.push_back({u,u+4,2,1});
    for(int v=1;v>=-1;--v)steps.push_back({3,8-v,v,0});
    for(int u=2;u>=-2;--u)steps.push_back({u,12-u,-2,3});
    for(int v=-1;v<=1;++v)steps.push_back({-3,16+v,v,2});
    const std::array<glm::vec2,4> direction={glm::vec2{0,-1},{1,0},{0,1},{-1,0}};
    for(auto tread:steps){
       const auto p=pos(tread.u,tread.y,tread.v);
       const auto dir=facing(city,tread.dir);
       assert(block(p)==B::Purpur_Stairs&&chunks.get_block_meta_world(p.x,p.y,p.z)==dir);
       assert(block(p+V{0,1,0})==B::Air&&block(p+V{0,2,0})==B::Air);
       const auto d=direction[dir];
       assert(!player.check_collision(glm::vec3(p)+glm::vec3(.5f+.16f*d.x,1.f,.5f+.16f*d.y),chunks));
    }
    assert(block(*chest)==B::Chest);
    auto* e=chunks.get_block_entity(chest->x,chest->y,chest->z);assert(e);
    unsigned n=0;for(const auto& item:e->slots)n+=!item.is_empty();
    if(!reload){
        auto expected=Block_Entity::make(Block_Entity_Type::Chest);
        End_City_Loot::fill(expected,31337,chest->x,chest->y,chest->z);
        assert(n>=2&&n<=6);
        for(size_t j=0;j<e->slots.size();++j)assert(e->slots[j].type==expected.slots[j].type&&e->slots[j].count==expected.slots[j].count);
        for(auto& item:e->slots)item={};
        assert(chunks.set_block_world(platform.x,platform.y,platform.z,B::Air));
        assert(chunks.save_all());
    }else assert(!n);
 }
 std::cout<<"PASS actual cross-section paired city, 17 stair treads with clear headroom, bridge and opened chests, saved loot and changed bridge stay changed.\n";
 for(unsigned j=0;j<120;++j){
   auto e=Block_Entity::make(Block_Entity_Type::Chest);
   End_City_Loot::fill(e,31337,2000+j,72,-1721);
   auto n=0;
   for(auto s:e.slots)if(!s.is_empty()){
     auto it=std::find_if(End_City_Loot::entries.begin(),End_City_Loot::entries.end(),[&](auto a){return s.type==a.type;});
     assert(it!=End_City_Loot::entries.end()&&unsigned(s.count)>=it->lo&&unsigned(s.count)<=it->hi);
     ++n;
   }
   assert(n>=2&&n<=6);
 }
 std::cout<<"PASS 120 generated loot tables with 2–6 rolls and retained Java stack ranges; deterministically shared overlay.\n";
}
