// Link with tools/link_mesh_fixture.py, run from the source root.
#include "physics/Liquid_Physics.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/fluids/Waterlogged.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

using B=Block_Types;
using V=glm::ivec3;
constexpr V up{0,1,0};
void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}

int main(int argc,char** argv) try {
    require(argc==2,"provide a fresh fixture world path");
    require(!std::filesystem::exists(argv[1]),"fixture refuses to write to an existing world");
    require(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    std::filesystem::create_directories(argv[1]);
    World_File file(std::filesystem::path(argv[1])/"world.json");
    World_Settings settings;settings.seed=39403;settings.generation_algorithm=9;
    require(file.save(settings),"world setup");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);
    {
        Chunk_Manager w(1,false);
        w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto loaded=[&](V p){
            const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
            return w.is_chunk_loaded(c.x,c.y,c.z);
        };
        const V eye_cell{31,95,11}, across=eye_cell+V{1,0,0};
        for(int i=0;i<1200&&(!loaded(eye_cell)||!loaded(eye_cell+up)||!loaded(across));++i){
            w.update_player_position(31.5f,95.f,11.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(loaded(eye_cell)&&loaded(eye_cell+up)&&loaded(across),"resident X/Y boundary");
        const auto put=[&](V p,B id,uint8_t meta=0){
            if(w.get_block_world(p.x,p.y,p.z)!=id||w.get_block_meta_world(p.x,p.y,p.z)!=meta)
                require(w.set_block_world(p.x,p.y,p.z,id,meta),"write fixture block");
        };
        const auto water=[&](float x,float y,float z){return Liquid_Physics::eye_below_mining_waterline(w,glm::vec3(eye_cell)+glm::vec3(x,y,z));};
        for(int y=-1;y<=1;++y)for(int dx=0;dx<=2;++dx)put(eye_cell+V(dx,y,0),B::Air);
        put(eye_cell-up,B::Water);
        require(!water(.5f,.10f,.5f),"wading with dry eyes");
        put(eye_cell,B::Water);
        require(water(.5f,.80f,.5f)&&!water(.5f,.94f,.5f),"logical eye at ordinary waterline");
        put(eye_cell+up,B::Water);
        require(water(.5f,.94f,.5f),"vertical water join across section");
        put(eye_cell+up,B::Air);
        put(eye_cell,B::Kelp,6);
        require(water(.5f,.16f,.5f)&&!water(.5f,.26f,.5f),"kelp preserves shallow flow");
        put(eye_cell,B::Lava);
        require(!water(.5f,.30f,.5f),"lava is not water");
        const B slab=static_cast<B>(Block_Registry::get_instance().get_block_id("Oak Slab"));
        require(get_block_props(slab).shape==Block_Shape::Slab,"registered slab");
        put(eye_cell,slab,0);
        require(!water(.5f,.65f,.5f),"dry slab has no immersion");
        put(eye_cell,slab,Waterlogged::fill(0));
        require(!water(.5f,.25f,.5f)&&water(.5f,.65f,.5f)&&!water(.5f,.92f,.5f),"underwater bottom-half slab void");
        put(eye_cell,slab,Waterlogged::fill(32));
        require(water(.5f,.25f,.5f)&&!water(.5f,.65f,.5f),"underwater top-half slab void");

        const B fence=static_cast<B>(Block_Registry::get_instance().get_block_id("Oak Fence"));
        require(get_block_props(fence).shape==Block_Shape::Fence,"registered fence");
        put(eye_cell,fence,Waterlogged::fill(0));
        require(!water(.5f,.65f,.5f)&&water(.15f,.65f,.15f),"fence post is solid, wet open space is not");
        require(!Liquid_Physics::eye_below_mining_waterline(w,{500.5f,95.3f,500.5f}),"unknown section is not considered flooded");
        std::cout<<"PASS source, flowing plant, upper/lower slab, fence, wading, lava and vertical join"<<std::endl;
    }
} catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<'\n';return 1;
}
