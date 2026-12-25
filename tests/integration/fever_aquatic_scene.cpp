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
    World_Settings s;s.name="Fever aquatic gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=15.5f;s.player_y=705.f;s.player_z=18.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    for(int x=2;x<=28;++x)for(int z=5;z<=15;++z)for(int y=1;y<=4;++y){
        if(x==2||x==28||z==5||z==15)c.set(x,y,z,B(260));
        else if(y<=3)c.set(x,y,z,B::Water);
    }
    ck(file.save_chunk(0,22,0,key,c)&&file.flush_chunks(key),"water enclosure");
    std::ofstream output(root/"wild_mobs.txt");output<<W::magic<<'\n';
    const char* labels[5]={"Fever Fish","Fever Dolphin","Fever Turtle","Fever Axolotl","Fever Squid"};
    constexpr Aquatic::Kind kinds[]={Aquatic::Kind::Fish,Aquatic::Kind::Dolphin,Aquatic::Kind::Turtle,Aquatic::Kind::Axolotl,Aquatic::Kind::Squid};
    for(int i=0;i<5;++i){
        W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kinds[i]);r.tier=0;
        r.hp=Aquatic::get(kinds[i]).hp;r.position={5.5f+float(i)*5,705.7f,10.5f};r.yaw=0;r.custom_name=labels[i];
        W::write(output,r);
    }
    ck(bool(output),"saved mobs");std::cout<<"PASS five real aquatic mobs in scene "<<group<<'\n';
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
