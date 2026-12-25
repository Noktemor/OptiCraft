#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Owned_Animal_Save.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using K=Aquatic::Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);World_File file(root/"world.json");
    if(std::string(argv[1])=="seed"){
        ck(std::filesystem::create_directories(root),"fresh");
        World_Settings s;s.name="Soul sand land owners";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=23.5f;s.player_y=707.f;s.player_z=9.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
        World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,0,z,x>=12?B::Soul_Sand:B::Stone);
        ck(file.save_chunk(0,22,0,key,grid)&&file.flush_chunks(key),"floor");
        std::ofstream pets(root/"pets.txt");pets<<Pet_Save::magic<<'\n';
        for(int i=0;i<2;++i){Pet_Save::Record r;r.kind=i?K::Cat:K::Dog;r.position={i?24.5f:5.5f,705,9.5f};r.health=Aquatic::get(r.kind).hp;r.custom_name=i?"Soul cat":"Stone dog";r.state.tamed=true;r.state.sitting=true;Pet_Save::write(pets,r);}
        ck(bool(pets),"pets");
        std::ofstream owners(root/"villagers.txt");owners<<"VILLAGE_1 100\nR 41 25.5 705 13.5 0 0 0 0 0 0 0 0 0 600 20 0 \"\"\nG 42 25.5 705 18.5 25.5 705 18.5 100 \"\" 1\n";ck(bool(owners),"village");
    }else{
        std::ifstream pets(root/"pets.txt");unsigned n=0;ck(Owned_Animal_Save::read_all(pets,[&](const Pet_Save::Record&r){
            if(r.custom_name=="Soul cat"||r.custom_name=="Stone dog"){++n;std::cout<<r.custom_name<<" feet "<<r.position.y<<'\n';ck(std::abs(r.position.y-(r.custom_name=="Soul cat"?704.876f:705.f))<.025f&&r.state.sitting,"pet support");}
        },[](auto const&){}),"pets saved");ck(n==2,"two pets");
        std::ifstream in(root/"villagers.txt");std::string line;n=0;
        while(std::getline(in,line)){std::istringstream row(line);std::string tag;unsigned id;float x,y,z;if(row>>tag>>id>>x>>y>>z&&(id==41||id==42)&&(tag=="R"||tag=="G")){++n;std::cout<<tag<<" feet "<<y<<'\n';ck(std::abs(y-704.876f)<.025f,"village support");}}
        ck(n==2,"two village owners");
        std::cout<<"PASS land fauna and village physical contacts persisted.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
