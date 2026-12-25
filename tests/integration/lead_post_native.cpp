#include "mobs/Animal_Lead.h"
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
    using namespace Animal_Lead;namespace W=Wild_Mob_Save;
    const glm::ivec3 post{12,8,12},other{17,8,12};
    const auto set=[&](glm::ivec3 q,B t){if(w.get_block_world(q.x,q.y,q.z)!=t)ck(w.set_block_world(q.x,q.y,q.z,t),"fixture block");};
    for(int x=4;x<=22;++x)for(int z=4;z<=22;++z){set({x,7,z},B::Stone);set({x,8,z},B::Air);set({x,9,z},B::Air);}
    set(post,B::Nether_Brick_Fence);set(other,B::Nether_Brick_Fence);
    Mobs_Update mobs;mobs.set_hostiles_enabled(false);
    std::ostringstream own;own<<Pet_Save::magic<<'\n';
    for(unsigned i=0;i<4;++i){
        Horse_Save::Record h;h.position={9.5f+2.f*i,8.f,13.5f};h.hp=16.f;h.custom_name="Knot horse "+std::to_string(i);
        h.donkey=i==1;h.mule=i==2;h.leash={Mode::Fence,i!=2,i==3?other:post};Horse_Save::write(own,h);
    }
    ck(bool(own),"owned records");std::istringstream owned(own.str());ck(mobs.load_pets(owned),"owned equines");
    std::ostringstream wild;wild<<W::magic<<'\n';
    for(unsigned i=0;i<4;++i){
        W::Record r;r.group=i==0?W::Group::Pig:W::Group::Passive;r.kind=i==0?0:i-1;
        r.position={8.5f+2.f*i,8.f,10.5f};r.hp=4.f;r.custom_name="Knot wild "+std::to_string(i);
        r.leash={Mode::Fence,true,post};W::write(wild,r);
    }
    ck(bool(wild),"wild records");std::istringstream wi(wild.str());mobs.load_wild(wi);
    Mob_Player_View player;player.position={12.5f,8.f,12.5f};player.overworld=false;player.alive=true;player.survival=true;player.spawn_radius=16;
    Dropped_Item_Manager drops;mobs.update_tick(.05f,player,w,drops);
    std::vector<Visual> lines;mobs.append_leads(player.position,{0,0,-1},w,lines);ck(lines.size()==8,"all eight active lines");
    ck(mobs.release_lead_post(post,drops)==7,"seven exact anchors released");
    ck(mobs.release_lead_post(post,drops)==0,"repeated post release no-op");
    unsigned paid=0;for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)paid+=d.stack.count;
    ck(paid==6,"six physical paid leads and one free creative lead");
    lines.clear();mobs.append_leads(player.position,{0,0,-1},w,lines);ck(lines.size()==1,"other fence anchor untouched");
    ck(saved(mobs,"Knot horse 3").leash.anchor==other,"persisted other knot");
    ck(mobs.release_lead_post(other,drops)==1,"independent second knot");
    paid=0;for(const auto& d:drops.get_items())if(d.stack.type==Animal_Lead::item)paid+=d.stack.count;
    ck(paid==7&&mobs.release_lead_post(other,drops)==0,"one final paid rope, no duplication");
    std::cout<<"PASS seven anchored animals from one fence, six paid drops and one creative state, other fence untouched, no duplicates\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
