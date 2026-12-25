#include "world/crafting/Hay_Bale.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
namespace fs=std::filesystem;using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static Horse_Save::Record saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream out;mobs.save_pets(out);ck(bool(out),"save owned");
    std::istringstream input(out.str());std::optional<Horse_Save::Record> found;
    ck(Owned_Animal_Save::read_all(input,[](const auto&){},[&](const auto& r){if(r.custom_name==name)found=r;}),"read owned");
    ck(bool(found),"named equine");return *found;
}
static void click(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,Inventory& inv,const Horse_Save::Record& h){
    for(auto offset:{glm::vec3(0,0,2.2f),glm::vec3(2.2f,0,0),glm::vec3(0,0,-2.2f),glm::vec3(-2.2f,0,0)}){
        for(float height:{.82f,1.32f,.45f,.27f}){
            const auto eye=h.position+offset+glm::vec3(0,height,0),ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0)continue;
            const auto label=mobs.target_name_label();if(!label||label->text!=h.custom_name)continue;
            Mob_Interact_Input in;in.eye=eye;in.look_dir=ray;in.block_targets_entity=true;in.right_click=true;in.survival=true;
            in.inventory=&inv;in.player.alive=true;in.player.position=h.position+offset;in.world=&w;in.blocked=[](const glm::vec3&){return false;};
            in.held_stack=inv.get_selected_stack();in.held_block=in.held_stack.type;
            auto result=mobs.interact(in,drops);ck(result.cancel_block_actions,"feed owns RMB");return;
        }
    }
    throw std::runtime_error("could not aim at "+h.custom_name);
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,8,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,8,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    std::array<Horse_Save::Record,4> rows{};
    for(int i=0;i<4;++i){
        auto& h=rows[i];h.position={5.5f+8.f*(i%2),8.f,5.5f+8.f*(i/2)};h.hp=i==3?20.f:4.f;
        h.custom_name="Hay "+std::to_string(i);h.last=B::Golden_Carrot;
        if(i==1)h.donkey=true;if(i==2)h.mule=true;if(i==3)h.breeding.grow_left=360;
        if(i<2)h.breeding.cooldown_left=60;
    }
    std::ostringstream source;source<<Pet_Save::magic<<'\n';for(auto& r:rows)Horse_Save::write(source,r);
    ck(bool(source),"seed records");std::istringstream data(source.str());Mobs_Update mobs;ck(mobs.load_pets(data),"restore real equines");
    Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);Dropped_Item_Manager drops;
    for(int i=0;i<4;++i){
        *hand={Hay_Bale::block,3};const auto& h=rows[i];
        click(mobs,w,drops,inv,h);auto first=saved(mobs,h.custom_name);
        ck(hand->count==2&&first.hp==(i==3?20.f:14.f)&&first.breeding.grow_left==(i==3?180.f:0.f),"one item and actual first nutrition");
        click(mobs,w,drops,inv,h);auto second=saved(mobs,h.custom_name);
        ck(hand->count==1&&second.hp==20.f&&!second.breeding.is_baby(),"one item and capped benefit");
        click(mobs,w,drops,inv,h);auto third=saved(mobs,h.custom_name);
        ck(hand->count==1&&third.hp==20.f&&!third.breeding.in_love()&&third.breeding.cooldown_left==h.breeding.cooldown_left&&third.last==h.last,"full refused, lineage and cooldown unchanged");
    }
    std::cout<<"PASS actual RMB target and inventory: adult horse, donkey, mule restore 10 HP; foal grows 180 s; no breeding or useless consumption\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
