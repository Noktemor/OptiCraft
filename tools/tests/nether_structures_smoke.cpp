#include "world/structures/Nether_Structures.h"
#include "world/structures/Nether_Loot.h"
#include <cassert>
#include <iostream>
#include <array>
#include <cstdint>

int main(){
 int sites=0, citadels=0, bastions=0, ossuaries=0, chests=0;
 for(uint32_t seed : {1u,8u,45u,12345u})
  for(int cz=-12;cz<=12;++cz)
   for(int cx=-12;cx<=12;++cx){
    auto place=Nether_Structures::site(seed,cx,cz);
    if(!place)continue;
    assert(Nether_Structures::site(seed,cx,cz)->x==place->x);
    assert(Nether_Structures::site(seed,cx,cz)->y==place->y);
    ++sites;
    for(int biome=0;biome<5;++biome){
     place->kind=Nether_Structures::choose_kind(biome,place->layout_seed);
     if(place->kind==Nether_Structures::Kind::Citadel)++citadels;
     if(place->kind==Nether_Structures::Kind::Bastion)++bastions;
     if(place->kind==Nether_Structures::Kind::Ossuary)++ossuaries;
     // Exhaustive XYZ scan for representative cells, bounded in Debug mode.
     // Every other site still checks the exact chest coordinates and seed.
     int found=0;
     if((cx&7)==0 && (cz&7)==0){
      for(int y=place->y-4;y<place->y+Nether_Structures::max_height;++y)
       for(int z=place->z-Nether_Structures::half_extent;z<=place->z+Nether_Structures::half_extent;++z)
        for(int x=place->x-Nether_Structures::half_extent;x<=place->x+Nether_Structures::half_extent;++x){
         const auto type=Nether_Structures::block_at(*place,x,y,z);
         assert(type==Nether_Structures::block_at(*place,x,y,z));
         if(type&&*type==Block_Types::Chest){
          assert(Nether_Structures::chest_at(*place,x,y,z));++found;
         }
        }
     }else {
      const auto a=Nether_Structures::block_at(*place,place->x,place->y+2,place->z);
      if(a && *a==Block_Types::Chest)++found;
      const auto b=Nether_Structures::block_at(*place,place->x+12,place->y+6,place->z+8);
      if(b && *b==Block_Types::Chest)++found;
     }
     const int expected=place->kind==Nether_Structures::Kind::Ossuary?0:
         place->kind==Nether_Structures::Kind::Bastion?2:1;
     assert(found==expected);
     chests+=found;
     for(int n=0;n<expected;++n){
      const int x=place->x+(n?12:0),y=place->y+(n?6:2),z=place->z+(n?8:0);
      auto chest=Block_Entity::make(Block_Entity_Type::Chest);
      auto againLoot=Block_Entity::make(Block_Entity_Type::Chest);
      Nether_Loot::fill(chest,seed,x,y,z);
      Nether_Loot::fill(againLoot,seed,x,y,z);
      int filled=0;
      for(size_t i=0;i<chest.slots.size();++i){
       assert(chest.slots[i].type==againLoot.slots[i].type);
       assert(chest.slots[i].count==againLoot.slots[i].count);
       filled+=!chest.slots[i].is_empty();
      }
      assert(filled>=3);
     }
    }
   }
 assert(sites>800&&citadels>150&&bastions>150&&ossuaries>100);
 std::cout<<"Nether site plans PASS: "<<sites<<" sites, "<<citadels<<" citadels, "<<bastions<<" bastions, "<<ossuaries<<" ossuaries, "<<chests<<" loot chests\n";
}
