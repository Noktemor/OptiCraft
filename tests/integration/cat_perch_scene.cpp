#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Chest_Visual.h"
#include "mobs/Pet_Save.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Cat on paired chest";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=10.5f;s.player_y=7.f;s.player_z=12.5f;s.day_time=.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    c.set(10,7,10,B::Chest);c.set_meta(10,7,10,Chest_Visual::pair(0,0,true,false));c.set(11,7,10,B::Chest);c.set_meta(11,7,10,Chest_Visual::pair(0,0,true,true));
    ck(f.save_chunk(0,0,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"section");
    Block_Entity_Map map;auto a=Block_Entity::make(Block_Entity_Type::Chest),b=Block_Entity::make(Block_Entity_Type::Chest);
    a.paired_dx=1;b.paired_dx=-1;a.slots[0]={B::Stone,3};b.slots[0]={B::Dirt,5};
    map.emplace(glm::ivec3(10,7,10),std::move(a));map.emplace(glm::ivec3(11,7,10),std::move(b));
    ck(Block_Entity_Store::save(root/"block_entities_superflat_Classic.json",map),"paired chest owner");
    std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';Pet_Save::Record r;r.kind=Aquatic::Kind::Cat;r.health=10;r.position={12.6f,7.f,10.5f};r.state.tamed=true;r.state.sitting=false;r.custom_name="Chest cat";Pet_Save::write(out,r);ck(bool(out),"cat beside other half");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
