#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Armor_Stands.h"
#include "world/blocks/Chainmail_Armor.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Armor gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    const auto standsPath=root/"armor_stands_superflat.txt";Armor_Stands stands;ck(stands.open(standsPath),"new armor display store");
    const unsigned start[]={102,Chainmail_Armor::first,152};
    for(unsigned i=0;i<3;++i){
        ck(stands.place({6+int(i)*2,7,8},2),"display place");
        for(unsigned j=0;j<4;++j)ck(stands.equip(i,j,{B(start[i]+j),1}),"display equip");
    }
    std::ofstream output(standsPath);stands.write(output);ck(bool(output),"store gear");
    std::cout<<"PASS three actual equipment displays, iron, chainmail and gold.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
