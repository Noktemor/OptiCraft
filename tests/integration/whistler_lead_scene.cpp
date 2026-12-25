#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Horse_Save.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const bool verify=argc==3;const bool release=verify&&std::string_view(argv[1])=="released";const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        std::ifstream p(root/"pets.txt");ck(bool(p),"saved pets");
        unsigned found=0;ck(Owned_Animal_Save::read_all(p,[&](const auto& h){
            if(h.custom_name=="Lead bird"){++found;ck(h.health==5.f&&!h.state.sitting&&(release?!h.leash:h.leash.mode==Animal_Lead::Mode::Held&&h.leash.paid),"exact cat lead and stand");}
        },[](const auto&){}),"owned records");ck(found==1,"one cat");
        std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));const auto hand=bag.get_selected_stack();
        ck(hand.type==Animal_Lead::item&&hand.count>=1&&hand.count<=2,"lead hand");
        int physical=0;std::ifstream di(root/"dropped_items.txt");if(di){Dropped_Item_Manager drops;ck(drops.load(di),"read item save");
            for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)physical+=d.stack.count;}
        ck(release?hand.count+physical==2:hand.count==1&&physical==0,"conserved two total leads with exactly one attached or returned");
        std::cout<<"PASS physical lead "<<(release?"release":"attachment")<<" saved owner and count\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Fauna lead interaction";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=12.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    // Keep the horse close without blocking the front interaction ray.
    for(int y=1;y<=2;++y){for(int z=9;z<=11;++z){c.set(9,y,z,B::Stone);c.set(11,y,z,B::Stone);}c.set(10,y,9,B::Stone);}
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    Pet_Save::Record h;h.kind=Aquatic::Kind::CrestedWhistler;h.position={10.5f,705.f,10.5f};h.health=5.f;h.state.tamed=true;h.state.sitting=true;h.custom_name="Lead bird";
    std::ofstream owned(root/"pets.txt");owned<<Pet_Save::magic<<'\n';Pet_Save::write(owned,h);ck(bool(owned),"cat record");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={Animal_Lead::item,2};
    std::ofstream inv(root/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"inventory");
    std::cout<<"PASS lead arena\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
