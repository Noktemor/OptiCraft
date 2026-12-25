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
    struct Case {B food;int kind;float hp,age,cooldown;float expected_hp,expected_age;bool love,consume;};
    constexpr Case cases[]={
        {B::Sugar,0,4,300,0,5,270,false,true},
        {B::Apple,1,4,300,0,7,240,false,true},
        {B::Wheat,2,4,300,0,6,280,false,true},
        {B::Golden_Carrot,0,4,300,0,8,240,false,true},
        {B::Golden_Apple,1,4,300,0,14,60,false,true},
        {B::Enchanted_Golden_Apple,2,4,300,0,14,60,false,true},
        {B::Apple,0,20,0,0,20,0,false,false},
        {B::Golden_Carrot,2,20,0,0,20,0,false,false},
        {B::Golden_Apple,0,20,0,0,20,0,true,true},
        {B::Golden_Apple,1,4,0,60,14,0,false,true},
        {B::Golden_Apple,0,4,60,0,14,0,false,true},
        {B::Wheat,0,20,0,0,20,0,true,true},
        {B::Raw_Horse_Meat,0,20,0,0,20,0,true,true},
        {B::Raw_Horse_Meat,1,4,0,0,4,0,false,false},
        {B::Sugar,0,20,0,60,20,0,false,false}
    };
    for(size_t i=0;i<std::size(cases);++i){
        const auto& c=cases[i];Horse_Save::Record h;h.position={9.5f,8.f,9.5f};h.hp=c.hp;
        h.custom_name="Nutrition target";h.last=B::Carrot;h.donkey=c.kind==1;h.mule=c.kind==2;
        h.breeding.grow_left=c.age;h.breeding.cooldown_left=c.cooldown;
        std::ostringstream source;source<<Pet_Save::magic<<'\n';Horse_Save::write(source,h);
        ck(bool(source),"seed record");std::istringstream data(source.str());Mobs_Update mobs;
        ck(mobs.load_pets(data),"real equine owner");
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        Dropped_Item_Manager drops;*hand={c.food,3};
        click(mobs,w,drops,inv,h);
        const auto result=saved(mobs,h.custom_name);
        ck(hand->count==(c.consume?2:3),"exact consumed item count");
        ck(result.hp==c.expected_hp&&result.breeding.grow_left==c.expected_age,"health and growth");
        ck(result.breeding.in_love()==c.love&&result.breeding.cooldown_left==c.cooldown,"love eligibility, cooldown");
        ck(result.last==(c.love?c.food:h.last),"breeding provenance unchanged unless love");
        ck(drops.get_items().empty(),"no spurious item drop");
        std::ostringstream checkpoint;mobs.save_pets(checkpoint);std::istringstream reopen(checkpoint.str());Mobs_Update next;
        ck(next.load_pets(reopen),"reload");
        const auto after=saved(next,h.custom_name);ck(after.hp==result.hp&&after.breeding.grow_left==result.breeding.grow_left&&after.last==result.last,"exact persisted HP, foal age, provenance");
        std::cout<<"PASS case "<<i<<" item "<<unsigned(c.food)<<" HP "<<result.hp<<" age "<<result.breeding.grow_left<<" love "<<c.love<<" consumed "<<c.consume<<"\n";
    }
    const auto horse=Equine::Parent{Equine::Kind::Horse,B::Golden_Apple,true,true,false};
    const auto donkey=Equine::Parent{Equine::Kind::Donkey,B::Golden_Carrot,true,true,false};
    ck(Equine::offspring(horse,donkey)==Equine::Kind::Mule,"mixed golden food hybrid");
    auto wild=donkey;wild.tamed=false;ck(!Equine::offspring(horse,wild),"wild hybrid refusal");
    auto wheat=horse;wheat.food=B::Wheat;ck(!Equine::offspring(wheat,donkey),"ordinary food cannot create hybrid");
    std::cout<<"PASS equine nutrition: all real RMB inventory, HP, age, eligible breeding and save round trips\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
