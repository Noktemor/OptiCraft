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
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;store.load(wild);unsigned count=0;
        store.each([&](const auto&r){if(r.group==W::Group::Fauna&&r.kind==unsigned(K::Llama)){++count;ck(r.pet.baby&&r.llama_strength>=1&&r.llama_strength<=5,"valid inherited juvenile");}});
        ck(count==1,"one untamed newborn");
        std::ifstream pets(root/"pets.txt");unsigned adults=0;ck(Owned_Animal_Save::read_all(pets,[&](const Pet_Save::Record&r){if(r.kind==K::Llama){++adults;ck(r.llama_strength==2||r.llama_strength==4,"parent strength");ck(r.state.cooldown>0&&r.state.love==0,"breeding committed");}},[](const auto&){}),"pet rows");
        ck(adults==2,"two adult parents");std::cout<<"PASS two parents and one inherited newborn\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Llama taming";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=13.5f;s.player_y=705.f;s.player_z=10.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::ofstream owned(root/"pets.txt");owned<<Pet_Save::magic<<'\n';
    for(unsigned n=0;n<2;++n){Pet_Save::Record r;r.kind=K::Llama;r.position={10.5f+float(n)*3.f,705.f,10.5f};r.health=20;r.state.tamed=true;r.state.love=Pets::love_ticks;r.llama_strength=n?4:2;Pet_Save::write(owned,r);}
    ck(bool(owned),"parent records");Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS llama arena\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
