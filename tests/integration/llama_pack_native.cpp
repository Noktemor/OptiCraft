#include "rendering/Horse_Barding_Visual.h"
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
    // First prove that a chest cannot be installed on a wild specimen.
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    const Mob_Blocked_Fn blocked=[](glm::vec3){return false;};
    auto click=[&](Mobs_Update& owner,bool sneak,Block_Types item,int count){
        p.position={10.5f,7.f,13.f};p.sneaking=sneak;const glm::vec3 dir{0,0,-1};glm::vec3 eye{};bool aimed=false;
        for(float h:{.7f,1.1f,1.6f}){eye=p.position+glm::vec3(0,h,0);if(owner.aim(eye,dir,3.f)>=0){aimed=true;break;}}
        ck(aimed,"aim llama");*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={item,count};
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=item;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=p;in.blocked=blocked;
        return owner.interact(in,drops);
    };
    ck(click(m,false,B::Chest,1).cancel_block_actions&&inv.get_selected_stack().count==1,"wild chest refused");
    Pet_Save::Record pet;pet.kind=K::Llama;pet.position={10.5f,7.f,10.5f};pet.health=20;pet.state.tamed=true;
    auto load=[&](Mobs_Update& owner,const Pet_Save::Record& r){std::ostringstream o;o<<Pet_Save::magic<<'\n';Pet_Save::write(o,r);ck(bool(o),"valid pet write");std::istringstream i(o.str());ck(owner.load_pets(i),"pet load");};
    Mobs_Update tame;load(tame,pet);
    ck(click(tame,false,B::Chest,1).cancel_block_actions&&inv.get_selected_stack().is_empty(),"one chest attached");
    ck(click(tame,false,B::Chest,1).cancel_block_actions&&inv.get_selected_stack().count==1,"second chest refused");
    auto panel=click(tame,true,B::Air,0).pack_cargo;
    ck(panel&&panel->type==Block_Entity_Type::Pack_Llama&&Llama_Tame::valid_capacity(panel->slots.size()),"live cargo panel");
    ck(tame.pack_cargo_reachable(panel,p.position,w)&&!tame.pack_cargo_reachable(panel,p.position+glm::vec3(100,0,0),w),"cargo reachability");
    panel->slots[0]={B::Wheat,17};panel->slots[1]={B::Stone,9};panel->slots[2]={B::Diamond_Helmet,1,7};panel->slots[2].custom_name="Road tool";
    std::ostringstream save;tame.save_pets(save);Mobs_Update reopened;std::istringstream own(save.str());ck(reopened.load_pets(own),"cargo reload");
    auto copy=click(reopened,true,B::Air,0).pack_cargo;ck(copy&&copy->slots.size()==panel->slots.size()&&copy->slots[0].count==17&&copy->slots[1].count==9&&copy->slots[2].damage==7&&copy->slots[2].custom_name=="Road tool","exact saved cargo");
    std::vector<Horse_Barding_Visual::Pose> poses;reopened.append_horse_barding(p.position,w,poses);
    ck(poses.size()==1&&poses[0].llama&&poses[0].panniers,"packed visual snapshot");
    std::vector<Chunk_Vertex> vertices;Horse_Barding_Visual::append(vertices,poses[0],1.f);ck(vertices.size()==108,"three pixel cuboids");
    pet.health=0;pet.cargo=copy->slots;Mobs_Update corpse;load(corpse,pet);
    Dropped_Item_Manager loot;corpse.update_tick(.05f,p,w,loot);
    unsigned chest=0,wheat=0,stone=0,tool=0;for(const auto& d:loot.get_items()){if(d.stack.type==B::Chest)chest+=d.stack.count;if(d.stack.type==B::Wheat)wheat+=d.stack.count;if(d.stack.type==B::Stone)stone+=d.stack.count;if(d.stack.type==B::Diamond_Helmet&&d.stack.damage==7&&d.stack.custom_name=="Road tool")tool+=d.stack.count;}
    ck(chest==1&&wheat==17&&stone==9&&tool==1,"one chest and exact items on death");
    corpse.update_tick(.05f,p,w,loot);unsigned total=0;for(const auto& d:loot.get_items())if(d.stack.type==B::Chest)total+=d.stack.count;ck(total==1,"no duplicate drop");
    auto bad=pet;bad.kind=K::Cat;std::ostringstream badrow;Pet_Save::write(badrow,bad);ck(!badrow,"other pets cannot carry llama pack");
    std::cout<<"PASS real llama chest, panel, "<<panel->slots.size()<<" slots, renderer snapshot, exact reload and single death batch\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
