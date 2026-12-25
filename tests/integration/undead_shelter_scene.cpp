#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"wild owner");Wild_Mob_Save::Store m;m.load(in);unsigned found=0;
        m.each([&](const auto& r){if(r.custom_name=="Shade zombie"){
            std::cout<<"saved shade zombie x="<<r.position.x<<" y="<<r.position.y<<" z="<<r.position.z<<" hp="<<r.hp<<'\n';
            ck(r.position.x>=12.f&&r.position.x<=28.f&&r.position.z>=3.f&&r.position.z<=29.f&&r.hp>=10.f,"zombie actually sheltered under roof");++found;
        }});ck(found==1,"unique zombie");return 0;}
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Undead daylight shade";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.has_player_position=true;s.player_x=28.5f;s.player_y=705.f;s.player_z=28.5f;s.day_time=.75f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid c;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            c.set(x,0,z,B::Stone);
            if(cx==0&&cz==0&&x>=12&&x<=27&&z>=3&&z<=28)c.set(x,4,z,B::Stone);
        }
        ck(f.save_chunk(cx,22,cz,g.get_storage_key(),c),"platform section");
    }
    ck(f.flush_chunks(g.get_storage_key()),"floor roof");
    std::ofstream out(root/"wild_mobs.txt");out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=20;r.position={9.5f,705.f,12.5f};r.custom_name="Shade zombie";Wild_Mob_Save::write(out,r);ck(bool(out),"zombie");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
