#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/hostile/Hostile_Mob.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream in(root/"wild_mobs_superflat.txt");ck(bool(in),"wild owner");Wild_Mob_Save::Store m;m.load(in);unsigned seen=0;
        m.each([&](const auto& r){
            if(r.custom_name!="Bed cow"&&r.custom_name!="Bed pig"&&r.custom_name!="Bed zombie")return;
            std::cout<<r.custom_name<<" hp="<<r.hp<<" y="<<r.position.y<<'\n';
            const float cap=r.custom_name=="Bed zombie"?20.f:10.f;
            ck(r.hp>=cap-8.f&&r.hp<=cap-6.f&&r.position.y>=7.56f&&r.position.y<=7.70f,"half damage including any secondary rebound and real final bed surface");++seen;
        });ck(seen==3,"three unique owners");return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Mob mattress fall";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;s.day_time=.75f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const B bed=static_cast<B>(420);const int xs[]={6,13,20};const char* names[]={"Bed cow","Bed pig","Bed zombie"};
    for(int x:xs){
        c.set(x,7,8,bed);c.set_meta(x,7,8,Block_Meta::facing_east);c.set(x+1,7,8,bed);c.set_meta(x+1,7,8,Block_Meta::facing_east|Bed_Mechanics::kHead);
        for(int y=7;y<24;++y){for(int q=x-1;q<=x+2;++q){c.set(q,y,7,B::Stone);c.set(q,y,9,B::Stone);}c.set(x-1,y,8,B::Stone);c.set(x+2,y,8,B::Stone);}
        c.set(x,24,8,B::Stone);c.set(x+1,24,8,B::Stone);
    }
    ck(f.save_chunk(0,0,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"section");
    std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
    for(int i=0;i<3;++i){Wild_Mob_Save::Record r;r.group=i==0?Wild_Mob_Save::Group::Passive:i==1?Wild_Mob_Save::Group::Pig:Wild_Mob_Save::Group::Hostile;
        r.kind=i==0?unsigned(Passive_Kind::Cow):unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=i==2?20:10;r.position={xs[i]+.5f,17.f,8.5f};r.custom_name=names[i];Wild_Mob_Save::write(out,r);}
    ck(bool(out),"mobs");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
