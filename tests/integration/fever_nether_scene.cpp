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
    World_Settings s;s.name="Fever Nether gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="nether";s.game_mode="creative";s.has_player_position=true;s.player_x=15.5f;s.player_y=17.f;s.player_z=23.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Nether);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<=16;++y)c.set(x,y,z,B::Stone);for(int y=17;y<32;++y)if(x==0||x==31||z==0||z==31||y==31)c.set(x,y,z,B::Stone); };
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"farm floor");
    std::ofstream wild(root/"wild_mobs_nether.txt");wild<<W::magic<<'\n';
    constexpr Hostile_Kind kinds[]={Hostile_Kind::Emberback,Hostile_Kind::BloodrootFang,Hostile_Kind::AzurePhantom,Hostile_Kind::EchoWailer,Hostile_Kind::BasaltHopper};
    const char* labels[]={"Fever Emberback","Fever Bloodroot","Fever Phantom","Fever Wailer","Fever Hopper"};
    for(int i=0;i<5;++i){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kinds[i]);r.tier=0;r.hp=i==3?6.f:10.f;r.position={7.5f+float(i)*4,17.f,13.5f};r.custom_name=labels[i];W::write(wild,r);}
    ck(bool(wild),"saved wild invertebrates");std::cout<<"PASS five Nether enemies in scene "<<group<<'\n';
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
