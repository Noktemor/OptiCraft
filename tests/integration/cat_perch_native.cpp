#include "mobs/Cat_Perch.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
static Pet_Save::Record saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream out;mobs.save_pets(out);std::istringstream in(out.str());std::optional<Pet_Save::Record> found;
    ck(Owned_Animal_Save::read_all(in,[&](auto& r){if(r.custom_name==name)found=r;},[](const auto&){}),"pets parsed");ck(bool(found),"named cat");return *found;
}
static void seed(Mobs_Update& m,glm::vec3 at,bool sit,std::string name){
    std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::Record r;r.kind=K::Cat;r.health=10;r.position=at;r.state.tamed=true;r.state.sitting=sit;r.custom_name=name;
    Pet_Save::write(out,r);std::istringstream in(out.str());ck(m.load_pets(in),"pet loaded");
}
static void click(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& drops,glm::vec3 pos,std::string_view name){
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    for(auto off:{glm::vec3(0,0,2),glm::vec3(2,0,0),glm::vec3(0,0,-2),glm::vec3(-2,0,0)})for(float h:{.3f,.5f,.7f}){
        const auto eye=pos+off+glm::vec3(0,h,0),ray=glm::normalize(-off);
        if(m.aim(eye,ray,3.f)<0)continue;
        const auto tag=m.target_name_label();if(!tag||tag->text!=name)continue;
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=ray;in.held_block=B::Air;in.inventory=&inv;in.world=&w;in.player.position=pos+off;in.player.alive=true;in.blocked=[](auto){return false;};
        ck(m.interact(in,drops).cancel_block_actions,"real RMB on cat");return;
    }throw std::runtime_error("cat aim");
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(10,7,10,B::Chest);c.set(16,7,16,B::Chest);c.set(16,8,16,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"section");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(10,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;Mob_Player_View p;p.position={10.5f,7,13.f};p.overworld=false;p.survival=true;
    const glm::ivec3 chest{10,7,10};seed(m,{8.5f,7.f,10.5f},false,"Perching cat");
    for(int i=0;i<100&&!m.cat_blocks_chest(chest);++i)m.update_tick(.05f,p,w,drops);
    auto r=saved(m,"Perching cat");std::cout<<"perched x="<<r.position.x<<" y="<<r.position.y<<" z="<<r.position.z<<"\n";
    ck(m.cat_blocks_chest(chest)&&!r.state.sitting&&r.position.y==8.f,"automatic perch blocks, explicit owner state unchanged");
    ck(!m.cat_blocks_chest({11,7,10}),"neighbor not blocked");
    click(m,w,drops,r.position,"Perching cat");
    ck(!m.cat_blocks_chest(chest)&&!saved(m,"Perching cat").state.sitting,"shoo cat, follow not toggle to sit");
    for(int i=0;i<40;++i)m.update_tick(.05f,p,w,drops);
    ck(!m.cat_blocks_chest(chest),"cooldown prevents instant re-perch");
    Mobs_Update manual;seed(manual,Cat_Perch::feet(chest),true,"Sitting cat");
    ck(manual.cat_blocks_chest(chest),"explicit sitting on chest blocks");
    click(manual,w,drops,Cat_Perch::feet(chest),"Sitting cat");
    ck(!manual.cat_blocks_chest(chest),"manual stand unblocks");
    Mobs_Update tight;seed(tight,{14.5f,7,16.5f},false,"Low ceiling cat");p.position={15.5f,7,18.5f};
    for(int i=0;i<100;++i)tight.update_tick(.05f,p,w,drops);
    ck(!tight.cat_blocks_chest({16,7,16}),"blocked headroom cannot perch");
    std::cout<<"PASS owner chase and safe climb, auto/manual sitting, shoo/cooldown, ceiling guard\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
