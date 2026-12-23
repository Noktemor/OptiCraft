#include "glad/gl.h"
#include "core/game/Hud_Item_Slot.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "mobs/navigation/Navigation_System.h"
#include "mobs/village/Village_System.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Container_Session.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/survey/Survey_Map.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

using B=Block_Types;
using P=Village::Profession;
constexpr B desk=static_cast<B>(Village::survey_desk_id);
constexpr B emerald=static_cast<B>(535),pane=static_cast<B>(410);
constexpr glm::ivec3 bench{10,8,8};
constexpr glm::vec3 home{8.5f,8.f,8.5f};

void registry(){
    assert(Village::job_for_block(Block_ID(desk))==P::Surveyor);
    assert(Village::job_for_block(427)==P::Librarian&&Village::job_for_block(534)==P::Smith);
    for(auto language:{"en","ru"}){
        assert(Localization::get().set_language(language));
        assert(make_hud_slot({desk,1}).name==(std::string_view(language)=="ru"?"Стол картографа":"Survey Desk"));
    }
    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);Container_Session craft;craft.open(table);
    table.slots[0]=table.slots[1]={B::Paper,1};
    for(int k:{3,4,6,7})table.slots[k]={static_cast<B>(57),1};
    const auto result=craft.peek_crafting_output();
    assert(result.type==desk&&result.count==1);
    table.slots[0]={B::Stone,1};assert(craft.peek_crafting_output().type!=desk);
    table.slots[0]={B::Paper,1};
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    craft.quick_move(craft.get_output_slot_index(),inventory);
    assert(inventory.has_resource(desk));
    for(int k:{0,1,3,4,6,7})assert(table.slots[k].is_empty());
}
struct Resident_State {uint64_t id;glm::vec3 pos;int profession;};
Resident_State first(const Village_System& village){
    std::istringstream read(village.serialize());std::string header,kind;unsigned next;Resident_State s{};
    assert(read>>header>>next>>kind>>s.id>>s.pos.x>>s.pos.y>>s.pos.z>>s.profession);
    assert(header=="VILLAGE_1"&&kind=="R");
    return s;
}
bool talk(Village_System& v,glm::vec3 p){
    for(float h:{1.5f,1.1f,.7f}){
        const auto eye=p+glm::vec3{0,h,2.5f};
        if(v.aim(eye,{0,0,-1},4.f)<0)continue;
        std::string feedback;
        return v.interact(true,false,p,{},true,feedback);
    }
    return false;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    registry();
    assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* window=glfwCreateWindow(64,64,"Survey desk",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    {
        Mob model;assert(model.load("assets/mobs/villager_surveyor.glb"));
        glm::vec3 lo,hi;assert(model.get_local_bounds(lo,hi)&&hi.y>lo.y);

        const auto path=std::filesystem::path(argv[1]);std::filesystem::create_directories(path);
        const World_File file(path/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=6;assert(file.save(st));
        auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(25);
        while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
            w.update_player_position(home.x,home.y,home.z);std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        assert(w.is_chunk_loaded(0,0,0));
        for(int x=5;x<=13;++x)for(int z=5;z<=13;++z)assert(w.set_block_world(x,7,z,B::Stone));
        Inventory building;building.set_mode(Game_Mode::Survival);
        auto* hand=building.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        *hand={desk,2};
        Input_Manager input(window);Player player;player.set_position({8.5f,8.f,11.5f});
        Renderer renderer;Dropped_Item_Manager drops;Block_Interaction act;act.set_place_block(desk);
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);
        input.update();assert(input.latch_tick_input(true));input.begin_tick_input();
        act.update(.5f,{10.5f,11.f,8.5f},{0,-1,0},input,player,w,renderer,building,drops);
        assert(hand->count==1&&w.get_block_world(bench.x,bench.y,bench.z)==desk);

        Village_System v;Mob_Nav::System nav;
        v.deserialize("VILLAGE_1 2\nR 1 8.5 8 8.5 0 0 0 0 0 0 0 0 0 600 20 0\n");
        assert(first(v).profession==int(P::Unemployed));
        auto tick=[&](int n){for(int i=0;i<n;++i)v.tick(.1f,home,false,w,nav,{}, {},1.f,nullptr);};
        tick(13);
        const auto worker=first(v);
        assert(worker.profession==int(P::Surveyor)&&worker.id==1);
        assert(talk(v,worker.pos)&&v.trade_open());
        const auto* trader=v.trader();
        assert(trader&&trader->has_job&&(trader->job_site==Village::Cell{10,8,8}));

        Inventory bag;bag.set_mode(Game_Mode::Survival);
        std::string feedback;
        assert(bag.try_add_stack_exact({B::Paper,20})&&bag.try_add_stack_exact({pane,12})&&bag.try_add_stack_exact({emerald,3}));
        assert(v.trade(0,bag,feedback)&&!bag.has_resource(B::Paper));
        assert(v.trade(1,bag,feedback)&&!bag.has_resource(pane));
        assert(bag.has_resource(emerald,5)&&v.trade(2,bag,feedback));
        assert(!bag.has_resource(emerald)&&bag.has_resource(k_blank_survey_map));
        assert(!v.trade(2,bag,feedback)); // no payment from an empty wallet

        Inventory filled;filled.set_mode(Game_Mode::Survival);
        for(std::size_t i=0;i<filled.get_panel_slot_count();++i)*filled.get_panel_slot_mutable(i)={B::Stone,64};
        *filled.get_panel_slot_mutable(0)={emerald,6};
        assert(!v.trade(2,filled,feedback)&&filled.has_resource(emerald,6)&&!filled.has_resource(k_blank_survey_map));

        Village_System copy;copy.deserialize(v.serialize());
        assert(first(copy).profession==int(P::Surveyor)&&first(copy).id==1);
        assert(talk(copy,first(copy).pos)&&copy.trader()->has_job);
        assert(w.set_block_world(bench.x,bench.y,bench.z,B::Air));
        tick(195);
        assert(first(v).profession==int(P::Unemployed)&&!v.trade_open());
        assert(w.save_all());
    }
    glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"PASS desk craft and placement, model, job discovery and removal, three actual trades, full-payment rollback and resident save/reopen"<<std::endl;
}
