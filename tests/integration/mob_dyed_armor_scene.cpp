#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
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
    World_Settings s;s.name="Armor gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    // Partition the lanes without obscuring the open side facing the camera.
    for(int x:{3,7,10,14})for(int z=6;z<=12;++z)for(int y=7;y<=8;++y)c.set(x,y,z,B::Stone);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream output(root/"wild_mobs_superflat.txt");output<<Wild_Mob_Save::magic<<'\n';
    // Three real equipped zombies in open lanes; the gear survives noon.
    const unsigned start[]={144,144,144};
    const uint32_t colors[]={0x01dc2727u,0x01265cecu,0u};
    for(unsigned i=0;i<3;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;
        r.hp=20;r.position={5.5f+float(i)*3,7,8.5f};r.yaw=180;
        r.custom_name="Armor "+std::to_string(i);
        Mob_Equipment gear;
        for(unsigned j=0;j<4;++j){Item_Stack dyed{B(start[i]+j),1};dyed.leather_color=colors[i];gear.set(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+j),dyed);}
        Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(output,r);
    }
    ck(bool(output),"save mobs");
    std::cout<<"PASS saved three real equipped zombies.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
