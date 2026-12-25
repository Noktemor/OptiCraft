#include "world/blocks/Bookshelf.h"
#include "world/enchanting/Loaded_Shelf_Circle.h"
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
    const auto shelf=Bookshelf::block;
    const auto& cp=get_block_props(shelf);
    ck(cp.is_solid&&cp.drop_id==int(B::Book)&&cp.drop_count==3,"ordinary bookshelf registry");
    ck(block_entity_type_for(shelf)==Block_Entity_Type::None&&block_entity_type_for(B::Scribe_Shelf)==Block_Entity_Type::Scribe_Shelf,"distinct block/entity types");
    ck(Fire_Simulation::flammable(shelf),"wood shelf flammable");
    ck(Localization::get().set_language("ru")&&make_hud_slot({shelf,1}).name=="Книжная полка"&&make_hud_slot({B::Scribe_Shelf,1}).name=="Резная книжная полка","distinct localized names");
    auto recipe=[&](std::array<B,9> in,B expected){
        std::array<Item_Stack,9> grid{};for(size_t i=0;i<9;++i)if(in[i]!=B::Air)grid[i]={in[i],1};
        const auto r=Recipe_Registry::get_instance().match(grid);
        return r&&r->output_type==expected&&r->output_count==1;
    };
    const auto oak=B(57),slab=B(226),book=B::Book;
    ck(recipe({oak,oak,oak,book,book,book,oak,oak,oak},shelf),"ordinary shelf recipe");
    ck(recipe({oak,oak,oak,slab,slab,slab,oak,oak,oak},B::Scribe_Shelf),"chiseled shelf recipe");
    Item_Stack axe{B(93),1};axe.enchant_silk_touch=1;
    ck(Silk_Mining::captures(shelf,0,axe,true),"silk axe");
    Dropped_Item_Manager test;std::function<void()> publish;
    for(int f=0;f<=3;++f){
        ck(test.prepare_player_drops({0,0,0},shelf,true,f,{},publish),"stage book drops");
        ck(test.get_items().size()==size_t(f),"no premature drop");
        publish();publish();
        ck(test.get_items().size()==size_t(f+1)&&test.get_items().back().stack.type==book&&test.get_items().back().stack.count==3,"fortune does not multiply books");
    }
    ck(test.prepare_player_drops({0,0,0},shelf,true,0,{},publish,true),"stage silk");
    publish();ck(test.get_items().size()==5&&test.get_items().back().stack.type==shelf&&test.get_items().back().stack.count==1,"silk block");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"bookshelf harvest",nullptr,nullptr);ck(win,"window");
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
        set(p,shelf);Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        // The synthetic player is airborne; the production mining penalty is 5x.
        for(int i=0;i<200&&tile(p)!=B::Air;++i){
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed bookshelf");
    };
    *hand={B(93),1};hand->enchant_fortune=3;break_at();
    ck(drops.get_items().size()==1&&drops.get_items().back().stack.type==book&&drops.get_items().back().stack.count==3&&hand->damage==1,"actual Fortune III gives three books and wear");
    *hand=axe;break_at();
    ck(drops.get_items().size()==2&&drops.get_items().back().stack.type==shelf&&drops.get_items().back().stack.count==1&&hand->damage==1,"actual silk input gives one bookshelf and wear");
    *hand={};break_at();
    ck(drops.get_items().size()==3&&drops.get_items().back().stack.type==book&&drops.get_items().back().stack.count==3,"bare hands drop three books");
    const V anchor{15,240,15};
    for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x)for(int y=0;y<=1;++y)set(anchor+V(x,y,z),B::Air);
    set(anchor+V(2,0,0),shelf);set(anchor+V(-2,1,0),B::Scribe_Shelf);
    ck(!w.get_block_entity(17,240,15)&&w.get_block_entity(13,241,15),"ordinary has no inventory, chiseled retains inventory");
    auto count=[&]{return Loaded_Shelf_Circle::scan(w,anchor).active();};
    ck(count()==2,"both empower real loaded table ring");
    set(anchor+V(1,0,0),B::Stone);ck(count()==1,"stone obstructs ordinary shelf");
    set(anchor+V(1,0,0),B::Air);ck(count()==2,"opening restores shelf");
    for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x)if(abs(x)==2||abs(z)==2)for(int y=0;y<=1;++y)set(anchor+V(x,y,z),shelf);
    ck(count()==15,"cap at fifteen");
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS distinct shelf recipes/names, Fortune/Silk/hand mining, entity separation and real loaded shelf circle\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
