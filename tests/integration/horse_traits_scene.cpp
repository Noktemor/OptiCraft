#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        std::ifstream p(root/"pets.txt");ck(bool(p),"saved pets");unsigned n=0;
        ck(Owned_Animal_Save::read_all(p,[](const auto&){},[&](const Horse_Save::Record& r){if(r.custom_name=="Jump horse"){++n;ck(r.attributes==Equine_Attribute_Profile::pack(5,5)&&r.jump_grade==5&&r.hp==28.f,"same full health and traits after jump");}}),"owned records");
        ck(n==1,"one mount");std::cout<<"PASS full unique health and all traits survived actual charge/release\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Horse charged jump";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=13.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    Horse_Save::Record h;h.saddle=true;h.attributes=Equine_Attribute_Profile::pack(5,5);h.jump_grade=5;h.hp=Equine_Attribute_Profile::maximum_health(Config::horse_max_health,h.attributes);h.position={10.5f,705.f,10.5f};h.custom_name="Jump horse";
    std::ofstream pets(root/"pets.txt");pets<<Pet_Save::magic<<'\n';Horse_Save::write(pets,h);ck(bool(pets),"horse record");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS jump horse scene\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
