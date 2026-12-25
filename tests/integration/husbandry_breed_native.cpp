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
    ck(Llama_Tame::valid_strength(r[0].llama_strength),"wild birth strength present");
    const auto base=r[0].llama_strength;
    std::ostringstream saved;m.save_wild(saved);ck(saved.str().starts_with(Wild_Mob_Save::v16_magic),"new wild header");
    Mobs_Update restored;std::istringstream in(saved.str());restored.load_wild(in);
    p.overworld=true;restored.update_tick(.05f,p,w,drops);p.overworld=false;ck(llamas(restored)[0].llama_strength==base,"exact strength after reload");
    auto wr=r[0];std::ostringstream old;Wild_Mob_Save::write(old,wr,15);ck(!old,"old format refuses dropping strength");
    wr.llama_strength=6;ck(!Wild_Mob_Save::valid(wr),"invalid wild strength");
    std::mt19937 rng(31337);unsigned counts[6]{};
    for(int n=0;n<10000;++n){const auto strength=Llama_Tame::sample_strength(rng);ck(Llama_Tame::valid_strength(strength),"sample range");++counts[strength];}
    for(int n=1;n<=5;++n)ck(counts[n]>0,"all strengths generated");
    ck(counts[4]+counts[5]<counts[1],"high strengths rare");
    for(int n=0;n<10000;++n)ck(Llama_Tame::inherit_strength(1,2,rng)<=3,"child max parent plus one");
    Pet_Save::Record a,b;a.kind=b.kind=K::Llama;a.position={10.5f,7,10.5f};b.position={13.5f,7,10.5f};a.health=b.health=20;a.state.tamed=b.state.tamed=true;a.llama_strength=2;b.llama_strength=4;
    Mobs_Update parents;std::ostringstream owned;owned<<Pet_Save::magic<<'\n';Pet_Save::write(owned,a);Pet_Save::write(owned,b);std::istringstream own(owned.str());ck(parents.load_pets(own),"two parents loaded");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto click=[&](glm::vec3 pos,Block_Types item,int count,bool sneak=false){
        p.position=pos+glm::vec3(0,0,2.5f);p.sneaking=sneak;
        const glm::vec3 dir{0,0,-1};glm::vec3 eye{};bool aim=false;
        for(float h:{.7f,1.1f,1.6f}){eye=p.position+glm::vec3(0,h,0);if(parents.aim(eye,dir,3.f)>=0){aim=true;break;}}
        ck(aim,"aim parent");*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={item,count};
        Mob_Interact_Input input;input.right_click=true;input.block_targets_entity=true;input.survival=true;input.eye=eye;input.look_dir=dir;input.held_block=item;input.held_stack=inv.get_selected_stack();input.inventory=&inv;input.world=&w;input.player=p;input.blocked=[](auto){return false;};
        return parents.interact(input,drops);
    };
    for(const auto& parent:{a,b}){
        ck(click(parent.position,B::Chest,1).cancel_block_actions&&inv.get_selected_stack().is_empty(),"parent chest");
        const auto cargo=click(parent.position,B::Air,0,true).pack_cargo;
        ck(cargo&&cargo->slots.size()==3u*parent.llama_strength,"individual birth strength determines capacity");
        ck(click(parent.position,Hay_Bale::block,1).cancel_block_actions&&inv.get_selected_stack().is_empty(),"hay breeding");
    }
    p.position={12,7,14};p.sneaking=false;Husbandry::Mask events=0;unsigned event_count=0;for(int i=0;i<3;++i){auto tick=parents.update_tick(.05f,p,w,drops);events|=tick.bred_species;event_count+=bool(tick.bred_species);}
    ck(events==Husbandry::bit(Husbandry::Species::Llama)&&event_count==1,"actual one committed species event");
    const auto child=llamas(parents);ck(child.size()==1&&child[0].pet.baby&&child[0].llama_strength>=1&&child[0].llama_strength<=5,"one untamed inherited foal");
    std::ostringstream final;parents.save_pets(final);std::istringstream result(final.str());std::string magic,line;std::getline(result,magic);unsigned found=0;
    while(std::getline(result,line)){Pet_Save::Record q;std::istringstream row(line);ck(Pet_Save::read(row,q),"valid parent row");ck(q.llama_strength==2||q.llama_strength==4,"parents keep strength");ck(q.cargo.size()==3u*q.llama_strength,"pack size remains invariant");++found;}
    ck(found==2,"no extra tamed newborn");
    std::cout<<"PASS one real llama breeding milestone event; birth strengths "<<counts[1]<<","<<counts[2]<<","<<counts[3]<<","<<counts[4]<<","<<counts[5]<<"; exact wild save, inherited child "<<unsigned(child[0].llama_strength)<<", capacities 6/12 and exact parent persistence\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
