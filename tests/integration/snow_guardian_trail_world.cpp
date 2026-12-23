// Real Chunk_Manager integration; run from a disposable directory containing assets/.
// Link against Stage91 game objects with tools/link_mesh_fixture.py.
// The only argument must be a new, disposable directory for saved chunks.
#include "world/decoration/Snow_Guardian_Trail_World.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace std::chrono_literals;
using B = Block_Types;
using V = glm::ivec3;
constexpr B snow = static_cast<B>(414);
constexpr V up{0,1,0};
static void check(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
static B tile(Chunk_Manager& world,V p) { return world.get_block_world(p.x,p.y,p.z); }
static uint8_t meta(Chunk_Manager& world,V p) { return world.get_block_meta_world(p.x,p.y,p.z); }
static bool resident(Chunk_Manager& world,V p) {
    const auto c=world.get_chunk_coords_for_world(p.x,p.y,p.z);
    return world.is_chunk_loaded(c.x,c.y,c.z);
}
static void until(Chunk_Manager& world,glm::vec3 center,auto ready,const char* reason) {
    for(int i=0;i<3000;++i){
        world.update_player_position(center.x,center.y,center.z);
        if(ready()) return;
        std::this_thread::sleep_for(5ms);
    }
    throw std::runtime_error(reason);
}
static void put(Chunk_Manager& world,V p,B b,uint8_t m=0) {
    check(resident(world,p),"edit in nonresident cell");
    if(tile(world,p)!=b||meta(world,p)!=m)
        check(world.set_block_world(p.x,p.y,p.z,b,m),"normal block edit rejected");
}
static bool leave(Chunk_Manager& world,V p) {
    const glm::vec3 next=glm::vec3(p)+glm::vec3(.35f,0,.5f);
    return Snow_Guardian_Trail::leave(world,next-glm::vec3(.70f,0,0),next);
}
static auto generator(Dimension_Id id) {
    auto gen=std::make_shared<World_Generator>("Classic",31237,id);
    gen->set_generation_algorithm(9);
    return gen;
}
int main(int argc,char** argv) try {
    check(argc==2,"only argument: fresh test save directory");
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"asset registry");
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    check(atlas!=nullptr,"blocks atlas");
    check(Block_Registry::get_instance().is_known(static_cast<Block_ID>(snow)),"actual Snow Layer in registry");
    const auto path=std::filesystem::absolute(argv[1]);
    check(!std::filesystem::exists(path),"refuse existing path");
    std::filesystem::create_directories(path);
    // set_world_storage can flush the initial default container path during
    // preset binding. Keep even that empty migration record inside the fixture.
    const auto assets=std::filesystem::absolute("assets");
    std::error_code symlink_error;
    std::filesystem::create_directory_symlink(assets,path/"assets",symlink_error);
    if(symlink_error) std::filesystem::copy(assets,path/"assets",std::filesystem::copy_options::recursive);
    std::filesystem::current_path(path);
    World_File file(path/"world.json");
    World_Settings settings;
    settings.seed=31237; settings.generation_algorithm=9; settings.dimension="superflat";
    check(file.save(settings),"world settings fixture");
    auto flat=generator(Dimension_Id::Superflat);
    const V live{7,32,11}, shape{9,32,11}, aqua{11,32,11}, solid{13,32,11}, flowing{15,32,11},
      half{17,32,11}, ice{19,32,11}, bright{20,32,17}, lava{21,32,12}, unsupported{22,32,11}, seam{25,32,11};
    const glm::vec3 normal{12.5f,32.5f,11.5f};
    {
        Chunk_Manager world(1,false);
        world.set_texture_atlas(*atlas);
        world.set_world_generator(flat); world.set_world_storage(file,flat->get_storage_key());
        world.set_vertical_radius(2);
        until(world,normal,[&]{return resident(world,live)&&resident(world,live-up);},"both halves of seam never loaded");
        for(V p:{live,shape,aqua,solid,flowing,half,ice,bright,lava,unsupported,seam}) {
            put(world,p,B::Air);
            put(world,p-up,B::Stone);
        }
        check((world.get_light_world(live.x,live.y,live.z))<12u,"positive scene must not have bright block light");
        check(leave(world,live)&&tile(world,live)==snow&&meta(world,live)==0,"eligible air above opaque full stone across vertical seam");
        check(!leave(world,live)&&tile(world,live)==snow&&meta(world,live)==0,"existing snow must not stack");
        put(world,shape,B::Nether_Brick_Fence,128);
        check(!leave(world,shape)&&tile(world,shape)==B::Nether_Brick_Fence&&meta(world,shape)==128,"must not replace waterlogged fence");
        put(world,aqua,B::Kelp,8);
        check(!leave(world,aqua)&&tile(world,aqua)==B::Kelp&&meta(world,aqua)==8,"must not replace falling water plant");
        put(world,solid,B::Stone);
        check(!leave(world,solid)&&tile(world,solid)==B::Stone,"occupied solid destination");
        put(world,flowing,B::Water,5);
        check(!leave(world,flowing)&&tile(world,flowing)==B::Water&&meta(world,flowing)==5,"must not replace flowing water");
        put(world,lava,B::Lava,6);
        check(!leave(world,lava)&&tile(world,lava)==B::Lava&&meta(world,lava)==6,"must not replace lava");
        put(world,half-up,B::Oak_Slab,0);
        check(!leave(world,half)&&tile(world,half)==B::Air,"must not use a partial floor");
        put(world,ice-up,B::Ice);
        check(!leave(world,ice)&&tile(world,ice)==B::Air,"must not use ice support");
        put(world,unsupported-up,B::Air);
        check(!leave(world,unsupported)&&tile(world,unsupported)==B::Air,"must not float");
        check(!leave(world,V(100000,32,100000)),"must not edit a distant nonresident cell");
        check(!leave(world,V(7,Config::world_min_y,11))&&!leave(world,V(7,Config::world_max_y+1,11)),"height limits");
        const glm::vec3 spot=glm::vec3(bright)+glm::vec3(.35f,0,.5f);
        check(!Snow_Guardian_Trail::leave(world,spot,spot)&&!Snow_Guardian_Trail::leave(world,spot-glm::vec3(8,0,0),spot),"reject stationary renewal / teleport trail");
        put(world,bright+V(1,0,0),B::Glowstone);
        until(world,normal,[&]{return world.get_light_world(bright.x,bright.y,bright.z)>=12;},"adjacent Glowstone did not propagate bright block light");
        check(!leave(world,bright)&&tile(world,bright)==B::Air,"bright control");
        check(world.save_all(),"normal edited region save");
        std::cout<<"PASS real resident cross-section footprints, occupied/wet/plant/unsupported/bright and bounds controls"<<std::endl;
    }
    {
        // New manager, y=98 => 2 sections below the center y=3 puts y=32
        // at the bottom of the request. The supporting y=31 is really on
        // disk, but absent from the resident chunk table on first request.
        Chunk_Manager world(1,false);
        world.set_texture_atlas(*atlas);
        world.set_world_generator(flat); world.set_world_storage(file,flat->get_storage_key());
        world.set_vertical_radius(2);
        until(world,{12.5f,98.f,11.5f},[&]{return resident(world,seam)&&!resident(world,seam-up);},"could not stage the target-only section");
        check(tile(world,seam)==B::Air&&!leave(world,seam)&&tile(world,seam)==B::Air,"must not place when supporting section is absent");
        until(world,normal,[&]{return resident(world,live)&&resident(world,live-up);},"could not reload persisted sections");
        check(tile(world,live)==snow&&meta(world,live)==0,"footprint did not survive new chunk manager");
        check(tile(world,live-up)==B::Stone&&tile(world,seam-up)==B::Stone,"saved support blocks missing");
        check(leave(world,seam)&&tile(world,seam)==snow,"target-only negative control should place when support arrives");
        check(world.save_all(),"second normal edited region save");
        std::cout<<"PASS target-only vertical seam blocked; support arrival admitted placement; normal disk save/reopen retained layer"<<std::endl;
    }
    {
        auto hot=generator(Dimension_Id::Single_Biome);
        hot->set_biome(Biome_Id::Desert);
        const auto hot_path=path/"desert";
        std::filesystem::create_directories(hot_path);
        World_File hot_file(hot_path/"world.json");
        auto hot_settings=settings;
        hot_settings.dimension="single_biome"; hot_settings.biome="Desert";
        check(hot_file.save(hot_settings),"desert world settings");
        Chunk_Manager world(1,false);
        world.set_texture_atlas(*atlas);
        world.set_world_generator(hot);
        world.set_world_storage(hot_file,hot->get_storage_key());
        world.set_vertical_radius(2);
        const V p{10,150,11};
        until(world,{10.5f,151.f,11.5f},[&]{return resident(world,p)&&resident(world,p-up);},"hot control sections did not arrive");
        put(world,p,B::Air);put(world,p-up,B::Stone);
        check(world.get_light_world(p.x,p.y,p.z)<12&&tile(world,p-up)==B::Stone,"hot test must otherwise qualify");
        check(!leave(world,p)&&tile(world,p)==B::Air,"must not place in Desert");
        std::cout<<"PASS real Single Biome Desert rejects otherwise eligible placement"<<std::endl;
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<"\n";
    return 1;
}
