#include "world/blocks/Glass_Panes.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Block_Interaction.h"
#include "world/crafting/Recipe.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/fluids/Waterlogged.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Renderer.h"
#include "rendering/vulkan/resources/VulkanBlockCatalog.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "input/Input_Manager.h"
#include "physics/Raycast.h"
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
    using namespace Glass_Panes;
    using namespace OptiCraft::Vulkan;
    auto catalog=GpuBlockCatalog::build(Block_Registry::get_instance());
    auto& recipes=Recipe_Registry::get_instance();
    const std::array<const char*,16> dye_names{"White Dye","Orange Dye","Magenta Dye","Light Blue Dye","Yellow Dye","Lime Dye","Pink Dye","Gray Dye","Light Gray Dye","Cyan Dye","Purple Dye","Blue Dye","Brown Dye","Green Dye","Red Dye","Black Dye"};
    Item_Stack pick{B(92),1};pick.enchant_silk_touch=1;
    Item_Stack shovel{B(94),1};shovel.enchant_silk_touch=1;
    ck(get_block_props(pick.type).tool_type==Tool_Type::Pickaxe,"actual pickaxe");
    Dropped_Item_Manager drops;
    auto check_drop=[&](B b){
        const auto n=drops.get_items().size();
        std::function<void()> publish;
        ck(drops.prepare_player_drops({0,8,0},b,true,0,{},publish),"ordinary drop");
        publish();ck(drops.get_items().size()==n,"ordinary glass gives nothing");
        ck(Silk_Mining::captures(b,0,pick,true)&&!Silk_Mining::captures(b,0,shovel,true),"silk material tool");
        ck(drops.prepare_player_drops({0,8,0},b,true,0,{},publish,true),"silk drop");
        publish();publish();ck(drops.get_items().size()==n+1&&drops.get_items().back().stack.type==b&&drops.get_items().back().stack.count==1,"silk exact original once");
    };
    check_drop(glass);check_drop(clear_pane);
    for(unsigned i=0;i<colors;++i){
        const auto b=pane_for(i),g=glass_for(i);
        const auto& p=get_block_props(b);const auto& q=get_block_props(g);
        ck(p.shape==Block_Shape::Pane&&p.mesh_type==Block_Mesh_Type::Shaped&&p.is_solid&&p.is_transparent&&!p.is_opaque&&p.textures.side==q.textures.side,"material matches colored glass");
        ck((catalog.blocks[unsigned(b)].flags&kVisualKindMask)==VisualShaped&&(catalog.blocks[unsigned(b)].flags&VisualBlended),"actual Vulkan translucent shaped catalog");
        ck(shapes_connect(p.shape,get_block_props(clear_pane).shape,false)&&shapes_connect(p.shape,get_block_props(pane_for((i+1)%colors)).shape,false),"connects with clear and colored neighbor");
        ck(Waterlogged::supports(p.shape)&&Silk_Mining::captures(b,Waterlogged::bit,pick,true)&&!Silk_Mining::captures(b,0x81,pick,true),"only well-formed waterlogged metadata can recover");
        std::array<Item_Stack,9> grid{};for(unsigned k=0;k<6;++k)grid[k]={g,1};
        const auto r=recipes.match(grid);ck(r&&r->output_type==b&&r->output_count==16,"six glass produce sixteen panes");
        for(auto& v:grid)v={clear_pane,1};const auto dye=Block_Registry::get_instance().get_block_id(dye_names[i]);ck(dye!=0,"dye ID");
        grid[4]={B(dye),1};const auto r2=recipes.match(grid);ck(r2&&r2->output_type==b&&r2->output_count==8,"eight clear panes dyed");
        check_drop(g);check_drop(b);
    }
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"glass panes",nullptr,nullptr);ck(win,"window");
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
    Input_Manager input(win);Renderer renderer;Dropped_Item_Manager actual;Player player;
    player.set_position({3.5f,240.f,3.5f});Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    const V p{8,240,8};auto tile=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(tile(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"set");};
    set(p-V(0,1,0),B::Stone);set(p+V(0,1,0),B::Air);
    auto mine=[&](B b,uint8_t meta,bool silk,B after){
        ck(w.set_plant_block_world(p,b,meta),"pane install");
        *hand={pick.type,1};if(silk)hand->enchant_silk_touch=1;
        const auto n=actual.get_items().size();
        Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        for(int k=0;k<12&&tile(p)==b;++k){ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,actual);}
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==after,"actual removal replacement");
        ck(actual.get_items().size()==n+(silk?1:0),"actual glass normal/silk loot count");
        if(silk)ck(actual.get_items().back().stack.type==b&&actual.get_items().back().stack.count==1,"actual exact glass item");
        ck(hand->damage==1,"one tool wear");
    };
    mine(pane_for(14),0,false,B::Air);mine(pane_for(11),0,true,B::Air);
    mine(clear_pane,Waterlogged::bit,false,B::Water);mine(pane_for(5),Waterlogged::bit,true,B::Water);
    ck(w.get_block_meta_world(p.x,p.y,p.z)==0,"full source preserved");
    mine(glass_for(14),0,false,B::Air);mine(glass_for(8),0,true,B::Air);
    set(p,B::Air);set(p+V(1,0,0),glass_for(11));
    ck(w.set_plant_block_world(p,pane_for(14),0),"mixed pane");
    const auto ray=Raycast::cast(glm::vec3(p)+glm::vec3(.85f,.5f,2.f),{0,0,-1},4.f,w);
    ck(ray.hit&&ray.block_type==pane_for(14)&&ray.box_hi.x>=p.x+.99f,"actual ray hits arm connected to full glass");
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS sixteen materials, 32 recipes, 34 normal/Silk alternatives, actual dry and waterlogged mining and Vulkan catalog\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
