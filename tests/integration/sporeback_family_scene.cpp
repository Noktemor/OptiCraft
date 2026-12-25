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
        std::ifstream inv(root/"inventory.txt");Inventory bag;bag.set_mode(Game_Mode::Survival);
        bag.deserialize(std::string((std::istreambuf_iterator<char>(inv)),{}));unsigned buckets=0,milk=0;
        for(size_t i=0;i<bag.get_panel_slot_count();++i){auto item=bag.get_panel_slot(i);if(item.type==B::Iron_Bucket)buckets+=item.count;if(item.type==B::Milk_Bucket)milk+=item.count;}
        ck(buckets==1&&milk==1,"one actual milk bucket");
        std::ifstream wild(root/"wild_mobs.txt");W::Store store;store.load(wild);unsigned found=0;
        store.each([&](const auto& r){if(r.custom_name=="Hand mushroom"){++found;ck(r.group==W::Group::Fauna&&r.kind==unsigned(Aquatic::Kind::Sporeback)&&r.hp==4.f,"unchanged mushroom cow");}});
        ck(found==1,"one persistent fungus");
        std::cout<<"PASS milk bucket and original owner saved\n";return 0;
    }
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::magic<<'\n';
    for(int i=0;i<1;++i){
        W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(Aquatic::Kind::Sporeback);r.hp=i?6.f:4.f;
        r.position=i?glm::vec3(20.6f,705,10.6f):glm::vec3(10.5f,705,10.5f);r.custom_name=i?"Machine mushroom":"Hand mushroom";
        r.leash={i?Animal_Lead::Mode::Fence:Animal_Lead::Mode::Held,true,i?glm::ivec3(20,705,12):glm::ivec3(0)};
        W::write(wild,r);
    }
    ck(bool(wild),"wild seed");
    Inventory bag;bag.set_mode(Game_Mode::Survival);*bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Iron_Bucket,2};
    std::ofstream inv(root/"inventory.txt");inv<<bag.serialize();ck(bool(inv),"inventory");std::cout<<"PASS mushroom milk fixture\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
