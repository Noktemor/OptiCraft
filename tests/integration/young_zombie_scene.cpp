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
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr uint32_t pigments[]={0x01dc2727u,0x01265cecu};
int main(int argc,char** argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const auto mob_path=root/"wild_mobs_superflat.txt";
    if(argc==3){
        std::ifstream input(mob_path);ck(bool(input),"saved mobs");
        Wild_Mob_Save::Store store;store.load(input);bool adult=false,young=false;size_t youngCount=0;
        store.each([&](const auto& r){
            if(r.group!=Wild_Mob_Save::Group::Hostile||r.kind!=unsigned(Hostile_Kind::Zombie))return;
            if(r.tier==Zombie_Variant::young)++youngCount;
            if(r.custom_name!="Adult exhibit"&&r.custom_name!="Young exhibit")return;
            const unsigned i=r.custom_name=="Young exhibit"?1:0;
            ck(r.tier==(i?Zombie_Variant::young:Zombie_Variant::adult),"variant exact");
            Mob_Equipment gear;ck(Wild_Mob_Save::restore_equipment(r,gear),"gear decode");
            for(unsigned j=0;j<4;++j)ck(gear.get(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+j)).leather_color==pigments[i],"gear color");
            if(i)young=true;else adult=true;
        });
        ck(adult&&young&&youngCount>=2,"both seeded variants and explicit summon persist");
        std::cout<<"PASS saved adult, young and additional summoned young variant.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Young zombies";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=8.f;s.player_y=7.f;s.player_z=15.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    // Compact dark pens: both bodies stand at the same initial distance.
    // Leave the camera-facing side open; no daylight burn while testing.
    for(int x:{4,8,12})for(int z=6;z<=10;++z)for(int y=7;y<=9;++y)c.set(x,y,z,B::Stone);
    for(int x=4;x<=12;++x)for(int y=7;y<=9;++y)c.set(x,y,6,B::Stone);
    for(int x=4;x<=12;++x)for(int z=6;z<=10;++z)c.set(x,10,z,B::Stone);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream output(mob_path);output<<Wild_Mob_Save::magic<<'\n';
    for(unsigned i=0;i<2;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=i?Zombie_Variant::young:Zombie_Variant::adult;
        r.hp=20;r.position={6.5f+float(i)*3,7,8.5f};r.yaw=180;r.custom_name=i?"Young exhibit":"Adult exhibit";
        Mob_Equipment gear;
        for(unsigned j=0;j<4;++j){Item_Stack item{B(unsigned(B::Leather_Helmet)+j),1};item.leather_color=pigments[i];gear.set(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+j),item);}
        Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(output,r);
    }
    ck(bool(output),"seeded mobs");std::cout<<"PASS two zombie variants using the same original voxel model and dyed armor.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
