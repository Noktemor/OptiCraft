#include "entities/hostile/Hostile_Kind.h"
#include "entities/player/Player_Vitals.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Difficulty arrow";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;
    s.player_vitals=Player_Vitals::State{};s.day_time=.75f;s.player_vitals->food=16;s.player_vitals->saturation=0.f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::magic<<'\n';
    W::Record skeleton;skeleton.group=W::Group::Hostile;skeleton.kind=unsigned(Hostile_Kind::Skeleton);skeleton.hp=20;skeleton.position={12.5f,705.f,19.5f};skeleton.custom_name="Difficulty archer";skeleton.equip[std::size_t(Mob_Equipment_Slot::MainHand)]=unsigned(B::Bow);W::write(wild,skeleton,10);ck(bool(wild),"seed archer");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS difficulty arrow world seed\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
