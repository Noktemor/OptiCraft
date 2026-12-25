#include "mobs/Llama_Caravan.h"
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
    // Pure chain ownership: no fake roots, no cycles or two heads for one follower.
    std::vector<glm::vec3> path;for(int i=0;i<16;++i)path.emplace_back(float(i*3),7,0);
    std::vector<size_t> parents;
    const auto visit=[&](glm::vec3,float,auto fn){for(size_t j=0;j<path.size();++j)if(fn(j))break;};
    Llama_Caravan::build(path,parents,[](size_t i){return i==0;},[](size_t){return true;},visit,[](auto,auto){return true;});
    ck(parents[0]==0&&parents[9]==8&&parents[10]==Llama_Caravan::absent,"bounded ten animal chain");
    Llama_Caravan::build(path,parents,[](size_t i){return i==0;},[](size_t){return true;},visit,[](auto a,auto b){return a.x<2&&b.x<2;});
    ck(parents[1]==Llama_Caravan::absent,"wall breaks admission");
    Llama_Caravan::build(path,parents,[](size_t){return false;},[](size_t){return true;},visit,[](auto,auto){return true;});
    for(auto n:parents)ck(n==Llama_Caravan::absent,"no free-standing phantom ownership");
    // Real fauna updates. The first animal is the only paid lead owner.
    ck(m.spawn_from_egg(Fauna_Egg_Items::llama,{7.5f,7.f,10.5f},w),"second llama");
    ck(m.spawn_from_egg(Fauna_Egg_Items::llama,{4.5f,7.f,10.5f},w),"third llama");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={Animal_Lead::item,1};
    bool hit=false;
    for(float h:{.7f,1.1f,1.6f}){const glm::vec3 eye{10.5f,7.f+h,13.f},dir{0,0,-1};
        if(m.aim(eye,dir,3.f)<0)continue;
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=Animal_Lead::item;in.held_stack=inv.get_selected_stack();in.inventory=&inv;in.world=&w;in.player=p;in.blocked=[](auto){return false;};
        if(m.interact(in,drops).cancel_block_actions){hit=true;break;}
    }
    ck(hit&&inv.get_selected_stack().is_empty(),"root pays one lead");
    p.position={18.5f,7.f,10.5f};
    auto previous=llamas(m);
    for(int i=0;i<90;++i){
        m.update_tick(.05f,p,w,drops);const auto next=llamas(m);ck(next.size()==3,"same live caravan");
        for(size_t j=0;j<3;++j)ck(glm::distance(next[j].position,previous[j].position)<.25f,"no teleport in caravan");
        previous=next;
    }
    r=llamas(m);ck(r.size()==3,"three active llamas");
    std::ranges::sort(r,[](const auto&a,const auto&b){return a.position.x>b.position.x;});
    std::cout<<"caravan x "<<r[0].position.x<<" "<<r[1].position.x<<" "<<r[2].position.x<<"\n";
    ck(r[0].leash.paid&&r[0].position.x>15&&r[1].position.x>11&&r[2].position.x>8,"followers travel behind real lead");
    ck(!r[1].leash&&!r[2].leash,"virtual followers never acquire a paid lead");
    // Save contains only the authoritative lead; virtual chain is rebuilt.
    std::ostringstream save;m.save_wild(save);Mobs_Update restored;std::istringstream in(save.str());restored.load_wild(in);
    p.overworld=true;restored.update_tick(.05f,p,w,drops);p.overworld=false;
    auto rows=llamas(restored);ck(rows.size()==3,"three durable animals");
    unsigned paid=0;for(auto& row:rows)paid+=row.leash.paid;ck(paid==1,"only one lead after reload");
    const auto root_pos=std::find_if(rows.begin(),rows.end(),[](const auto& x){return x.leash.paid;})->position;
    p.position=root_pos+glm::vec3(0,0,2.5f);bool released=false;
    for(float h:{.7f,1.1f,1.6f}){const glm::vec3 eye=p.position+glm::vec3(0,h,0),dir{0,0,-1};
        if(restored.aim(eye,dir,3.f)<0)continue;
        Mob_Interact_Input in;in.right_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.held_block=B::Air;in.inventory=&inv;in.world=&w;in.player=p;in.blocked=[](auto){return false;};
        if(restored.interact(in,drops).cancel_block_actions){released=true;break;}
    }
    ck(released,"physical root released");
    restored.update_tick(.05f,p,w,drops);
    unsigned returned=0;for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)returned+=d.stack.count;
    ck(returned==1,"exactly one returned lead");
    for(const auto& row:llamas(restored))ck(!row.leash,"all followers remain ordinary unleased animals");
    std::cout<<"PASS live three-animal caravan, no cloned leads, bounded chain and wall rejection\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
