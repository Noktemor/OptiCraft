#include "world/blocks/Flower_Pot.h"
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
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"flower pot",nullptr,nullptr);ck(win,"window");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    for(bool reopen:{false,true}){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
        auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
        while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
        ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
        const V p{8,240,8};auto meta=[&]{return w.get_block_meta_world(p.x,p.y,p.z);};
        auto tile=[&]{return w.get_block_world(p.x,p.y,p.z);};
        if(reopen){ck(tile()==Flower_Pot::block&&Flower_Pot::decode(meta())==B::Cactus,"actual saved rare pot metadata");continue;}
        ck(w.set_block_world(8,239,8,B::Stone)&&w.set_block_world(8,240,8,Flower_Pot::block),"fixture pot");
        Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;
        player.set_position({3.5f,240.f,3.5f});Inventory inv;inv.set_mode(Game_Mode::Survival);
        auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        auto click=[&]{
            Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
            input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
            input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.5f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        };
        for(auto b:Flower_Pot::plants){
            *hand={b,1};click();ck(hand->is_empty()&&Flower_Pot::decode(meta())==b,"one plant committed");
            *hand={B::Dandelion,2};click();ck(hand->count==2&&Flower_Pot::decode(meta())==b,"filled pot refuses replacement");
            *hand={};click();ck(hand->type==b&&hand->count==1&&meta()==0,"exact recovered plant");
        }
        *hand={B::Brown_Mushroom,1};hand->custom_name="named";click();ck(meta()==0&&hand->count==1,"preserve named item");
        *hand={B::Cactus,1};click();ck(Flower_Pot::decode(meta())==B::Cactus&&hand->is_empty(),"cactus planted");
        ck(w.save_all(),"save filled pot");
    }
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS "<<Flower_Pot::plants.size()<<" actual insert/recover, filled refusal, named item, Rust reopen cactus.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
