#include "world/blocks/Bone_Block.h"
#include "world/crafting/Recipe.h"
#include "audio/Resonator_Timbre.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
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
    const auto bone=Bone_Block::block;const auto& p=get_block_props(bone);
    ck(p.is_solid&&p.is_opaque&&p.orientation==Block_Orientation::Axis&&p.harvest_tier==1&&p.effective_tool==Tool_Type::Pickaxe,"registry material");
    bool rotate=false;
    ck(p.textures.top!=p.textures.side&&p.resolve_face_uv(0,Block_Meta::axis_x,rotate)==p.textures.top,"axis x end");
    ck(p.resolve_face_uv(2,Block_Meta::axis_x,rotate)==p.textures.side&&rotate,"axis x side rotation");
    static_assert(Copper_Resonator::timbre(bone,Tool_Type::Pickaxe)==Audio::Sound::Resonator_Xylophone);
    std::array<Item_Stack,9> grid{};for(auto& s:grid)s={B::Bone_Meal,1};
    auto* recipe=Recipe_Registry::get_instance().match(grid);
    ck(recipe&&recipe->output_type==bone&&recipe->output_count==1,"nine bone meal craft bone block");
    grid[8]={};recipe=Recipe_Registry::get_instance().match(grid);
    ck(!recipe||recipe->output_type!=bone,"eight bone meal insufficient");
    grid={};grid[0]={bone,1};recipe=Recipe_Registry::get_instance().match(grid);
    ck(recipe&&recipe->output_type==B::Bone_Meal&&recipe->output_count==9,"nine bone meal recovered");
    Dropped_Item_Manager drops;std::function<void()> publish;
    ck(drops.prepare_player_drops({0,8,0},bone,false,0,{},publish),"prepare nonharvest");publish();
    ck(drops.get_items().empty(),"nonpickaxe gives no drop");
    ck(drops.prepare_player_drops({0,8,0},bone,true,0,{},publish),"prepare harvested block");
    publish();publish();ck(drops.get_items().size()==1&&drops.get_items()[0].stack.type==bone&&drops.get_items()[0].stack.count==1,"one harvested block");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    unsigned n=0;
    for(const auto meta:{Block_Meta::axis_x,Block_Meta::axis_y,Block_Meta::axis_z}){
        const V at{8+int(n++),240,8};ck(w.set_block_world(at.x,at.y,at.z,bone,meta),"world placement");
        ck(w.get_block_world(at.x,at.y,at.z)==bone&&w.get_block_meta_world(at.x,at.y,at.z)==meta,"exact axis placement");
    }
    ck(w.save_all(),"save bone axes");
    std::cout<<"PASS original material and UV, 9 to 1 to 9 recipes, no wrong-tool drop, one correct drop, 3 exact axes saved.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
