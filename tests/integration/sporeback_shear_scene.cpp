#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using namespace std::chrono_literals;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(!verify)ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Mushroom cow shearing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=12.5f;
    World_File f(root/"world.json");if(!verify)ck(f.save(s),"settings");else ck(f.load(s),"load settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    const auto key=g->get_storage_key();
    if(!verify){
        Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
        for(int y=1;y<=2;++y){for(int z=9;z<=12;++z){c.set(8,y,z,B::Stone);c.set(12,y,z,B::Stone);}for(int x=8;x<=12;++x)c.set(x,y,8,B::Stone);}
        c.set(20,1,12,B::Nether_Brick_Fence);
        ck(f.save_chunk(0,22,0,key,c)&&f.flush_chunks(key),"platform");
    }
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(10.5f,705,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,22,0),"section resident");
    if(verify){
        auto* machine=w.get_block_entity(19,705,10);ck(machine&&machine->slots[0].type==B::Shears&&machine->slots[0].damage==1,"one dispenser wear");
        std::ifstream inv(root/"inventory.txt");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string((std::istreambuf_iterator<char>(inv)),{}));ck(bag.get_selected_stack().type==B::Shears&&bag.get_selected_stack().damage==1,"one hand wear");
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;ck(bool(wild),"wild checkpoint");store.load(wild);
        unsigned found=0;store.each([&](const auto& r){
            if(r.custom_name!="Hand mushroom"&&r.custom_name!="Machine mushroom")return;
            ++found;const bool hand=r.custom_name=="Hand mushroom";
            ck(r.group==W::Group::Passive&&r.kind==unsigned(Passive_Kind::Cow)&&r.hp==(hand?4.f:6.f)&&r.leash.paid&&
               r.leash.mode==(hand?Animal_Lead::Mode::Held:Animal_Lead::Mode::Fence),"converted persistent owner");
        });
        ck(found==2,"exact 2 identities");
        std::ifstream d(root/"dropped_items.txt");Dropped_Item_Manager drops;ck(bool(d)&&drops.load(d),"item checkpoint");
        unsigned mushrooms=0,leads=0;for(auto& item:drops.get_items()){if(item.stack.type==B::Mushroom)mushrooms+=item.stack.count;if(item.stack.type==Animal_Lead::item)leads+=item.stack.count;}
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto item=bag.get_panel_slot(i);if(item.type==B::Mushroom)mushrooms+=item.count;if(item.type==Animal_Lead::item)leads+=item.count;}
        ck(mushrooms==10&&leads==0,"ten mushrooms, two original leads retained");
        std::cout<<"PASS real hand/dispenser conversion, exact tool wear and ten mushrooms; both leads preserved\n";return 0;
    }
    ck(w.set_block_world(19,705,10,B::Copper_Dispenser,1),"machine");
    auto* machine=w.get_block_entity(19,705,10);ck(machine,"machine owner");machine->slots[0]={B::Shears,1};ck(w.save_all(),"machine save");
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::magic<<'\n';
    for(int i=0;i<2;++i){
        W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(Aquatic::Kind::Sporeback);r.hp=i?6.f:4.f;
        r.position=i?glm::vec3(20.6f,705,10.6f):glm::vec3(10.5f,705,10.5f);r.custom_name=i?"Machine mushroom":"Hand mushroom";
        r.leash={i?Animal_Lead::Mode::Fence:Animal_Lead::Mode::Held,true,i?glm::ivec3(20,705,12):glm::ivec3(0)};
        W::write(wild,r);
    }
    ck(bool(wild),"wild seed");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Shears,1};
    std::ofstream inv(root/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"inventory");std::cout<<"PASS two mushroom cows with distinct rope owners\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
