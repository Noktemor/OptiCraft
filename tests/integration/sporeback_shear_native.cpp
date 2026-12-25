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
    for(int x=4;x<=22;++x)for(int z=4;z<=22;++z){set({x,7,z},B::Stone);set({x,8,z},B::Air);set({x,9,z},B::Air);}
    const glm::vec3 start{10.5f,8.f,10.5f};Mob_Player_View player;player.position={10.5f,8.f,13.f};player.alive=true;player.survival=true;player.spawn_radius=16;
    for(unsigned test=0;test<5;++test){
        const bool automatic=test==1,blocked=test==2,baby=test==3,broken=test==4;
        set({10,9,10},blocked?B::Stone:B::Air);
        W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Sporeback);r.position=start;r.hp=4;r.yaw=35;
        r.custom_name="Named mushroom cow";r.pet.cooldown=120;r.leash={Mode::Held,true,{}};
        if(baby)r.pet.baby=Pets::grow_ticks;
        Status_Effects effect;effect.apply(Status_Effect::Speed,30.f,0);r.effects=effect.serialize();
        std::ostringstream o;o<<W::magic<<'\n';W::write(o,r);std::istringstream in(o.str());ck(bool(o),"seed");
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);mobs.load_wild(in);Dropped_Item_Manager drops;
        player.overworld=true;mobs.update_tick(.05f,player,w,drops);player.overworld=false;
        auto found=wild_saved(mobs,r.custom_name);ck(found.group==W::Group::Fauna,"mushroom cow present");
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        *hand={B::Shears,1};const int limit=effective_max_durability(*hand);if(broken)hand->damage=limit-1;
        if(automatic){
            ck(mobs.shear_at_dispenser(glm::ivec3(glm::floor(found.position)),*hand,drops,&w)==Mobs_Update::Shear_Result::Applied,"dispenser conversion");
            ck(mobs.shear_at_dispenser(glm::ivec3(glm::floor(found.position)),*hand,drops,&w)==Mobs_Update::Shear_Result::No_Target&&hand->damage==1,"repeat cannot convert replacement");
        }else click(mobs,w,drops,inv,found.position,r.custom_name);
        const auto result=wild_saved(mobs,r.custom_name);
        const bool success=!blocked&&!baby;
        ck(result.group==(success?W::Group::Passive:W::Group::Fauna)&&result.kind==(success?unsigned(Passive_Kind::Cow):unsigned(K::Sporeback)),"exact species conversion");
        ck(result.hp==found.hp&&result.custom_name==found.custom_name&&result.leash.mode==Mode::Held&&result.leash.paid&&result.effects==found.effects,"health, name, effects and paid lead preserved");
        ck(broken?hand->is_empty():hand->damage==int(success),"one tool durability or refusal");
        if(success)ck(std::abs(result.breeding.cooldown_left-float(found.pet.cooldown)*.05f)<.001f,"breeding cooldown preserved");
        unsigned mushrooms=0,leads=0;
        for(auto& d:drops.get_items()){if(d.stack.type==B::Mushroom)mushrooms+=d.stack.count;if(d.stack.type==Animal_Lead::item)leads+=d.stack.count;}
        ck(mushrooms==(success?5u:0u)&&leads==0,"exact mushrooms, no second lead");
        std::ostringstream snapshot;mobs.save_wild(snapshot);W::Store store;std::istringstream saved(snapshot.str());store.load(saved);
        unsigned identities=0;store.each([&](auto& row){if(row.custom_name==r.custom_name)++identities;});ck(identities==1,"single persistent identity");
        std::cout<<"PASS conversion case "<<test<<" success "<<success<<" mushrooms "<<mushrooms<<"\n";
    }
    std::cout<<"PASS physical shears owner, dispenser, juvenile and low ceiling refusal, final durability, lead conservation\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
