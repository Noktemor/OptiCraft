#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/World_Container_Binding.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using V=glm::ivec3;using E=Block_Entity_Type;
static constexpr V top{8,32,11}, lower{8,31,11}, wet{8,30,11}, solid{8,29,11};
static constexpr V other{10,32,11};
static void ck(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
static auto* owner(Chunk_Manager& w,V p){return w.get_block_entity(p.x,p.y,p.z);}
static auto block(const Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
static auto meta(const Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
static void place(Chunk_Manager& w,V p,B t,uint8_t m=0){
    if(block(w,p)==t&&meta(w,p)==m)return;
    ck(w.set_block_world(p.x,p.y,p.z,t,m),"place real block");
}
static bool same(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::absolute(argv[1]);ck(std::filesystem::create_directories(path),"new fixture");
    World_Settings s;s.name="Gravity transaction";s.seed=4419;s.dimension="superflat";s.generation_algorithm=9;s.hydrology_revision=2;
    World_File file(path/"world.json");ck(file.save(s),"settings");
    const auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");ck(atlas,"atlas");
    const auto setup=[&](Chunk_Manager& w){
        w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_texture_atlas(*atlas);w.set_vertical_radius(2);
        for(unsigned i=0;i<3000;++i){
            w.update_player_position(8.5f,31.5f,11.5f);
            const auto a=w.get_chunk_coords_for_world(top.x,top.y,top.z),b=w.get_chunk_coords_for_world(lower.x,lower.y,lower.z);
            if(w.is_chunk_loaded(a.x,a.y,a.z)&&w.is_chunk_loaded(b.x,b.y,b.z))return;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        throw std::runtime_error("not resident");
    };
    Item_Stack named{static_cast<B>(92),1,21};named.enchant_efficiency=2;named.custom_name="Gravity QA";
    const Item_Stack iron{B::Iron_Ingot,7};
    {
        Chunk_Manager w(1,false);setup(w);
        place(w,top,B::Chipped_Anvil,3);place(w,lower,B::Air);place(w,wet,B::Water,2);place(w,solid,B::Stone);
        place(w,other,B::Damaged_Anvil,1);auto* untouched=owner(w,other);ck(untouched,"other owner");untouched->slots[1]={B::Iron_Ingot,2};
        auto* e=owner(w,top);ck(e&&e->slots.size()==2,"owner");e->slots[0]=named;e->slots[1]=iron;
        World_Container_Binding binding;binding.bind(World_Container_Binding::resolve(w,top,*e));
        unsigned updates=0;
        w.set_block_change_listener([&](V p,auto){
            if(p==top||p==lower||p==wet)++updates;
        });
        ck(!w.move_gravity_anvil_world(top,lower,B::Anvil,3,B::Air,0)&&
           !w.move_gravity_anvil_world(top,lower,B::Chipped_Anvil,2,B::Air,0)&&
           !w.move_gravity_anvil_world(top,V{8,30,11},B::Chipped_Anvil,3,B::Water,2)&&
           !w.move_gravity_anvil_world(other,other-V{0,1,0},B::Damaged_Anvil,1,B::Stone,0)&&updates==0,
           "stale material, facing, wrong step and stale destination rejected");
        ck(w.move_gravity_anvil_world(top,lower,B::Chipped_Anvil,3,B::Air,0),"cross-section falling step");
        auto* moved=owner(w,lower);ck(block(w,top)==B::Air&&!owner(w,top)&&block(w,lower)==B::Chipped_Anvil&&meta(w,lower)==3&&moved&&
            same(moved->slots[0],named)&&same(moved->slots[1],iron)&&updates==2,"atomic move, same inputs and facing, two notifications");
        ck(!binding.valid_for(w,glm::vec3(top)+.5f,e),"old interface binding rejected");
        ck(w.move_gravity_anvil_world(lower,wet,B::Chipped_Anvil,3,B::Water,2),"water displacement");
        ck(block(w,lower)==B::Water&&meta(w,lower)==2&&!owner(w,lower)&&block(w,wet)==B::Chipped_Anvil&&meta(w,wet)==3,"water metadata displaced exactly");
        moved=owner(w,wet);ck(moved&&same(moved->slots[0],named)&&same(moved->slots[1],iron)&&updates==4,"contents transferred once");
        ck(!w.move_gravity_anvil_world(wet,solid,B::Chipped_Anvil,3,B::Stone,0)&&block(w,solid)==B::Stone&&updates==4,"supported anvil unchanged");
        ck(owner(w,other)==untouched&&same(untouched->slots[1],{B::Iron_Ingot,2}),"other owner unchanged");
        ck(w.save_all(),"save anvil");
    }
    {
        Chunk_Manager w(1,false);setup(w);
        auto* e=owner(w,wet);
        ck(block(w,top)==B::Air&&!owner(w,top)&&block(w,lower)==B::Water&&!owner(w,lower)&&
            block(w,wet)==B::Chipped_Anvil&&meta(w,wet)==3&&e&&same(e->slots[0],named)&&same(e->slots[1],iron),
           "reopen durable same payload and one owner");
        ck(owner(w,other)&&same(owner(w,other)->slots[1],{B::Iron_Ingot,2}),"adjacent owner persisted");
    }
    std::cout<<"PASS actual cross-section anvil move, exact metadata, two inputs, water displacement, stale rejection, UI binding and reopen.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
