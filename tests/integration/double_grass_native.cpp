#include "world/crafting/Double_Flower.h"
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
    auto* win=glfwCreateWindow(64,64,"double flowers",nullptr,nullptr);ck(win,"window");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    {
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while((!w.is_chunk_loaded(c.x,c.y,c.z)||!w.is_chunk_loaded(c.x,c.y+1,c.z))&&std::chrono::steady_clock::now()<end){
        w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);
    }
    ck(w.is_chunk_loaded(c.x,c.y,c.z)&&w.is_chunk_loaded(c.x,c.y+1,c.z),"resident world with seam");
    Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;
    player.set_position({3.5f,240.f,3.5f});Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    const V p{8,255,8},up{0,1,0};auto tile=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(tile(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"set");};
    auto action=[&](int button,glm::vec3 eye,glm::vec3 dir){
        Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(button,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(button,GLFW_PRESS);input.update();
        ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
        interaction.update(.25f,eye,dir,input,player,w,renderer,inv,drops);
        input.record_mouse_button_event(button,GLFW_RELEASE);input.update();
    };
    const auto side=glm::vec3(p)+glm::vec3(.5f,.5f,3.f), overhead=glm::vec3(p)+glm::vec3(.5f,3.f,.5f);
    set(p-up,B::Grass);set(p,B::Air);set(p+up,B::Air);
    for(auto b:{Double_Flower::long_grass,Double_Flower::large_fern}){
        const auto upper=Double_Flower::other(b),small=Double_Flower::small_plant(b);
        ck(get_block_props(b).mesh_type==Block_Mesh_Type::Flora&&get_block_props(upper).mesh_type==Block_Mesh_Type::Flora,"registered flora");
        ck(get_block_props(b).drop_id==int(B::Wheat_Seeds)&&get_block_props(b).drop_chance==.125f&&get_block_props(upper).drop_count==0,"normal seed rule upper no drop");
        ck(!w.place_player_block_world(p,upper),"upper cannot be placed alone");
        ck(w.place_player_block_world(p,small),"small vegetation");
        set(p+up,B::Stone);
        *hand={B::Bone_Meal,3};action(GLFW_MOUSE_BUTTON_RIGHT,side,{0,0,-1});
        ck(tile(p)==small&&tile(p+up)==B::Stone&&hand->count==3,"obstruction preserves bone meal");
        set(p+up,B::Air);
        action(GLFW_MOUSE_BUTTON_RIGHT,side,{0,0,-1});
        ck(tile(p)==b&&tile(p+up)==upper&&hand->count==2,"grow across section seam costs one bone meal");
        const auto n=drops.get_items().size();
        action(GLFW_MOUSE_BUTTON_RIGHT,overhead,{0,-1,0});
        ck(tile(p)==b&&tile(p+up)==upper&&hand->count==2&&drops.get_items().size()==n,"no duplication of mature grass");
        *hand={B::Shears,1};action(GLFW_MOUSE_BUTTON_LEFT,overhead,{0,-1,0});
        ck(tile(p)==B::Air&&tile(p+up)==B::Air&&drops.get_items().size()==n+1&&drops.get_items().back().stack.type==small&&drops.get_items().back().stack.count==2&&hand->damage==1,"upper shear gives two small plants and one wear");
        ck(w.place_player_block_world(p,b),"creative lower places complete pair");
        *hand={B::Shears,1};action(GLFW_MOUSE_BUTTON_LEFT,side,{0,0,-1});
        ck(tile(p)==B::Air&&tile(p+up)==B::Air&&drops.get_items().size()==n+2&&drops.get_items().back().stack.type==small&&drops.get_items().back().stack.count==2&&hand->damage==1,"lower shear gives two small plants and one wear");
        *hand={};int seeds=0;
        for(int i=0;i<128;++i){
            ck(w.place_player_block_world(p,b),"pair for normal harvest");
            const auto before=drops.get_items().size();
            action(GLFW_MOUSE_BUTTON_LEFT,(i&1)?side:overhead,(i&1)?glm::vec3(0,0,-1):glm::vec3(0,-1,0));
            ck(tile(p)==B::Air&&tile(p+up)==B::Air,"normal harvest removes pair");
            const auto delta=drops.get_items().size()-before;
            ck(delta<=1,"single seed roll");
            if(delta){ck(drops.get_items().back().stack.type==B::Wheat_Seeds&&drops.get_items().back().stack.count==1,"only one seed");++seeds;}
        }
        std::cout<<"seed rolls "<<int(b)<<": "<<seeds<<"/128\n";
    }
    set(p-up,B::Farmland);
    ck(w.place_player_block_world(p,Double_Flower::large_fern),"farmland support for grass only");
    ck(Double_Flower::soil_for(Double_Flower::large_fern,B::Farmland)&&!Double_Flower::soil_for(Double_Flower::rose_bush,B::Farmland),"distinct soil rules");
    *hand={B::Shears,1};action(GLFW_MOUSE_BUTTON_LEFT,overhead,{0,-1,0});
    set(p-up,B::Grass);
    ck(w.place_player_block_world(p,Double_Flower::large_fern)&&w.save_all(),"save pair");
    }
    {
    Chunk_Block_Grid lo,hi;
    ck(f.load_chunk(0,7,0,g->get_storage_key(),lo)&&f.load_chunk(0,8,0,g->get_storage_key(),hi),"saved halves both sections");
    ck(lo.get(8,31,8)==Double_Flower::large_fern&&hi.get(8,0,8)==Double_Flower::other(Double_Flower::large_fern),"exact pair on disk");
    }
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS both tall grasses: blocked/grown/fertilizing, both shearing halves, ordinary drops, soil and exact persistence.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
