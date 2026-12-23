#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/structures/End_Ship.h"
#include "world/structures/Rift_Loot.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <thread>
#include <chrono>
#include <iostream>
using V=glm::ivec3;
using B=Block_Types;
static void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto stop=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<stop){
   w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
   std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
int main(int argc,char** argv){
 using namespace End_City;
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
 auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::End);gen->set_generation_algorithm(6);
 std::optional<Site> ship;
 for(int cx=6;cx<=16&&!ship;++cx)for(int cz=-10;cz<=12&&!ship;++cz){
    auto site=anchor(31337,cx,cz);
    if(!site||!End_Ship::candidate(31337,*site))continue;
    const auto p=world(*site,35,2);
    for(int y=68;y<=90;++y)if(gen->rift_chest_kind(p.x,y,p.z)==End_Ship::hold_kind){
        site->y=y-12;ship=site;break;
    }
 }
 assert(ship);
 const auto pos=[&](int u,int y,int v){const auto p=world(*ship,u,v);return V{p.x,ship->y+y,p.z};};
 const auto hold=pos(35,12,2),medicine=pos(23,16,1),brew=pos(23,16,3),mast=pos(32,23,2);
 std::cout<<"Found ship town base "<<ship->x<<","<<ship->y<<","<<ship->z<<", chest "<<hold.x<<","<<hold.y<<","<<hold.z<<" yaw="<<ship->turn<<'\n';
 assert(gen->end_city_chest_at(pos(14,7,1).x,pos(14,7,1).y,pos(14,7,1).z));
 assert(gen->rift_chest_kind(medicine.x,medicine.y,medicine.z)==End_Ship::medicine_kind);
 assert(gen->rift_chest_kind(hold.x,hold.y+1,hold.z)==0);
 const auto chunk=[](V p){return V{Dungeon_Regions::floor_div(p.x,32),Dungeon_Regions::floor_div(p.y,32),Dungeon_Regions::floor_div(p.z,32)};};
 for(const auto p:{hold,mast,medicine}){
    const auto c=chunk(p);std::vector<uint32_t> words,native;
    Generation_Overlay overlay(c.x,c.y,c.z,words);
    gen->place_end_city_in_chunk(overlay);
    assert(!words.empty());
    Generation_Overlay gpu(c.x,c.y,c.z,native,nullptr,nullptr,true);
    collect_generation_overlay(*gen,gpu);
    assert(native.size()>=8192&&std::search(native.begin()+8192,native.end(),words.begin(),words.end())!=native.end());
 }
 World_Settings state;state.seed=31337;state.generation_algorithm=6;state.dimension="end";
 World_File file(dir/"end.json");assert(file.save(state));
 for(int pass=0;pass<2;++pass){
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
    auto get=[&](V p){load(w,p);return w.get_block_world(p.x,p.y,p.z);};
    assert(get(hold)==B::Chest&&get(medicine)==B::Chest&&get(mast)==end_rod);
    assert(get(brew)==B::Alchemy_Station&&w.get_block_entity(brew.x,brew.y,brew.z));
    assert(get(pos(25,9,2))==B::Air&&get(pos(25,10,2))==B::Purpur_Pillar&&get(pos(17,16,2))==B::Air);
    assert(get(pos(25,15,2))==(pass?B::Air:B::Purpur_Block));
    assert(get(pos(30,11,2))==B::End_Stone_Bricks&&get(pos(30,12,2))==B::Air);
    Player player;
    for(int u=26;u<=29;++u){
       const auto p=pos(u,41-u,2);
       assert(get(p)==B::Purpur_Stairs);
       assert(w.get_block_meta_world(p.x,p.y,p.z)==facing(*ship,Block_Meta::facing_west));
       assert(get(p+V{0,1,0})==B::Air&&get(p+V{0,2,0})==B::Air);
       const auto dir=rotate(-1,0,ship->turn);
       assert(!player.check_collision(glm::vec3(p)+glm::vec3(.5f+.16f*dir.x,1.f,.5f+.16f*dir.z),w));
    }
    load(w,hold);auto* cargo=w.get_block_entity(hold.x,hold.y,hold.z);assert(cargo);
    load(w,medicine);auto* meds=w.get_block_entity(medicine.x,medicine.y,medicine.z);assert(meds);
    int wings=0,capsules=0,healing=0,treasure=0;
    for(auto& s:cargo->slots)if(!s.is_empty()){
       if(s.type==B::Rift_Airfoil){
          if(!pass){Inventory inventory;inventory.set_mode(Game_Mode::Survival);
             auto copy=s;assert(copy.damage==0&&inventory.equip_armor_from(copy)&&copy.is_empty());
             assert(inventory.get_armor_slot(1).type==B::Rift_Airfoil);
          }
          wings+=s.count;
       }else if(s.type==B::Wind_Capsule)capsules+=s.count;
       else ++treasure;
    }
    for(auto& s:meds->slots)if(s.type==B::Healing_Draught)healing+=s.count;
    if(!pass){
       assert(wings==1&&capsules>=4&&capsules<=6&&healing==2&&treasure>=2&&treasure<=6);
       for(auto& s:cargo->slots)s={};for(auto& s:meds->slots)s={};
       const auto p=pos(25,15,2);assert(w.set_block_world(p.x,p.y,p.z,B::Air));
       assert(w.save_all());
    }else assert(!wings&&!capsules&&!healing&&!treasure);
 }
 std::cout<<"PASS split town and ship, tapered hull, open hatch and four reachable stair cells, powered flight equipment fits unchanged chest slot, two medicine doses and ordinary treasure. Both emptied caches and deck edit persisted.\n";
}
