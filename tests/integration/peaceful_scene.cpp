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
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        World_File f(root/"world.json");World_Settings s;ck(f.load(s)&&s.player_vitals.has_value(),"saved vitals");
        const auto v=*s.player_vitals;
        ck(v.health>=12&&v.food>=12&&v.exhaustion<.001f,"peaceful restores hunger and health without exhaustion");
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;store.load(wild);unsigned pig=0,hostile=0;
        store.each([&](const auto&r){hostile+=W::hostile_record(r);if(r.group==W::Group::Pig&&r.custom_name=="Peaceful pig")++pig;});
        ck(pig==1&&hostile==0,"existing passive retained, no hostile records");
        std::cout<<"PASS saved HP "<<v.health<<", food "<<v.food<<", exhaustion "<<v.exhaustion<<", pig "<<pig<<", hostile "<<hostile<<"\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Peaceful mode";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;
    s.player_vitals=Player_Vitals::State{};s.player_vitals->health=8;s.player_vitals->food=4;s.player_vitals->saturation=0.f;s.player_vitals->exhaustion=3.f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    // A pen preserves the original named passive throughout the test.
    for(int x=8;x<=11;++x)for(int z=8;z<=11;++z)if(x==8||x==11||z==8||z==11)for(int y=1;y<=3;++y)c.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::magic<<'\n';
    W::Record pig;pig.group=W::Group::Pig;pig.hp=10;pig.position={9.5f,705.f,9.5f};pig.custom_name="Peaceful pig";W::write(wild,pig,10);
    W::Record zombie;zombie.group=W::Group::Hostile;zombie.kind=unsigned(Hostile_Kind::Zombie);zombie.hp=20;zombie.position={15.5f,705.f,11.5f};zombie.custom_name="Legacy zombie";W::write(wild,zombie,10);ck(bool(wild),"seed animals");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS peaceful world seed\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
