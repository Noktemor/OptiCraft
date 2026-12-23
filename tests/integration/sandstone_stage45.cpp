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
#include "world/blocks/Sandstone_Set.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using B=Block_Types;
using V=glm::ivec3;
constexpr auto blocks=Sandstone_Set::types;
constexpr V up{0,1,0};
constexpr V point(std::size_t index) {return {5+int(index%5)*4,97,8+int(index/5)*8};}
B type(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
uint8_t meta(Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
void set(Chunk_Manager& w,V p,B b){assert(w.set_block_world(p.x,p.y,p.z,b));}

void recipes_and_catalog() {
    constexpr std::array<std::array<int,6>,5> keys{{
        {{0,1,3,4,-1,-1}},{{0,1,3,4,-1,-1}},{{0,3,-1,-1,-1,-1}},
        {{0,1,2,-1,-1,-1}},{{0,3,4,6,7,8}}
    }};
    constexpr std::array counts{1,4,1,6,4};
    for(std::size_t k=0;k<10;++k) {
        const auto f=k/5*5,j=k%5;
        auto b=blocks[k];
        const auto& prop=get_block_props(b);
        assert(Block_Registry::get_instance().is_known(Block_ID(b))&&prop.effective_tool==Tool_Type::Pickaxe);
        assert(!Falling_Blocks::granular(b)&&prop.is_solid);
        const auto expected=j==3?Block_Shape::Slab:j==4?Block_Shape::Stairs:Block_Shape::None;
        assert(prop.shape==expected&&((j>=3)==Waterlogged::supports(expected)));
        assert(prop.textures.side.x!=prop.textures.side.z);
        for(auto locale:{"en","ru"}) {
            assert(Localization::get().set_language(locale));
            const auto slot=make_hud_slot({b,1});
            assert(slot.as_cube==(j<3)&&slot.as_slab==(j==3)&&slot.as_stairs==(j==4));
            if(std::string_view(locale)=="en") assert(slot.name==prop.name);
            else assert(slot.name.find("песчаник")!=std::string::npos||slot.name.find("Песчаник")!=std::string::npos);
        }
        const B resource=j==0?(f==0?B::Sand:B::Red_Sand):j==2?blocks[f+3]:blocks[f];
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
        Container_Session craft;craft.open(table);
        for(int slot:keys[j])if(slot>=0)table.slots[slot]={resource,1};
        const auto item=craft.peek_crafting_output();
        assert(item.type==b&&item.count==counts[j]);
        auto& first=table.slots[0];
        const auto other=(f+5)%10;
        first={j==0?(f==0?B::Red_Sand:B::Sand):j==2?blocks[other+3]:blocks[other],1};
        assert(craft.peek_crafting_output().is_empty());
        first={resource,1};
        Inventory bag;bag.set_mode(Game_Mode::Survival);
        craft.quick_move(craft.get_output_slot_index(),bag);
        for(int slot:keys[j])if(slot>=0)assert(table.slots[slot].is_empty());
        int in_bag=0;
        for(std::size_t s=0;s<bag.get_panel_slot_count();++s)
            if(const auto v=bag.get_panel_slot(s);v.type==b)in_bag+=v.count;
        assert(in_bag==counts[j]);
    }
    std::cout<<"PASS all ten outputs, exact crafting consumption, mixed-color rejection and both locales"<<std::endl;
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
    auto* window=glfwCreateWindow(64,64,"Sandstone placement",nullptr,nullptr);assert(window);
    std::array<uint8_t,10> persisted{};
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
        for(std::size_t i=0;i<10;++i) {
            const auto p=point(i);const auto b=blocks[i];
            const bool shaped=(i%5)>=3;
            if(!reopened) {
                const bool upper=shaped && (i==3||i==9);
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
                    for(const float y:{.25f,.75f})for(const float x:{.25f,.75f})for(const float z:{.25f,.75f}) {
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
                } else {
                    assert(!Liquid_Bucket::pour(B::Water_Bucket,b,0,false,get_block_props(b).shape));
                }
                persisted[i]=meta(w,p);
            }
            assert(type(w,p)==b&&meta(w,p)==persisted[i]);
            if(reopened) {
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
