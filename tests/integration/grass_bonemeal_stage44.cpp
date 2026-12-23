#include "glad/gl.h"
#include "entities/player/Player.h"
#include "entities/items/Dropped_Item.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Container_Session.h"
#include "world/crafting/Grass_Bonemeal.h"
#include "world/storage/World_File.h"
#include "world/logic/Logic_Manager.h"
#include "world/logic/Copper_Automation.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

using B=Block_Types;
using V=glm::ivec3;
constexpr V up{0,1,0};
constexpr V patch{10,96,10};
constexpr V wet=patch+V{1,1,0};
constexpr V occupied=patch+V{0,1,1};
constexpr V dirt=patch+V{-1,0,0};
constexpr V blocked{18,96,10};

B at(Chunk_Manager& w,V p) {return w.get_block_world(p.x,p.y,p.z);}
void put(Chunk_Manager& w,V p,B t) {assert(w.set_block_world(p.x,p.y,p.z,t));}

void verify_dispenser(Chunk_Manager& w) {
    constexpr V valid{24,96,13},covered{24,96,17},west{-1,0,0};
    Logic_Manager logic;
    for (const V p:{valid,covered}) {
        put(w,p,B::Grass);
        if (p==covered) put(w,p+up,B::Stone);
        const auto machine=p+west,power=p+west*2;
        assert(w.set_block_world(machine.x,machine.y,machine.z,B::Copper_Dispenser,1));
        auto* inventory=w.get_block_entity(machine.x,machine.y,machine.z);
        assert(inventory);inventory->slots[0]={B::Bone_Meal,2};
        put(w,power,B::Copper_Cell);
        logic.track(machine);logic.track(power);
    }
    auto access=make_chunk_world(w);
    unsigned grew=0,ignored=0;
    access.fire_actuator=[&](V p,B type,uint8_t meta)->Logic_Manager::Actuator_Result {
        assert(type==B::Copper_Dispenser);
        auto* inventory=w.get_block_entity(p.x,p.y,p.z);
        auto result=Grass_Bonemeal::dispense(w,p+Copper_Automation::direction(meta),inventory->slots[0]);
        grew+=result==Grass_Bonemeal::Result::Grew;
        ignored+=result==Grass_Bonemeal::Result::Blocked;
        return result!=Grass_Bonemeal::Result::Retry;
    };
    for(int j=0;j<12;++j)logic.step(access);
    assert(grew==1&&ignored==1);
    const auto count=[&](V p){p+=west;return w.get_block_entity(p.x,p.y,p.z)->slots[0].count;};
    assert(count(valid)==1&&count(covered)==2&&at(w,valid+up)!=B::Air&&at(w,covered+up)==B::Stone);
    std::cout<<"PASS real copper pulse using production dispensing helper; doses 2→1 and 2→2"<<std::endl;
}

int main(int argc,char** argv) {
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* window=glfwCreateWindow(64,64,"Grass growth",nullptr,nullptr);assert(window);
    for (auto biome:{Biome_Id::Meadow,Biome_Id::Swamp,Biome_Id::Plains, Biome_Id::Taiga}) {
        const auto path=std::filesystem::path(argv[1])/biome_name(biome);
        std::filesystem::create_directories(path);
        const World_File file(path/"world.json");
        World_Settings st;st.seed=31337;st.generation_algorithm=6;assert(file.save(st));
        auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
        gen->set_biome(biome);
        assert(gen->surface_biome_id(patch.x,patch.z)==biome);
        std::vector<std::pair<V,B>> results;
        for (bool reopened:{false,true}) {
            Chunk_Manager w(1,false);
            w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
            const auto k=w.get_chunk_coords_for_world(patch.x,patch.y,patch.z);
            const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
            do {
                w.update_player_position(10.5f,97.f,10.5f);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            } while (!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end);
            assert(w.is_chunk_loaded(k.x,k.y,k.z));
            if (!reopened) {
                for (int dx=-2;dx<=2;++dx) for (int dz=-2;dz<=2;++dz)
                    put(w,patch+V{dx,0,dz},B::Grass);
                put(w,wet,B::Water);put(w,occupied,B::Rose);put(w,dirt,B::Dirt);
                put(w,blocked,B::Grass);put(w,blocked+up,B::Stone);
                put(w,blocked+V{-1,0,0},B::Stone);
                const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
                while (!Farming_Rules::can_plant(w.get_packed_light_world(patch.x,patch.y+1,patch.z))
                    && std::chrono::steady_clock::now()<until) {
                    w.update_player_position(10.5f,97.f,10.5f);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                assert(Farming_Rules::can_plant(w.get_packed_light_world(patch.x,patch.y+1,patch.z)));
                Player player;player.set_position({6.5f,97.f,6.5f});Renderer renderer;
                Inventory bag;bag.set_mode(Game_Mode::Survival);
                Dropped_Item_Manager drops;Input_Manager input(window);
                auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
                *hand={B::Bone_Meal,3};
                auto click=[&](glm::vec3 eye,glm::vec3 direction) {
                    Block_Interaction act;act.set_place_block(bag.get_selected_block());
                    input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);
                    input.update();
                    input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);
                    input.update();
                    assert(input.latch_tick_input(true));input.begin_tick_input();
                    act.update(.5f,eye,direction,input,player,w,renderer,bag,drops);
                };
                click(glm::vec3(blocked)+glm::vec3(.5f,3,.5f),{0,-1,0});
                assert(hand->count==3&&at(w,blocked+up)==B::Stone);
                assert(Grass_Bonemeal::grow(w,blocked)==Grass_Bonemeal::Result::Blocked);
                assert(Grass_Bonemeal::grow(w,{1024,96,1024})==Grass_Bonemeal::Result::Retry);
                click(glm::vec3(patch)+glm::vec3(.5f,3,.5f),{0,-1,0});
                assert(hand->count==2);
                auto center=at(w,patch+up);
                bool right_palette=false;
                for (unsigned i=0;i<60;++i) right_palette|=(Grass_Bonemeal::plant(biome,true,i)==center);
                assert(right_palette);
                click(glm::vec3(patch)+glm::vec3(.5f,3,.5f),{0,-1,0});
                assert(hand->count==2 && Grass_Bonemeal::grow(w,patch)==Grass_Bonemeal::Result::Blocked);
                if (biome!=Biome_Id::Taiga) {
                    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
                    Container_Session craft;craft.open(table);table.slots[0]={center,1};
                    std::function<void()> loot;
                    assert(drops.prepare_player_drops(patch+up,center,true,0,{},loot));
                    loot();assert(drops.get_items().back().stack.type==center);
                    const auto dye=craft.peek_crafting_output();
                    assert(!dye.is_empty());
                    if (biome==Biome_Id::Swamp) assert(get_block_props(dye.type).name=="Light Blue Dye");
                }
                for (int dx=-2;dx<=2;++dx) for (int dz=-2;dz<=2;++dz) {
                    const auto p=patch+up+V{dx,0,dz};
                    const auto type=at(w,p);
                    if (p==wet||p==occupied||type==B::Air) continue;
                    assert(at(w,p-up)==B::Grass);
                    results.push_back({p,type});
                }
                assert(results.size()>=1&&results.size()<=5);
                if (biome==Biome_Id::Plains) verify_dispenser(w);
                assert(w.save_all());
            }
            for (auto [pos,type]:results) assert(at(w,pos)==type);
            assert(at(w,wet)==B::Water&&at(w,occupied)==B::Rose&&at(w,dirt+up)==B::Air);
        }
        std::cout<<"PASS "<<biome_name(biome)<<": palette, held cost, blocked and unloaded targets, existing dye/drop path, saved "<<results.size()<<" plants"<<std::endl;
    }
    glfwDestroyWindow(window);glfwTerminate();
}
