#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/animals/Passive_Animal.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);World_File file(root/"world.json");
    if(std::string(argv[1])=="seed"){
        ck(std::filesystem::create_directories(root),"fresh");
        World_Settings s;s.name="Soul sand contact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=24.5f;s.player_y=9.f;s.player_z=8.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
        World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,y==6&&x>=16?B::Soul_Sand:B::Stone);
        ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor");
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
        for(int i=0;i<2;++i){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(Passive_Kind::Cow);r.position={i?24.5f:8.5f,7,13.5f};r.hp=10;r.custom_name=i?"Soul cow":"Stone cow";Wild_Mob_Save::write(out,r);}
        ck(bool(out),"cows");
    }else{
        World_Settings s;ck(file.load(s)&&s.has_player_position,"player save");std::cout<<"player feet "<<s.player_y<<'\n';ck(std::abs(s.player_y-6.876f)<.025f,"player feet exact");
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);unsigned n=0;
        store.each([&](const auto&r){if(r.custom_name=="Soul cow"||r.custom_name=="Stone cow"){++n;std::cout<<r.custom_name<<" feet "<<r.position.y<<'\n';ck(std::abs(r.position.y-(r.custom_name=="Soul cow"?6.876f:7.001f))<.035f,"cow exact support");}});
        ck(n==2,"both cow owners");
        std::cout<<"PASS actual player and cow physical contacts persisted.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
