// Link against the release with tools/link_mesh_fixture.py.
// Read-only check of a disposable game's committed snapshot after ordinary activation:
// verifier PATH/.world_tx/a/world.json PORTAL_X PORTAL_Y PORTAL_Z
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/blocks/Block_Types.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <tuple>

int main(int argc,char** argv) {
    assert(argc==5&&std::filesystem::is_regular_file(argv[1]));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    using B=Block_Types;
    using V=glm::ivec3;
    const World_File world(argv[1]);
    const int x=std::stoi(argv[2]),y=std::stoi(argv[3]),z=std::stoi(argv[4]);
    assert(std::abs(int64_t(x))<=10'000'000&&std::abs(int64_t(z))<=10'000'000);
    assert(y>=Config::world_min_y&&y<=Config::world_max_y);
    std::map<std::tuple<int,int,int>,Chunk_Block_Grid> cache;
    const auto div=[](int v){return v>=0?v/32:(v-31)/32;};
    const auto tile=[&](V p){
        const V c{div(p.x),div(p.y),div(p.z)};
        auto [it,fresh]=cache.try_emplace({c.x,c.y,c.z});
        if(fresh)assert(world.load_chunk(c.x,c.y,c.z,"Classic",it->second));
        const V local=p-c*32;
        return std::pair{it->second.get(local.x,local.y,local.z),it->second.get_meta(local.x,local.y,local.z)};
    };
    unsigned frames=0,portals=0;
    for(int dz=-2;dz<=2;++dz)for(int dx=-2;dx<=2;++dx){
        if(std::abs(dx)==2&&std::abs(dz)==2)continue;
        const auto [type,meta]=tile({x+dx,y,z+dz});
        if(dx==-2||dx==2||dz==-2||dz==2){
            ++frames;
            assert(type==B::End_Portal_Frame_Filled);
            const uint8_t expected=dx==-2?Block_Meta::facing_east:dx==2?Block_Meta::facing_west:
                dz==-2?Block_Meta::facing_south:Block_Meta::facing_north;
            assert((meta&Block_Meta::direction_mask)==expected);
        }else{
            ++portals;
            assert(type==B::End_Portal&&meta==0);
        }
    }
    assert(frames==12&&portals==9);
    std::cout<<"PASS committed Overworld shrine: 12 filled inward facings and 9 real portal tiles at "
              << x << ' ' << y << ' ' << z << '\n';
}
