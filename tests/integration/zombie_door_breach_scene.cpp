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
int main(int argc,char**argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];const std::string kind=argv[2];
    const B door=kind=="metal"?B(430):B(299);
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();
    World_File file(root/"world.json");
    if(argc==4){
        Chunk_Block_Grid c;ck(file.load_chunk(0,0,0,key,c),"durable section");
        bool broken=kind=="hard";if(kind=="griefing_off"){World_Settings saved;ck(file.load(saved)&&!saved.game_rules.enabled(World_Game_Rules::Rule::Mob_Griefing),"saved rule");}
        ck(c.get(6,7,8)==(broken?B::Air:door)&&c.get(6,8,8)==(broken?B::Air:door),"expected exact pair");
        ck(c.get_meta(6,7,8)==(broken?0:1)&&c.get_meta(6,8,8)==(broken?0:9),"exact pair meta");
        ck(c.get(6,9,8)==B::Stone&&c.get(6,7,7)==B::Stone&&c.get(6,7,9)==B::Stone,"adjacent supports intact");
        std::cout<<"PASS durable "<<kind<<" exact door pair.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Zombie door";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=8.5f;
    if(kind=="griefing_off")s.game_rules.set(World_Game_Rules::Rule::Mob_Griefing,false);
    ck(file.save(s),"world settings");Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(int x=4;x<=10;++x){for(int y=7;y<=10;++y){c.set(x,y,7,B::Stone);c.set(x,y,9,B::Stone);}c.set(x,10,8,B::Stone);}
    for(int y=7;y<=9;++y){c.set(4,y,8,B::Stone);c.set(10,y,8,B::Stone);}
    c.set(6,7,8,door);c.set_meta(6,7,8,1);
    c.set(6,8,8,door);c.set_meta(6,8,8,9);
    c.set(6,9,8,B::Stone);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"save cabin");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=20;r.position={5.5f,7,8.5f};r.yaw=90;r.custom_name="Door zombie";
    Mob_Equipment gear;gear.set(Mob_Equipment_Slot::Helmet,{B::Iron_Helmet,1});Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(mobs,r);ck(bool(mobs),"mob save");
    std::cout<<"PASS fresh "<<kind<<" cabin.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
