#include "entities/player/Player_Vitals.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using K=Aquatic::Kind;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        World_File f(root/"world.json");World_Settings s;ck(f.load(s)&&s.player_vitals.has_value(),"saved vitals");
        ck(s.player_vitals->health==19,"exactly one health lost");
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;store.load(wild);unsigned count=0;
        store.each([&](const auto&r){if(r.group==W::Group::Fauna&&r.kind==unsigned(K::Llama)){++count;ck(r.hp<20&&r.hp>0,"attacked llama remains alive");}});
        ck(count==1,"one llama");std::cout<<"PASS exactly 19 HP, llama alive\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Llama taming";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.player_vitals=Player_Vitals::State{};s.player_vitals->food=10;s.player_vitals->saturation=0;
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=13.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y)for(int z=8;z<=15;++z)for(int x=8;x<=12;++x)
        if(x==8||x==12||z==8||z==15)c.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Llama);r.position={10.5f,705.f,10.5f};r.hp=20;r.llama_strength=2;r.custom_name="Test llama";
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::v16_magic<<'\n';W::write(wild,r,16);ck(bool(wild),"llama record");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS llama arena\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
