#include "glad/gl.h"
#include "core/game/Hud_Item_Slot.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "physics/Falling_Blocks.h"
#include "physics/Liquid_Physics.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Container_Session.h"
#include "world/blocks/Stone_Masonry.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/generation/World_Generator.h"
#include "world/crafting/Furnace.h"
#include "world/storage/World_File.h"

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using B=Block_Types;
using V=glm::ivec3;
constexpr auto blocks=Stone_Masonry::types;
constexpr V up{0,1,0};
constexpr V point(std::size_t index) {return {5+int(index%5)*4,97,8+int(index/5)*8};}
B type(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
uint8_t meta(Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
void set(Chunk_Manager& w,V p,B b){assert(w.set_block_world(p.x,p.y,p.z,b));}

void recipes_and_catalog() {
    auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);
    using namespace Block_Entity_Slots;
    furnace.slots[furnace_input]={B::Cobblestone,1};
    furnace.slots[furnace_fuel]={B::Coal,1};
    const auto& smelt=Smelting_Registry::get_instance();
    assert(Furnace::tick(furnace,10.f,smelt).completed);
    assert(furnace.slots[furnace_output].type==B::Stone);
    furnace.slots[furnace_output]={};
    furnace.slots[furnace_input]={blocks[0],1};
    assert(Furnace::tick(furnace,10.f,smelt).completed);
    assert(furnace.slots[furnace_output].type==blocks[2]);
    Dropped_Item_Manager drops;std::function<void()> loot;
    assert(drops.prepare_player_drops({0,0,0},B::Moss,true,0,{},loot));
    loot();assert(drops.get_items().size()==1&&drops.get_items()[0].stack.type==B::Moss);

    constexpr std::array<std::array<int,6>,7> keys{{
        {{0,1,3,4,-1,-1}},{{0,1,-1,-1,-1,-1}},{{-1,-1,-1,-1,-1,-1}},{{0,3,-1,-1,-1,-1}},
        {{0,1,2,-1,-1,-1}},{{0,3,4,6,7,8}},{{0,1,2,3,4,5}}
    }};
    constexpr std::array counts{4,1,1,1,6,4,6};
    for(std::size_t i=0;i<blocks.size();++i) {
        const auto b=blocks[i];
        const auto& prop=get_block_props(b);
        assert(Block_Registry::get_instance().is_known(Block_ID(b))&&prop.effective_tool==Tool_Type::Pickaxe);
        assert(!Falling_Blocks::granular(b)&&prop.is_solid);
        const auto expected=i==4?Block_Shape::Slab:i==5?Block_Shape::Stairs:i==6?Block_Shape::Wall:Block_Shape::None;
        assert(prop.shape==expected&&((i>=4)==Waterlogged::supports(expected)));
        assert(prop.textures.side.x!=prop.textures.side.z);
        for(auto locale:{"en","ru"}) {
            assert(Localization::get().set_language(locale));
            const auto slot=make_hud_slot({b,1});
            assert(slot.as_cube==(i<4)&&slot.as_slab==(i==4)&&slot.as_stairs==(i==5));
            if(std::string_view(locale)=="en") assert(slot.name==prop.name);
            else assert(slot.name.find("кладк")!=std::string::npos);
        }
        if(i==2)continue;
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
        Container_Session craft;craft.open(table);
        const B source=i==0?B::Stone:i==3?blocks[4]:blocks[0];
        for(int slot:keys[i])if(slot>=0)table.slots[slot]={source,1};
        if(i==1)table.slots[1]={B::Moss,1};
        const auto item=craft.peek_crafting_output();
        assert(item.type==b&&item.count==counts[i]);
        table.slots[0]={B::Ice,1};
        assert(craft.peek_crafting_output().type!=b);
        table.slots[0]={source,1};
        Inventory bag;bag.set_mode(Game_Mode::Survival);
        craft.quick_move(craft.get_output_slot_index(),bag);
        for(int slot:keys[i])if(slot>=0)assert(table.slots[slot].is_empty());
        int in_bag=0;
        for(std::size_t s=0;s<bag.get_panel_slot_count();++s)
            if(const auto v=bag.get_panel_slot(s);v.type==b)in_bag+=v.count;
        assert(in_bag==counts[i]);
    }
    std::cout<<"PASS craft and furnace outputs, real moss drops, exact consumption and both locales"<<std::endl;
}

void exchange(Chunk_Manager& w,V p,B held,Inventory& bag) {
    const auto block=type(w,p);
    const auto shape=get_block_props(block).shape;
    auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    *hand={held,1};
    const auto plan=held==B::Iron_Bucket?Liquid_Bucket::collect(block,meta(w,p),shape):
        Liquid_Bucket::pour(held,block,meta(w,p),false,shape);
    assert(plan);
    auto edit=[&]()noexcept {try{return w.set_plant_block_world(p,plan->cell,plan->meta);}catch(...){return false;}};
    const auto apply=+[](void* ptr)noexcept {return (*static_cast<decltype(edit)*>(ptr))();};
    assert(bag.exchange_resources(held,1,plan->result,1,nullptr,nullptr,true,apply,&edit)==Inventory::Exchange_Result::Success);
    assert(hand->type==plan->result && type(w,p)==block);
}

int main(int argc,char** argv) {
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    recipes_and_catalog();
    const auto path=std::filesystem::path(argv[1]);std::filesystem::create_directories(path);
    const World_File file(path/"world.json");World_Settings st;st.generation_algorithm=6;assert(file.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* window=glfwCreateWindow(64,64,"Stone masonry placement",nullptr,nullptr);assert(window);
    std::array<uint8_t,blocks.size()> persisted{};
    for(bool reopened:{false,true}) {
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto c=w.get_chunk_coords_for_world(8,97,8);
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
        while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<until) {
            w.update_player_position(10.5f,97.f,10.5f);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        assert(w.is_chunk_loaded(c.x,c.y,c.z));
        Player player;player.set_position({3.5f,97.f,3.5f});
        Input_Manager input(window);Renderer renderer;Dropped_Item_Manager drops;Inventory bag;bag.set_mode(Game_Mode::Survival);
        auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        for(std::size_t i=0;i<blocks.size();++i) {
            const auto p=point(i);const auto b=blocks[i];
            const bool shaped=i>=4;
            if(!reopened) {
                const bool upper=i==4||i==5;
                const auto support=upper?up:-up;
                set(w,p+support,B::Stone);
                *hand={b,2};
                Block_Interaction interaction;interaction.set_place_block(b);
                input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
                input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);
                input.update();assert(input.latch_tick_input(true));input.begin_tick_input();
                const float dy=upper?-2.f:3.f;
                interaction.update(.5f,glm::vec3(p)+glm::vec3(.5f,dy,.5f),glm::vec3(upper?up:-up),input,player,w,renderer,bag,drops);
                assert(hand->count==1&&type(w,p)==b);
                assert(Half_Block::upper(meta(w,p))==upper);
                if(shaped) {
                    const auto dry=meta(w,p);
                    exchange(w,p,B::Water_Bucket,bag);
                    assert(meta(w,p)==Waterlogged::fill(dry));
                    Shape_Box boxes[16];
                    const int n=shape_boxes(get_block_props(b).shape,dry,boxes);
                    assert(n>=1);
                    int empty=0,solid=0;
                    for(const float y:{.25f,.75f})for(const float x:{.10f,.35f,.65f,.90f})for(const float z:{.10f,.35f,.65f,.90f}) {
                        const glm::vec3 q{x,y,z};
                        bool occupied=false;
                        for(int k=0;k<n;++k) occupied|=glm::all(glm::greaterThan(q,boxes[k].lo))&&glm::all(glm::lessThan(q,boxes[k].hi));
                        assert(Liquid_Physics::point_in_water(w,glm::vec3(p)+q)==!occupied);
                        (occupied?solid:empty)++;
                    }
                    assert(empty>0&&solid>0);
                    exchange(w,p,B::Iron_Bucket,bag);
                    assert(meta(w,p)==dry);
                    exchange(w,p,B::Water_Bucket,bag);
                    if (i==6) {
                        const auto sample=[&](glm::vec3 q){return Liquid_Physics::point_in_water(w,glm::vec3(p)+q);};
                        assert(sample({.9f,.45f,.5f}));
                        set(w,p+V{1,0,0},b);
                        assert(!sample({.9f,.45f,.5f})&&sample({.9f,.9f,.5f}));
                    }
                } else {
                    assert(!Liquid_Bucket::pour(B::Water_Bucket,b,0,false,get_block_props(b).shape));
                }
                persisted[i]=meta(w,p);
            }
            assert(type(w,p)==b&&meta(w,p)==persisted[i]);
            if(reopened) {
                if(i==6){
                    const auto sample=[&](glm::vec3 q){return Liquid_Physics::point_in_water(w,glm::vec3(p)+q);};
                    assert(type(w,p+V{1,0,0})==b&&!sample({.9f,.45f,.5f})&&sample({.9f,.9f,.5f}));
                }
                std::function<void()> loot;
                assert(drops.prepare_player_drops(p,b,true,persisted[i],{},loot));
                loot();
                assert(drops.get_items().back().stack.type==b&&drops.get_items().back().stack.count==1);
            }
        }
        if(!reopened)assert(w.save_all());
    }
    glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"PASS real placement, wet and dry subcell geometry, bucket exchange, drops and save/reopen"<<std::endl;
}
