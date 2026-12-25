#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/chunks/Chunk.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using E=Block_Entity_Type;using V=glm::ivec3;
static void ck(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
static bool same(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path p(argv[2]);const std::string mode=argv[1];
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    World_File file(p/"world.json");
    auto entity_path=p/("block_entities_"+key+".json");
    Item_Stack named{static_cast<B>(92),1,17};named.custom_name="Fall test";named.enchant_efficiency=2;
    const Item_Stack iron{B::Iron_Ingot,5};
    Chunk_Block_Grid high,low;Block_Entity_Map entities;
    if(mode=="verify"){
        ck(file.load_chunk(0,0,0,key,low)&&file.load_chunk(0,1,0,key,high),"saved sections");
        ck(high.get(12,0,16)==B::Air&&high.get(19,0,16)==B::Air&&
            low.get(12,27,16)==B::Chipped_Anvil&&low.get_meta(12,27,16)==3&&
            low.get(19,27,16)==B::Damaged_Anvil&&low.get_meta(19,27,16)==1&&
            low.get(21,27,16)==B::Anvil,"final types and orientation");
        ck(Block_Entity_Store::load(entity_path,entities),"saved owners");
        ck(!entities.contains({12,32,16})&&!entities.contains({19,32,16}),"source owners absent");
        auto a=entities.find({12,27,16}),b=entities.find({19,27,16});
        ck(a!=entities.end()&&b!=entities.end()&&a->second.type==E::Anvil&&b->second.type==E::Anvil&&
            same(a->second.slots[0],named)&&same(a->second.slots[1],iron)&&
            b->second.slots[0].is_empty()&&b->second.slots[1].is_empty(),"filled and lazy station ownership");
        std::cout<<"PASS persisted filled and initially lazy anvils, five-step fall and exact contents.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(p)&&std::filesystem::create_directories(p),"new fixture");
    World_Settings s;s.name="Anvil gravity";s.seed=31337;s.dimension="superflat";s.generation_algorithm=9;s.hydrology_revision=2;
    s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=27.f;s.player_z=16.5f;
    ck(file.save(s),"settings");
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=26;++y)low.set(x,y,z,B::Stone);
    low.set(21,27,16,B::Anvil);high.set(12,0,16,B::Chipped_Anvil);high.set_meta(12,0,16,3);
    high.set(19,0,16,B::Damaged_Anvil);high.set_meta(19,0,16,1);
    ck(file.save_chunk(0,0,0,key,low)&&file.save_chunk(0,1,0,key,high)&&file.flush_chunks(key),"seed grid");
    auto a=Block_Entity::make(E::Anvil);a.slots[0]=named;a.slots[1]=iron;entities.emplace(V{12,32,16},std::move(a));
    ck(Block_Entity_Store::save(entity_path,entities),"seed filled owner");
    std::cout<<"PASS seeded two anvils across chunk boundary (one filled, one lazy) and a supported control.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
