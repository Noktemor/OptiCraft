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
        std::ifstream p(root/"pets.txt");ck(bool(p),"saved pets");unsigned count=0;
        ck(Owned_Animal_Save::read_all(p,[&](const Pet_Save::Record& r){
            if(r.kind==K::Llama){++count;ck(r.custom_name=="Test llama"&&r.state.tamed&&r.health==20&&!r.state.sitting&&Llama_Tame::valid_capacity(r.cargo.size()),"owned llama state");}
        },[](const auto&){}),"pet records");ck(count==1,"exactly one tamed llama");
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;store.load(wild);
        store.each([&](const auto&r){ck(r.group!=W::Group::Fauna||r.kind!=unsigned(K::Llama),"no duplicated wild llama");});
        std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory save");
        Inventory bag;bag.set_mode(Game_Mode::Survival);bag.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        ck(bag.get_selected_stack().is_empty(),"one chest consumed");
        std::cout<<"PASS one loaded llama and no wild duplicate\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Llama taming";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=13.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y)for(int z=8;z<=15;++z)for(int x=8;x<=12;++x)
        if(x==8||x==12||z==8||z==15)c.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    Pet_Save::Record r;r.kind=K::Llama;r.position={10.5f,705.f,10.5f};r.health=20;r.state.tamed=true;r.custom_name="Test llama";
    std::ofstream owned(root/"pets.txt");owned<<Pet_Save::magic<<'\n';Pet_Save::write(owned,r);ck(bool(owned),"llama record");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Chest,1};
    std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS llama arena\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
