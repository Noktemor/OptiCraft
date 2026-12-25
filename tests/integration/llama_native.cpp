#include "mobs/Fauna_Spawn_Rules.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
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
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::vector<Wild_Mob_Save::Record> llamas(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);
    std::vector<Wild_Mob_Save::Record> r;store.each([&](const auto&a){if(a.group==Wild_Mob_Save::Group::Fauna&&a.kind==unsigned(K::Llama))r.push_back(a);});return r;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    static_assert(unsigned(K::Llama)==16&&unsigned(K::Count)==17);
    ck(Atlas_Registry::get_instance().get_atlas("blocks_main")->has_sprite("oc_llama_egg"),"compiled atlas contains actual llama icon");
    const auto& st=Aquatic::get(K::Llama);
    ck(st.habitat==Aquatic::Habitat::Land&&st.hp==20&&st.height>=2.17f&&Aquatic::supports_lead(K::Llama),"species traits");
    for(unsigned n=0;n<unsigned(Biome_Id::Count);++n){
        const auto b=Biome_Id(n);ck(Fauna::fauna_biome(K::Llama,b)==(b==Biome_Id::Mountains||b==Biome_Id::High_Mountains||b==Biome_Id::Plateau||b==Biome_Id::Savanna),"natural biome restriction");
    }
    ck(Mobs_Update::is_spawn_egg(Fauna_Egg_Items::llama)&&get_block_props(Fauna_Egg_Items::llama).name=="Llama Spawn Egg","actual registry egg");
    Mob model;ck(model.load(st.model)&&model.has_skeleton()&&model.has_animation("Walk")&&model.has_animation("Idle")&&model.has_animation("Run"),"original rig");
    glm::vec3 lo,hi;ck(model.get_local_bounds(lo,hi)&&lo.y>=-.001f&&hi.y<=st.height+.01f,"model fits physical height");
    std::cout<<"llama GLB bounds "<<lo.x<<","<<lo.y<<","<<lo.z<<" .. "<<hi.x<<","<<hi.y<<","<<hi.z<<"\n";
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(20,8,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;
    ck(m.spawn_from_egg(Fauna_Egg_Items::llama,{10.5f,7.f,10.5f},w),"egg spawn");
    ck(!m.spawn_from_egg(Fauna_Egg_Items::llama,{20.5f,7.f,20.5f},w),"blocked tall volume refuses egg");
    Mob_Player_View p;p.position={10.5f,7.f,13.f};p.survival=true;p.overworld=false;
    auto r=llamas(m);ck(r.size()==1&&r[0].hp==20,"one valid wild owner");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={Animal_Lead::item,1};
    bool hit=false;
    for(float h:{.7f,1.1f,1.6f}){const glm::vec3 eye{10.5f,7.f+h,13.f},dir{0,0,-1};
        if(m.aim(eye,dir,3.f)<0)continue;
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=Animal_Lead::item;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=p;in.blocked=[](auto){return false;};
        if(m.interact(in,drops).cancel_block_actions){hit=true;break;}
    }
    ck(hit&&inv.get_selected_stack().is_empty(),"wild llama lead attaches");
    ck(llamas(m)[0].leash.mode==Animal_Lead::Mode::Held&&llamas(m)[0].leash.paid,"paid lead persisted");
    p.position={14.5f,7.f,10.5f};for(int i=0;i<80;++i)m.update_tick(.05f,p,w,drops);
    r=llamas(m);ck(r.size()==1&&r[0].position.x>11.2f,"normal ground following");
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Mobs_Update reopen;reopen.load_wild(in);
    reopen.update_tick(.05f,p,w,drops);auto copy=llamas(reopen);ck(copy.size()==1&&copy[0].hp==20&&copy[0].leash.paid,"durable owner and paid lead");
    std::cout<<"PASS llama biome, original GLB, egg admission, paid lead, movement and persistence\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
