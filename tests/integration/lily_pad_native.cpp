#include "world/blocks/Lily_Pad.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Block_Interaction.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/fluids/Liquid_Bucket.h"
#include "physics/Liquid_Physics.h"
#include "physics/Raycast.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    const auto lily=Lily_Pad::block;const auto& props=get_block_props(lily);
    ck(props.is_solid&&!props.is_opaque&&props.shape==Block_Shape::LilyPad&&Waterlogged::medium(lily)==B::Water,"solid leaf and independent water medium");
    Shape_Box boxes[16];ck(shape_boxes(props.shape,0,boxes)==1&&boxes[0].lo.y==Lily_Pad::bottom&&boxes[0].hi.y==Lily_Pad::top,"exact water surface bounds");
    ck(!Liquid_Bucket::collect(lily,0,props.shape)&&!Liquid_Bucket::pour(B::Water_Bucket,lily,0,false,props.shape),"bucket cannot silently delete collected leaf");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"lily pad",nullptr,nullptr);ck(win,"window");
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
        const V p{8,240,8},up{0,1,0};
        auto tile=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
        auto meta=[&](V q){return w.get_block_meta_world(q.x,q.y,q.z);};
        auto set=[&](V q,B b,uint8_t m=0){if(tile(q)!=b||meta(q)!=m)ck(w.set_block_world(q.x,q.y,q.z,b,m),"set");};
        if(reopen){ck(tile(p)==lily&&meta(p)==0,"reopen exact water leaf");continue;}
        set(p-up,B::Stone);
        for(auto d:{V(1,0,0),V(-1,0,0),V(0,0,1),V(0,0,-1)})set(p+d,B::Stone);
        set(p+up,B::Air);set(p,B::Air);
        ck(!w.place_player_block_world(p,lily),"no dry placement");
        set(p,B::Water,3);ck(!w.place_player_block_world(p,lily),"no placement in flow");
        set(p,B::Water);set(p+up,B::Stone);ck(!w.place_player_block_world(p,lily),"no covered source");
        set(p+up,B::Air);
        Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;
        player.set_position({3.5f,240.f,3.5f});Inventory inv;inv.set_mode(Game_Mode::Survival);
        auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={lily,2};
        auto click=[&](int btn){
            Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
            input.record_mouse_button_event(btn,GLFW_RELEASE);input.update();
            input.record_mouse_button_event(btn,GLFW_PRESS);input.update();
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.5f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
            input.record_mouse_button_event(btn,GLFW_RELEASE);input.update();
        };
        click(GLFW_MOUSE_BUTTON_RIGHT);ck(tile(p)==lily&&meta(p)==0&&hand->count==1,"actual source ray placement consumes one");
        auto hit=Raycast::cast(glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},5,w);
        ck(hit.hit&&hit.block_type==lily&&std::abs(hit.distance-(2.f-Lily_Pad::top))<.002f,"actual precise surface ray");
        ck(Liquid_Physics::point_in_water(w,glm::vec3(p)+glm::vec3(.5f,.75f,.5f))&&
           !Liquid_Physics::point_in_water(w,glm::vec3(p)+glm::vec3(.5f,.95f,.5f)),"water below leaf only");
        Player falling;falling.set_position(glm::vec3(p)+glm::vec3(.5f,2.5f,.5f));
        for(int i=0;i<240&&!falling.is_on_ground();++i){
            falling.set_movement_input({0,0,false,false},{1,0,0},{0,0,1});falling.update(1.f/60.f,w);
        }
        // The ordinary movement owner settles to the last noncolliding
        // sample on subsequent ticks rather than snapping the first contact.
        for(int i=0;i<60;++i){
            falling.set_movement_input({0,0,false,false},{1,0,0},{0,0,1});falling.update(1.f/60.f,w);
            ck(falling.get_position().y>=p.y+Lily_Pad::top-.005f,"no penetration during settling");
        }
        std::cout<<"landing grounded="<<falling.is_on_ground()<<" y="<<falling.get_position().y<<" expected="<<p.y+Lily_Pad::top<<" vy="<<falling.get_velocity().y<<std::endl;
        ck(falling.is_on_ground()&&std::abs(falling.get_position().y-(p.y+Lily_Pad::top))<.03f,"actual landing on leaf at waterline");
        *hand={};click(GLFW_MOUSE_BUTTON_LEFT);
        ck(tile(p)==B::Water&&meta(p)==0&&drops.get_items().size()==1&&drops.get_items()[0].stack.type==lily,"break restores source and one leaf");
        *hand={lily,1};click(GLFW_MOUSE_BUTTON_RIGHT);ck(tile(p)==lily&&hand->is_empty(),"replant");
        set(p+up,B::Water);for(int i=0;i<30&&tile(p)==lily;++i)w.update_fluids(.11f);
        ck(tile(p)==B::Water&&meta(p)==0,"submerged leaf leaves original source");
        set(p+up,B::Air);ck(w.place_player_block_world(p,lily),"replace on exposed source");
        ck(w.save_all(),"save leaf");
    }
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS source-only actual input, precise ray, landing on leaf, no false immersion, preserve source on break, cover and Rust reopen.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
