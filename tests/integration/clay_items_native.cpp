#include "world/crafting/Clay_Items.h"
#include "world/crafting/Furnace.h"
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
    using namespace Clay_Items;
    const auto& cp=get_block_props(packed);
    ck(get_block_props(ball).is_item&&get_block_props(brick).is_item,"item registry");
    ck(get_block_props(ball).uv_icon!=get_block_props(brick).uv_icon,"distinct sprites");
    ck(cp.drop_id==int(ball)&&cp.drop_count==4,"four clay balls");
    ck(Localization::get().set_language("ru")&&make_hud_slot({ball,1}).name=="Комок глины"&&make_hud_slot({brick,1}).name=="Кирпич","localized items");
    auto recipe=[&](std::array<B,9> in,B expected,unsigned count){
        std::array<Item_Stack,9> grid{};for(size_t i=0;i<9;++i)if(in[i]!=B::Air)grid[i]={in[i],1};
        const auto r=Recipe_Registry::get_instance().match(grid);
        return r&&r->output_type==expected&&r->output_count==count;
    };
    const auto air=B::Air;
    ck(recipe({ball,ball,air,ball,ball,air,air,air,air},packed,1),"clay block recipe");
    ck(recipe({brick,brick,air,brick,brick,air,air,air,air},B(263),1),"brick block recipe");
    ck(recipe({brick,air,brick,air,brick,air,air,air,air},B(424),1),"flower pot recipe");
    ck(!recipe({B(263),air,B(263),air,B(263),air,air,air,air},B(424),1),"old pot recipe retired");
    const auto& smelt=Smelting_Registry::get_instance();
    ck(smelt.find(packed)&&smelt.find(packed)->output==B(801),"existing fired clay intact");
    auto e=Block_Entity::make(Block_Entity_Type::Furnace);
    e.slots[0]={ball,4};e.slots[1]={B::Charcoal,1};
    ck(Furnace::tick(e,9.f,smelt).ignited&&e.slots[2].is_empty(),"smelting begins");
    ck(Furnace::tick(e,1.f,smelt).completed&&e.slots[2].type==brick&&e.slots[2].count==1,"first brick");
    for(int i=0;i<3;++i)ck(Furnace::tick(e,10.f,smelt).completed,"remaining bricks");
    ck(e.slots[0].is_empty()&&e.slots[2].count==4,"four input balls yield four bricks");
    Item_Stack shovel{B(94),1};shovel.enchant_silk_touch=1;
    ck(Silk_Mining::captures(packed,0,shovel,true),"silk shovel");
    Dropped_Item_Manager test;std::function<void()> publish;
    for(int f=0;f<=3;++f){
        ck(test.prepare_player_drops({0,0,0},packed,true,f,{},publish),"stage clay drops");
        ck(test.get_items().size()==size_t(f),"no premature drop");
        publish();publish();
        ck(test.get_items().size()==size_t(f+1)&&test.get_items().back().stack.type==ball&&test.get_items().back().stack.count==4,"fortune does not multiply clay");
    }
    ck(test.prepare_player_drops({0,0,0},packed,true,0,{},publish,true),"stage silk");
    publish();ck(test.get_items().size()==5&&test.get_items().back().stack.type==packed&&test.get_items().back().stack.count==1,"silk block");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"clay harvest",nullptr,nullptr);ck(win,"window");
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
        set(p,packed);Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        for(int i=0;i<12&&tile(p)!=B::Air;++i){
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed clay");
    };
    *hand={B(94),1};hand->enchant_fortune=3;break_at();
    ck(drops.get_items().size()==1&&drops.get_items().back().stack.type==ball&&drops.get_items().back().stack.count==4&&hand->damage==1,"actual Fortune III gives four balls and wear");
    *hand=shovel;break_at();
    ck(drops.get_items().size()==2&&drops.get_items().back().stack.type==packed&&drops.get_items().back().stack.count==1&&hand->damage==1,"actual silk input gives one clay block and wear");
    *hand={};break_at();
    ck(drops.get_items().size()==3&&drops.get_items().back().stack.type==ball&&drops.get_items().back().stack.count==4,"bare hands drop four balls");
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS clay balls, bricks, three crafting recipes, actual furnace output, Fortune/Silk/hand mining and committed drops\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
