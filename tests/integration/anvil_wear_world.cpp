// Production-linked anvil wear world transaction. Use a fresh disposable directory.
// From the project root after building with CMake/Ninja and exported commands:
//   python3 tools/link_mesh_fixture.py BUILD /tmp/anvil_wear_world tests/integration/anvil_wear_world.cpp
//   (cd BUILD && /tmp/anvil_wear_world /tmp/NEW_anvil_wear_fixture)
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/enchanting/Anvil_Wear.h"
#include "world/blocks/Container_Session.h"
#include "world/blocks/World_Container_Binding.h"
#include "world/chunks/Chunk_Manager.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <new>
#include <random>
#include <stdexcept>
#include <thread>

namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
using E=Block_Entity_Type;
using V=glm::ivec3;
static constexpr V cell{8,32,11}, nearby{11,32,11};
static constexpr V absent{8192,32,11};
static constexpr B chipped=B::Chipped_Anvil, damaged=B::Damaged_Anvil, pick=static_cast<B>(92);
static constexpr uint8_t orientation=3;
static const glm::vec3 center=glm::vec3(cell)+.5f;

static void ck(bool p,const char* why){if(!p)throw std::runtime_error(why);}
static auto* owner(Chunk_Manager& w,V p){return w.get_block_entity(p.x,p.y,p.z);}
static B block(const Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
static uint8_t meta(const Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
static bool stack_matches(const Item_Stack& a,const Item_Stack& b){
    return a.count==b.count&&Item_Stack_Transfer::same(a,b);
}
static void resident(Chunk_Manager& w){
    const auto c=w.get_chunk_coords_for_world(cell.x,cell.y,cell.z);
    for(int i=0;i<3000;++i){
        w.update_player_position(center.x,center.y,center.z);
        if(w.is_chunk_loaded(c.x,c.y,c.z))return;
        std::this_thread::sleep_for(5ms);
    }
    throw std::runtime_error("chunk did not become resident");
}
static void place(Chunk_Manager& w,V p,B t,uint8_t m=0){
    ck(w.set_block_world(p.x,p.y,p.z,t,m),"place real world block");
}
int main(int argc,char** argv)try{
    ck(argc==2,"expected one NEW disposable path");
    auto& atlas_registry=Atlas_Registry::get_instance();
    ck(atlas_registry.load_all("assets/atlases",false)>0,"real asset manifests");
    const auto* atlas=atlas_registry.get_atlas("blocks_main");
    ck(atlas,"block atlas");
    const auto& registry=Block_Registry::get_instance();
    std::mt19937 rng(8871);
    for(const B type:{B::Anvil,chipped,damaged}){
        ck(registry.is_known(static_cast<Block_ID>(type))&&block_entity_type_for(type)==E::Anvil,
           "all stable block IDs are real anvil stations");
        const auto drop=roll_block_drop(type,rng);
        ck(drop.type==type&&drop.count==1,"normal mining returns only the matching wear stage block");
    }

    const auto assets=fs::absolute("assets"), path=fs::absolute(argv[1]);
    ck(fs::create_directories(path),"refuse an existing storage path");
    std::error_code symlink_error;
    fs::create_directory_symlink(assets,path/"assets",symlink_error);
    if(symlink_error)fs::copy(assets,path/"assets",fs::copy_options::recursive);
    fs::current_path(path);
    World_File storage(path/"world.json");
    World_Settings settings;
    settings.seed=45693;settings.dimension="superflat";settings.generation_algorithm=9;
    ck(storage.save(settings),"write fixture world");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);
    auto setup=[&](Chunk_Manager& world){
        world.set_world_generator(gen);
        world.set_world_storage(storage,gen->get_storage_key());
        world.set_texture_atlas(*atlas);world.set_vertical_radius(2);
        resident(world);
    };
    Item_Stack pickaxe{pick,1,25};pickaxe.custom_name="Wear QA";pickaxe.enchant_efficiency=2;
    Item_Stack iron{B::Iron_Ingot,4};
    const Item_Stack surplus{B::Iron_Ingot,3};
    Inventory bag;bag.set_mode(Game_Mode::Survival);bag.add_xp(Inventory::xp_required_for_level(20));
    Item_Stack completed;
    unsigned notices=0;
    auto listen=[&](V p,std::optional<std::pair<Block_Types,uint8_t>>){
        if(p==cell)++notices; // A journal notification intentionally omits prior block payload.
    };
    {
        Chunk_Manager world(1,false);setup(world);
        place(world,cell,B::Anvil,orientation);
        place(world,nearby,B::Anvil);
        auto* live=owner(world,cell);auto* other=owner(world,nearby);
        ck(live&&other&&live!=other&&live->slots.size()==2,"station owns two different slots");
        world.set_block_change_listener(listen);
        ck(!world.advance_anvil_wear_world(absent,live,B::Anvil)&&
           !world.advance_anvil_wear_world(cell,other,B::Anvil)&&
           !world.advance_anvil_wear_world(cell,nullptr,B::Anvil)&&
           !world.advance_anvil_wear_world(cell,live,chipped)&&
           !world.advance_anvil_wear_world(cell,live,B::Stone)&&notices==0&&block(world,cell)==B::Anvil,
           "wrong owner/null/unloaded/stale material do not mutate or notify");
        live->slots[0]=pickaxe;live->slots[1]=iron;other->slots[1]=Item_Stack{B::Iron_Ingot,2};
        Container_Session session;
        session.open(*live);
        World_Container_Binding binding;
        binding.bind(World_Container_Binding::resolve(world,cell,*live));
        ck(binding.valid_for(world,center,live),"ordinary station binding");
        const auto before=session.remember_anvil_display();
        completed=session.anvil_offer().result;
        ck(!completed.is_empty()&&completed.damage==0&&completed.anvil_work==1&&
           session.take_displayed_anvil_output(bag,true,before)&&bag.xp_level()==19&&
           stack_matches(bag.get_hotbar_slot(0),completed)&&stack_matches(live->slots[1],surplus),
           "actual single successful repair commits output, iron and XP once");
        unsigned early_reservations=0;
        const auto reject_early=[&](std::span<const Item_Stack>,std::function<void()>&){
            ++early_reservations;return false;
        };
        ck(world.advance_anvil_wear_world(cell,live,B::Anvil,reject_early)&&block(world,cell)==chipped&&
           owner(world,cell)==live&&meta(world,cell)==orientation&&binding.valid_for(world,center,live),
           "stage 1 keeps same entity/slot ownership, binding and orientation");
        ck(stack_matches(live->slots[1],surplus)&&live->slots[0].is_empty()&&
           notices==1&&early_reservations==0&&
           !session.take_displayed_anvil_output(bag,true,before)&&bag.xp_level()==19&&
           stack_matches(other->slots[1],Item_Stack{B::Iron_Ingot,2}),"no stale output, no lost spill and exactly one edit notice");
        const V destination=cell+V{1,0,0};
        ck(block(world,destination)==B::Air,"loaded empty piston destination");
        ck(!world.set_piston_blocks_world({{cell,B::Air},{destination,chipped}},{0,orientation})&&
           block(world,cell)==chipped&&owner(world,cell)==live&&block(world,destination)==B::Air&&
           !owner(world,destination)&&meta(world,cell)==orientation,
           "authoritative piston write refuses chipped anvil without moving its owner");
        const V control{13,32,11}, control_to{14,32,11};
        place(world,control,B::Stone);
        ck(world.set_piston_blocks_world({{control,B::Air},{control_to,B::Stone}},{0,0})&&
           block(world,control)==B::Air&&block(world,control_to)==B::Stone,
           "ordinary non-entity block remains movable in the same resident chunk");
        ck(!world.advance_anvil_wear_world(cell,live,B::Anvil)&&notices==1,
           "same observation cannot transition twice");
        ck(world.advance_anvil_wear_world(cell,live,chipped,reject_early)&&block(world,cell)==damaged&&
           owner(world,cell)==live&&stack_matches(live->slots[1],surplus)&&meta(world,cell)==orientation&&
           notices==2&&early_reservations==0,
           "stage 2 retains identity, inventory and orientation");
        ck(!world.set_piston_blocks_world({{cell,B::Air},{destination,damaged}},{0,orientation})&&
           block(world,cell)==damaged&&owner(world,cell)==live&&block(world,destination)==B::Air&&
           !owner(world,destination)&&stack_matches(live->slots[1],surplus),
           "authoritative piston write refuses damaged anvil without moving its owner");
        ck(session.close(bag)&&world.save_all(),"persist physical stage and surplus");
        std::cout<<"PASS first two physical transitions, entity/binding identity, single-use XP and output, piston rejection, 2 notices\n";
    }
    {
        Chunk_Manager world(1,false);setup(world);
        auto* live=owner(world,cell);
        ck(live&&live->type==E::Anvil&&block(world,cell)==damaged&&meta(world,cell)==orientation&&
           live->slots[0].is_empty()&&stack_matches(live->slots[1],surplus)&&owner(world,nearby),
           "reopened worn station is usable and preserved original leftover material");
        world.set_block_change_listener(listen);
        Dropped_Item_Manager drops;
        unsigned reservations=0,published=0;
        auto deny=[&](std::span<const Item_Stack> contents,std::function<void()>&){
            ++reservations;ck(contents.size()==2&&stack_matches(contents[1],surplus),"reserve receives actual remaining input");
            return false;
        };
        auto missing_publisher=[&](std::span<const Item_Stack>,std::function<void()>&){
            ++reservations;return true;
        };
        auto throwing_allocation=[&](std::span<const Item_Stack>,std::function<void()>&)->bool{
            ++reservations;throw std::bad_alloc();
        };
        ck(!world.advance_anvil_wear_world(cell,live,damaged)&&
           !world.advance_anvil_wear_world(cell,live,damaged,deny)&&
           !world.advance_anvil_wear_world(cell,live,damaged,missing_publisher)&&
           !world.advance_anvil_wear_world(cell,live,damaged,throwing_allocation)&&
           notices==2&&reservations==3&&block(world,cell)==damaged&&meta(world,cell)==orientation&&
           owner(world,cell)==live&&stack_matches(live->slots[1],surplus)&&drops.get_items().empty(),
           "filled final stage refuses failed or unprovided reservations before changing world");
        bool reserved_before_grid=false,published_after_grid=false;
        auto reserve=[&](std::span<const Item_Stack> contents,std::function<void()>& publish){
            ++reservations;
            reserved_before_grid=block(world,cell)==damaged&&owner(world,cell)==live&&notices==2;
            std::function<void()> actual;
            if(!drops.prepare_stack_batch(contents,center,{0,0,0},.25f,actual))return false;
            publish=[&,real=std::move(actual)]{
                ++published;
                published_after_grid=block(world,cell)==B::Air&&!owner(world,cell)&&drops.get_items().empty();
                real();
            };
            return drops.get_items().empty();
        };
        ck(world.advance_anvil_wear_world(cell,live,damaged,reserve)&&block(world,cell)==B::Air&&meta(world,cell)==0&&
           owner(world,cell)==nullptr&&notices==3&&reservations==4&&published==1&&reserved_before_grid&&published_after_grid,
           "last stage atomically removes physical block, then publishes staged items only once");
        ck(drops.get_items().size()==1&&stack_matches(drops.get_items()[0].stack,surplus)&&
           stack_matches(bag.get_hotbar_slot(0),completed)&&bag.xp_level()==19,
           "one exact surplus drop, no shell, no duplicate output or extra charge");
        ck(!world.advance_anvil_wear_world(cell,nullptr,damaged)&&notices==3&&world.save_all(),
           "third stage is irreversible and saved");
        std::cout<<"PASS saved worn ID and iron, staged real surplus drops, no shell on break, 3 notices\n";
    }
    {
        Chunk_Manager world(1,false);setup(world);
        ck(block(world,cell)==B::Air&&!owner(world,cell)&&block(world,nearby)==B::Anvil&&
           owner(world,nearby)&&stack_matches(owner(world,nearby)->slots[1],Item_Stack{B::Iron_Ingot,2}),
           "reopen cannot regrow a destroyed station; adjacent owner unaffected");
        const V empty{15,32,11};
        place(world,empty,damaged,1);
        ck(owner(world,empty)&&world.advance_anvil_wear_world(empty,owner(world,empty),damaged)&&
           !owner(world,empty)&&block(world,empty)==B::Air,
           "empty final-stage anvil does not require a spill reservation");
        std::cout<<"PASS second reopen; destroy persists independently of adjacent station; empty break needs no spill\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
