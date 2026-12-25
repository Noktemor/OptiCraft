#include "world/blocks/Coal_Block.h"
#include "world/crafting/Furnace.h"
#include "world/crafting/Clay_Items.h"
#include "physics/Fire_Simulation.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include "world/crafting/Recipe.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/blocks/Block_Interaction.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    const auto block=Coal_Block::block;
    const auto& cp=get_block_props(block);
    ck(cp.is_solid&&cp.harvest_tier==1&&cp.effective_tool==Tool_Type::Pickaxe,"coal block registry");
    ck(Fire_Simulation::flammable(block)&&!Fire_Simulation::flammable(B::Coal_Ore),"only coal block flammable");
    ck(Localization::get().set_language("ru")&&make_hud_slot({block,1}).name=="Угольный блок","localized block");
    auto recipe=[&](std::array<B,9> in,B expected,int count){
        std::array<Item_Stack,9> grid{};for(size_t i=0;i<9;++i)if(in[i]!=B::Air)grid[i]={in[i],1};
        const auto r=Recipe_Registry::get_instance().match(grid);
        return r&&r->output_type==expected&&r->output_count==count;
    };
    std::array<B,9> grid{};grid.fill(B::Coal);
    ck(recipe(grid,block,1),"compress coal");
    grid.fill(B::Charcoal);ck(!recipe(grid,block,1),"charcoal does not compress");
    ck(recipe({block},B::Coal,9),"unpack coal");
    ck(recipe({B::Coal,B::Stick},B::Torch,4)&&recipe({B::Charcoal,B::Stick},B::Torch,4),"both torch recipes");
    const auto& smelt=Smelting_Registry::get_instance();
    ck(smelt.get_fuel_time(block)==800&&smelt.get_fuel_time(B::Coal)==80,"fuel times");
    auto e=Block_Entity::make(Block_Entity_Type::Furnace);
    e.slots[1]={block,1};
    int total=0;
    for(int i=0;i<80;++i){
        e.slots[0]={Clay_Items::ball,1};
        const auto event=Furnace::tick(e,10.f,smelt);
        ck(event.completed&&event.ignited==(i==0)&&e.slots[2].type==Clay_Items::brick,"exact furnace output");
        total+=e.slots[2].count;e.slots[2]={};
    }
    e.slots[0]={Clay_Items::ball,1};
    ck(total==80&&e.slots[1].is_empty()&&!Furnace::tick(e,10.f,smelt).completed,"80 items from one coal block");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"coal block harvest",nullptr,nullptr);ck(win,"window");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    {
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;
    player.set_position({3.5f,240.f,3.5f});Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    const V p{8,240,8};auto tile=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(tile(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"set");};
    set(p-V(0,1,0),B::Stone);set(p+V(0,1,0),B::Air);
    auto break_at=[&]{
        set(p,block);Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        for(int i=0;i<500&&tile(p)!=B::Air;++i){
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed coal block");
    };
    *hand={B(92),1};break_at();
    ck(drops.get_items().size()==1&&drops.get_items().back().stack.type==block&&drops.get_items().back().stack.count==1&&hand->damage==1,"pickaxe drops coal block");
    *hand={};break_at();
    ck(drops.get_items().size()==1,"hand mining yields no block");
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS compression/unpacking, coal and charcoal torches, 80 actual smelts, pickaxe/hand mining\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
