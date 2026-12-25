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
    Mob_Player_View player;player.position={10.5f,8.f,13.f};player.alive=true;player.survival=true;player.spawn_radius=16;
    auto seed=[&](Mobs_Update& mobs,Dropped_Item_Manager& drops,bool baby){
        std::ostringstream o;o<<W::magic<<'\n';
        for(int i=0;i<(baby?1:2);++i){
            W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Sporeback);r.position={9.5f+3.f*i,8.f,9.5f};r.hp=10.f;
            r.custom_name=i?"Second fungus":"First fungus";r.pet.baby=baby?300u:0u;W::write(o,r);
        }
        std::istringstream in(o.str());mobs.load_wild(in);player.overworld=true;mobs.update_tick(.05f,player,w,drops);player.overworld=false;
    };
    auto total=[](Inventory& bag,B type){unsigned n=0;for(size_t i=0;i<bag.get_panel_slot_count();++i){const auto item=bag.get_panel_slot(i);if(item.type==type)n+=item.count;}return n;};
    {
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);Dropped_Item_Manager drops;seed(mobs,drops,false);
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        *hand={B::Iron_Bucket,2};click(mobs,w,drops,bag,wild_saved(mobs,"First fungus").position,"First fungus");
        ck(total(bag,B::Iron_Bucket)==1&&total(bag,B::Milk_Bucket)==1,"adult gives exactly one milk bucket");
        *hand={B::Wooden_Bowl,1};click(mobs,w,drops,bag,wild_saved(mobs,"First fungus").position,"First fungus");
        ck(total(bag,B::Wooden_Bowl)==0&&total(bag,B::Mushroom_Stew)==1,"old bowl interaction intact");
        for(size_t i=0;i<bag.get_panel_slot_count();++i)*bag.get_panel_slot_mutable(i)={B::Stone,64};
        *hand={B::Iron_Bucket,2};click(mobs,w,drops,bag,wild_saved(mobs,"First fungus").position,"First fungus");
        ck(hand->count==2&&total(bag,B::Milk_Bucket)==0,"full inventory does not consume bucket");
        for(size_t i=0;i<bag.get_panel_slot_count();++i)*bag.get_panel_slot_mutable(i)={};
        *hand={B::Wheat,4};
        for(auto name:{"First fungus","Second fungus"})click(mobs,w,drops,bag,wild_saved(mobs,name).position,name);
        ck(hand->count==2&&wild_saved(mobs,"First fungus").pet.love&&wild_saved(mobs,"Second fungus").pet.love,"both adults fed once");
        for(int i=0;i<15;++i)mobs.update_tick(.05f,player,w,drops);
        std::ostringstream snap;mobs.save_wild(snap);W::Store store;std::istringstream in(snap.str());store.load(in);
        unsigned babies=0,parents=0,experience=0;
        store.each([&](auto& r){if(r.group==W::Group::Fauna&&r.kind==unsigned(K::Sporeback)){if(r.pet.baby){++babies;ck(r.pet.baby<=Pets::grow_ticks,"baby age");}else if(r.custom_name=="First fungus"||r.custom_name=="Second fungus"){++parents;ck(r.pet.cooldown&&r.pet.love==0,"parents cooldown");}}});
        for(auto& item:drops.get_items())if(item.stack.type==B::Experience_Orb)experience+=item.experience;
        ck(babies==1&&parents==2&&experience>=1&&experience<=7,"one baby and exact experience admission");
        Mobs_Update restored;std::istringstream reload(snap.str());restored.load_wild(reload);
        std::ostringstream next;restored.save_wild(next);ck(next.str()==snap.str(),"exact persistent family rows");
        std::cout<<"PASS adult milk, mushroom stew, full inventory, feeding, birth, cooldown and XP\n";
    }
    {
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);Dropped_Item_Manager drops;seed(mobs,drops,true);
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        auto r=wild_saved(mobs,"First fungus");
        *hand={B::Iron_Bucket,2};click(mobs,w,drops,bag,r.position,"First fungus");
        ck(hand->count==2&&total(bag,B::Milk_Bucket)==0,"baby refuses milk");
        *hand={B::Wheat,2};click(mobs,w,drops,bag,r.position,"First fungus");
        auto after=wild_saved(mobs,"First fungus");
        ck(hand->count==1&&after.pet.baby<r.pet.baby&&after.pet.baby>0&&!after.pet.love,"baby growth only, no breeding");
        std::cout<<"PASS baby milk refusal and wheat growth\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
