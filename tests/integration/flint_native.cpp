#include "world/crafting/Flint_Harvest.h"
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
    const auto flint=Flint_Harvest::item;
    ck(get_block_props(flint).is_item&&get_block_props(flint).name=="Flint","flint item registry");
    for(int f=0;f<=3;++f){
        auto n=Flint_Harvest::denominator(f);
        unsigned successes=0;
        for(unsigned i=0;i<n;++i){
            auto result=Flint_Harvest::drop(f,[&](unsigned lo,unsigned hi){ck(lo==0&&hi==n-1,"exact roll range");return i;});
            ck(result==flint||result==B::Gravel,"single valid alternative");
            successes+=result==flint;
        }
        ck(successes==1,"exact tier probability");
        std::cout<<"fortune "<<f<<" flint 1/"<<n<<'\n';
    }
    std::mt19937 falling(31337);for(int i=0;i<64;++i)ck(roll_block_drop(B::Gravel,falling).type==B::Gravel,"non-player fallback keeps gravel");
    auto recipe=[&](std::initializer_list<B> in,B expected,unsigned count){
        std::array<Item_Stack,9> grid{};auto i=grid.begin();
        for(B b:in)*i++={b,1};
        const auto r=Recipe_Registry::get_instance().match(grid);
        return r&&r->output_type==expected&&r->output_count==count;
    };
    ck(recipe({flint,B::Iron_Ingot},B::Flint_And_Steel,1),"flint and steel recipe");
    ck(recipe({flint,B::Stick,B::Feather},B::Arrow,4),"arrow recipe");
    ck(!recipe({B::Cobblestone,B::Stick,B::Feather},B::Arrow,4),"no cobblestone arrow");
    ck(recipe({B(57),B(57),B(57),B(57),flint,flint},B::Fletching_Table,1),"fletching recipe");
    ck(!recipe({B::Iron_Ingot,B::Charcoal},B::Dried_Kelp_Block,1)&&get_block_props(B::Dried_Kelp_Block).is_solid,"retired lighter recipe not reused; ID528 is a block");
    Item_Stack shovel{B(94),1};shovel.enchant_silk_touch=1;
    ck(Silk_Mining::captures(B::Gravel,0,shovel,true),"silk gravel only correct shovel");
    Dropped_Item_Manager test;std::function<void()> publish;
    ck(test.prepare_player_drops({0,0,0},B::Gravel,true,3,{},publish),"fortune staged");
    ck(test.get_items().empty(),"not published before edit");publish();publish();
    ck(test.get_items().size()==1&&test.get_items().back().stack.type==flint&&test.get_items().back().stack.count==1,"exact one, repeat publish no duplicate");
    ck(test.prepare_player_drops({0,0,0},B::Gravel,true,0,{},publish,true),"silk staged");publish();
    ck(test.get_items().size()==2&&test.get_items().back().stack.type==B::Gravel&&test.get_items().back().stack.count==1,"silk gravel");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"flint harvest",nullptr,nullptr);ck(win,"window");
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
        set(p,B::Gravel);Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        for(int i=0;i<12&&tile(p)!=B::Air;++i){
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed gravel");
    };
    *hand={B(94),1};hand->enchant_fortune=3;break_at();
    ck(drops.get_items().size()==1&&drops.get_items().back().stack.type==flint&&hand->damage==1,"actual Fortune III input gives one flint and wear");
    *hand=shovel;break_at();
    ck(drops.get_items().size()==2&&drops.get_items().back().stack.type==B::Gravel&&hand->damage==1,"actual silk input gives one gravel and wear");
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS four exact drop probabilities, recipes, committed drops and real mining inputs\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
