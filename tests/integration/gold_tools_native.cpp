#include "world/enchanting/Anvil.h"
#include "world/enchanting/Enchanting.h"
#include "world/crafting/Furnace.h"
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
    const std::array<B,5> gold{B(1327),B(1328),B(1329),B(1330),B(1331)};
    const std::array<Tool_Type,5> types{Tool_Type::Pickaxe,Tool_Type::Axe,Tool_Type::Shovel,Tool_Type::Sword,Tool_Type::Hoe};
    const std::array<const char*,5> names{"Золотая кирка","Золотой топор","Золотая лопата","Золотой меч","Золотая мотыга"};
    ck(Localization::get().set_language("ru"),"Russian");
    for(size_t i=0;i<gold.size();++i){
        const auto& p=get_block_props(gold[i]);
        ck(p.is_item&&p.tool_type==types[i]&&p.max_durability==32&&p.tool_tier==1&&p.tool_speed==12.f&&max_stack_for(gold[i])==1,"gold tool registry");
        ck(make_hud_slot({gold[i],1}).name==names[i],"gold localized");
        Item_Stack worn{gold[i],1,15};
        ck(Anvil::matches_material(gold[i],B::Gold_Ingot)&&!Anvil::matches_material(gold[i],B::Iron_Ingot),"gold repair material");
        const auto offer=Anvil::repair_offer(worn,{B::Gold_Ingot,2});
        ck(offer.result.type==gold[i]&&offer.result.damage==0&&offer.donor_count==2,"actual repair offer");
        ck(Enchanting::supports(Enchanting::Kind::Unbreaking,worn),"durability enchant");
        if(i<3)ck(Enchanting::supports(Enchanting::Kind::Silk_Touch,worn)&&Enchanting::supports(Enchanting::Kind::Efficiency,worn),"mining enchant");
        else ck(!Enchanting::supports(Enchanting::Kind::Silk_Touch,worn),"non-mining silk refused");
        auto e=Block_Entity::make(Block_Entity_Type::Furnace);e.slots[0]=worn;e.slots[1]={B::Charcoal,1};
        ck(Furnace::tick(e,10.f,Smelting_Registry::get_instance()).completed&&e.slots[0].is_empty()&&e.slots[2].type==B(1066)&&e.slots[2].count==1,"gold tool salvage");
    }
    const auto M=B::Gold_Ingot,S=B::Stick,A=B::Air;
    auto recipe=[&](std::array<B,9> in,B expected){
        std::array<Item_Stack,9> grid{};for(size_t i=0;i<9;++i)if(in[i]!=B::Air)grid[i]={in[i],1};
        const auto r=Recipe_Registry::get_instance().match(grid);if(!r||r->output_type!=expected)std::cerr<<"recipe expected "<<unsigned(expected)<<" matched "<<(r?r->name:"none")<<" id "<<(r?unsigned(r->output_type):0)<<"\n";return r&&r->output_type==expected&&r->output_count==1;
    };
    ck(recipe({M,M,M,A,S,A,A,S,A},gold[0]),"pickaxe");
    ck(recipe({A,S,A,M,M,M,A,S,A},B(425)),"bell distinct, same materials");
    ck(recipe({M,M,A,M,S,A,A,S,A},gold[1])&&recipe({A,M,M,A,S,M,A,S,A},gold[1]),"both axes");
    ck(recipe({M,A,A,S,A,A,S,A,A},gold[2]),"shovel");
    ck(recipe({M,A,A,M,A,A,S,A,A},gold[3]),"sword");
    ck(recipe({M,M,A,A,S,A,A,S,A},gold[4])&&recipe({A,M,M,A,S,A,A,S,A},gold[4]),"both hoes");
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"gold tool harvest",nullptr,nullptr);ck(win,"window");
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
    auto break_at=[&](B block){
        set(p,block);Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS);input.update();
        int steps=0;for(;steps<1000&&tile(p)!=B::Air;++steps){
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.05f,glm::vec3(p)+glm::vec3(.5f,2.f,.5f),{0,-1,0},input,player,w,renderer,inv,drops);
        }
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE);input.update();
        ck(tile(p)==B::Air,"actual mining removed block");return steps;
    };
    *hand={gold[0],1};const int goldSteps=break_at(B::Stone);
    ck(drops.get_items().size()==1&&drops.get_items().back().stack.type==B::Cobblestone&&hand->damage==1,"gold pickaxe stone and wear");
    *hand={B(97),1};const int diamondSteps=break_at(B::Stone);
    ck(goldSteps<diamondSteps,"gold mines eligible stone faster than diamond");
    *hand={gold[0],1};const auto before=drops.get_items().size();
    break_at(B::Iron_Ore);ck(drops.get_items().size()==before&&hand->damage==1,"gold cannot harvest iron ore");
    *hand={gold[0],1,31};break_at(B::Stone);ck(hand->is_empty(),"gold tool breaks at durability 32");
    std::cout<<"actual mining steps gold "<<goldSteps<<" diamond "<<diamondSteps<<'\n';
    ck(w.save_all(),"save");
    }
    glfwDestroyWindow(win);glfwTerminate();std::cout<<"PASS all five gold tools, actual recipes mirrored, repair, enchant eligibility, salvage, real speed, low harvest tier and durability.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
