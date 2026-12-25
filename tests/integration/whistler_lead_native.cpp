#include "mobs/Animal_Lead.h"
#include "mobs/Bird_Shoulder.h"
#include "mobs/Wild_Mob_Save.h"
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
namespace W=Wild_Mob_Save;using K=Aquatic::Kind;using namespace Animal_Lead;
static Pet_Save::Record pet_saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream o;mobs.save_pets(o);ck(bool(o),"save pets");
    std::optional<Pet_Save::Record> found;std::istringstream in(o.str());
    ck(Owned_Animal_Save::read_all(in,[&](auto& r){if(r.custom_name==name)found=r;},[](const auto&){}),"read pets");
    ck(bool(found),"named pet");return *found;
}
static W::Record wild_saved(Mobs_Update& mobs,std::string_view name){
    std::ostringstream o;mobs.save_wild(o);ck(bool(o),"save wild");
    W::Store store;std::istringstream in(o.str());store.load(in);std::optional<W::Record> found;
    store.each([&](const auto&r){if(r.custom_name==name)found=r;});ck(bool(found),"named wild");return *found;
}
static void click(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,Inventory& inv,glm::vec3 position,std::string_view name){
    for(auto offset:{glm::vec3(0,0,2.f),glm::vec3(2.f,0,0),glm::vec3(0,0,-2.f),glm::vec3(-2.f,0,0)})
        for(float height:{.4f,.65f,.2f,.8f}){
            const auto eye=position+offset+glm::vec3(0,height,0),ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0)continue;
            const auto label=mobs.target_name_label();if(!label||label->text!=name)continue;
            Mob_Interact_Input in;in.eye=eye;in.look_dir=ray;in.block_targets_entity=true;in.right_click=true;in.survival=true;
            in.inventory=&inv;in.player.alive=true;in.player.position=position+offset;in.world=&w;in.blocked=[](const glm::vec3&){return false;};
            in.held_stack=inv.get_selected_stack();in.held_block=in.held_stack.type;
            ck(mobs.interact(in,drops).cancel_block_actions,"lead input owns RMB");return;
        }
    throw std::runtime_error("could not aim at "+std::string(name));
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
    const auto set=[&](glm::ivec3 q,B t){if(w.get_block_world(q.x,q.y,q.z)!=t)ck(w.set_block_world(q.x,q.y,q.z,t),"fixture block");};
    for(int x=4;x<=22;++x)for(int z=4;z<=22;++z){set({x,7,z},B::Stone);for(int y=8;y<=13;++y)set({x,y,z},B::Air);}
    const glm::ivec3 post{14,11,8};set({14,8,8},B::Stone);set({14,9,8},B::Stone);set({14,10,8},B::Stone);set(post,B::Nether_Brick_Fence);
    const glm::vec3 start{8.5f,8.f,8.5f};Mob_Player_View player;player.position={8.5f,8.f,10.f};player.forward={0,0,-1};
    player.alive=true;player.survival=true;player.bird_shoulders_allowed=true;player.spawn_radius=16;player.overworld=false;
    auto count=[](Dropped_Item_Manager& drops){unsigned n=0;for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)n+=d.stack.count;return n;};
    auto own=[&](Mobs_Update& mobs,Pet_Save::Record r){std::ostringstream o;o<<Pet_Save::magic<<'\n';Pet_Save::write(o,r);ck(bool(o),"owned record");std::istringstream i(o.str());ck(mobs.load_pets(i),"pet load");};
    Pet_Save::Record r;r.kind=K::CrestedWhistler;r.position=start;r.health=5;r.state.tamed=true;r.state.sitting=true;r.custom_name="Leashed bird";
    Mobs_Update mobs;mobs.set_hostiles_enabled(false);own(mobs,r);
    Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={Animal_Lead::item,2};
    Dropped_Item_Manager drops;click(mobs,w,drops,inv,r.position,r.custom_name);
    auto h=pet_saved(mobs,r.custom_name);ck(h.leash.mode==Mode::Held&&h.leash.paid&&!h.state.sitting&&hand->count==1,"one lead and stand");
    // Even when shoulder permission is active, tether wins over perching.
    for(int n=0;n<10;++n)mobs.update_tick(.05f,player,w,drops);
    h=pet_saved(mobs,r.custom_name);
    for(unsigned slot=0;slot<2;++slot)ck(glm::distance(h.position,Bird_Shoulder::anchor(player.position,player.forward,player.body_height,slot))>.01f,"leashed bird never occupies shoulder");
    ck(mobs.use_lead_post(post),"elevated anchor");
    const auto before=h.position;
    for(int i=0;i<80;++i)mobs.update_tick(.05f,player,w,drops);
    h=pet_saved(mobs,r.custom_name);
    ck(h.position.x>before.x+.7f&&h.position.y>before.y+.4f&&h.leash.anchor==post,"actual 3D tether flight");
    auto portal=mobs.take_portal_companions(h.position);ck(portal.animals.empty(),"fence prevents portal carry");
    std::ostringstream snap;mobs.save_pets(snap);Mobs_Update restored;std::istringstream in(snap.str());ck(restored.load_pets(in),"restore tethered bird");
    ck(pet_saved(restored,r.custom_name).leash.anchor==post,"preserved elevated anchor");
    ck(restored.release_lead_post(post,drops)==1&&count(drops)==1,"one paid refund");
    ck(restored.release_lead_post(post,drops)==0&&count(drops)==1,"no duplicate");
    W::Record wild;wild.group=W::Group::Fauna;wild.kind=unsigned(K::CrestedWhistler);wild.hp=0;wild.position=start;wild.leash={Mode::Held,true,{}};
    ck(W::valid(wild),"dead wild bird escrow");
    std::ostringstream wi;wi<<W::magic<<'\n';W::write(wi,wild);std::istringstream wread(wi.str());
    Mobs_Update m;m.load_wild(wread);Dropped_Item_Manager wd;player.overworld=true;m.update_tick(.05f,player,w,wd);ck(count(wd)==1,"dead wild bird returns once");player.overworld=false;
    ck(Aquatic::supports_lead(K::CrestedWhistler)&&!Aquatic::supports_lead(K::Bat)&&!Aquatic::supports_lead(K::Fish),"only eligible bird");
    std::cout<<"PASS whistler held/fence flying vertically, shoulder exclusion, save and death escrow\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
