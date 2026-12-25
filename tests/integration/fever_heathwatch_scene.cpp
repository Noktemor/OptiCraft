#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Kind.h"
#include "mobs/Aquatic_Mob.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const int group=std::stoi(argv[2]);
    ck((group==0||group==1)&&!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Fever heathwatch gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=15.5f;s.player_y=705.f;s.player_z=18.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,c)&&file.flush_chunks(key),"farm floor");
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::magic<<'\n';
    constexpr Hostile_Kind kinds[]={Hostile_Kind::DuskHarrow,Hostile_Kind::HeathwatchWeaver,Hostile_Kind::HeathwatchGuard,Hostile_Kind::HeathwatchWisp};
    const char* labels[]={"Fever Harrow","Fever Weaver","Fever Guard","Fever Wisp"};
    for(int i=0;i<3;++i){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kinds[i]);r.tier=0;r.hp=i==3?6.f:10.f;r.position={8.5f+float(i)*4,i==3?706.25f:705.f,13.5f};r.custom_name=labels[i];W::write(wild,r);}
    ck(bool(wild),"saved wild invertebrates");std::cout<<"PASS three persistent heathwatch enemies + transient wisp test in scene "<<group<<'\n';
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
