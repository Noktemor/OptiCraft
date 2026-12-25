#include "world/crafting/Plant_Harvest.h"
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
    unsigned leafCount=0;
    for(unsigned id=1;id<Block_Registry::get_instance().id_capacity();++id)if(Plant_Harvest::leaves(B(id)))++leafCount;
    ck(leafCount==16,"16 leaf species");
    for(auto bush:{B::Dry_Bush,B::Dead_Bush}){
        std::mt19937 rng(31337);unsigned counts[3]{};
        for(int i=0;i<600;++i){auto d=roll_block_drop(bush,rng);
            if(d.is_empty())++counts[0];else{ck(d.type==B::Stick&&d.count>=1&&d.count<=2,"only 0–2 sticks");++counts[d.count];}
        }
        for(auto n:counts)ck(n>100&&n<300,"all three stick outcomes");
        std::cout<<"bush "<<int(bush)<<" 0/1/2 outcomes "<<counts[0]<<' '<<counts[1]<<' '<<counts[2]<<'\n';
    }
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"plant harvest",nullptr,nullptr);ck(win,"window");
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
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Shears,1};
    const V p{8,240,8};auto tile=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(tile(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"set");};
    auto break_at=[&]{
        Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        for(int i=0;i<8&&tile(p)!=B::Air;++i){
            ck(input.latch_tick_input(true),"latch");
            input.begin_tick_input();
            const bool vine=tile(p)==Wall_Vine::block;
            interaction.update(.25f,glm::vec3(p)+(vine?glm::vec3(.5f,.5f,2.f):glm::vec3(.5f,2.f,.5f)),vine?glm::vec3(0,0,-1):glm::vec3(0,-1,0),input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed plant");
    };
    const std::array targets{B::Tall_Grass,B(29),B::Fern,B::Dry_Bush,B::Dead_Bush,B::Oak_Leaf,B::Beech_Leaves,B::Cherry_Leaves};
    for(auto b:targets){
        set(p,b);const auto n=drops.get_items().size();const int damage=hand->damage;
        break_at();ck(drops.get_items().size()==n+1&&drops.get_items().back().stack.type==b&&drops.get_items().back().stack.count==1,"one original block, no extra loot");
        ck(hand->damage==damage+1,"exactly one durability, even zero hardness");
        if(Plant_Harvest::floor_plant(b)){
            set(p-V(0,1,0),B::Stone);ck(!w.place_player_block_world(p,b)&&tile(p)==B::Air,"cannot plant on stone");
            set(p-V(0,1,0),Plant_Harvest::dry_bush(b)?B::Red_Sand:Soil_Blocks::podzol);
            ck(w.place_player_block_world(p,b)&&tile(p)==b,"valid original plant re-placement");
            set(p,B::Air);
        }
    }
    const auto vine=Wall_Vine::block;set(p-V(0,0,1),B::Jungle_Log);
    ck(w.place_player_block_world(p,vine,0),"actual wall vine placement");
    auto n=drops.get_items().size();auto damage=hand->damage;
    break_at();ck(drops.get_items().size()==n+1&&drops.get_items().back().stack.type==vine&&drops.get_items().back().stack.count==1,"wall vine sheared");
    ck(hand->damage==damage+1,"wall vine durability");
    *hand={};ck(w.place_player_block_world(p,vine,0),"replant wall vine");
    n=drops.get_items().size();break_at();ck(drops.get_items().size()==n,"bare hand gives no vine");
    std::cout<<"PASS real wall vine shears and bare-hand loot."<<'\n';
    *hand={B::Shears,1};hand->damage=effective_max_durability(*hand)-1;set(p,B::Fern);
    break_at();ck(hand->is_empty()&&drops.get_items().back().stack.type==B::Fern,"last use gives fern and breaks shears");
    *hand={};set(p,B::Dead_Bush);const auto old=drops.get_items().size();break_at();
    ck(drops.get_items().size()<=old+1&&(drops.get_items().size()==old||drops.get_items().back().stack.type==B::Stick),"actual bare-hand stick loot");
    ck(w.save_all(),"save");std::cout<<"PASS actual input: "<<targets.size()<<" sheared types and wear, placement soil, final use, bare-hand bush.\n";
    }
    glfwDestroyWindow(win);glfwTerminate();return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
