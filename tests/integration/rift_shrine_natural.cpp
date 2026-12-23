#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/portals/Portal_Ignition.h"
#include "world/structures/Rift_Shrine.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <iostream>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
using namespace Rift_Shrine;
using V=glm::ivec3;
using Key=std::tuple<int,int,int>;
V section(V p){return {Dungeon_Regions::floor_div(p.x,32),Dungeon_Regions::floor_div(p.y,32),Dungeon_Regions::floor_div(p.z,32)};}
Key key(V p){return {p.x,p.y,p.z};}

int main(int argc,char** argv){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    if(argc==2&&std::string_view(argv[1])=="--survey"){
        unsigned found=0,tried=0;
        for(const uint32_t seed:{0u,1u,17u,96u,17467u,31337u,987654u,20261219u}){
            World_Generator g("Classic",seed,Dimension_Id::Overworld);
            g.set_generation_algorithm(9);
            g.set_classic_landmarks(true);
            g.set_heathwatch_landmarks(true);
            g.set_rift_shrines(true);
            ++tried;
            const auto marker=g.locate_rift_shrine(0,0);
            std::cout<<"Seed "<<seed;
            if(marker){
                ++found;
                std::cout<<" entrance "<<marker->x<<' '<<marker->y<<' '<<marker->z;
            }else std::cout<<" no entrance within probe budget";
            std::cout<<'\n';
            if(!marker)for(const auto [qx,qz]:std::array<std::pair<int,int>,8>{{
                    {1400,0},{-1400,0},{0,1400},{0,-1400},
                    {2200,2200},{-2200,2200},{2200,-2200},{-2200,-2200}}}){
                if(const auto retry=g.locate_rift_shrine(qx,qz)){
                    std::cout<<"  Beyond origin, query "<<qx<<' '<<qz<<" found "
                             <<retry->x<<' '<<retry->y<<' '<<retry->z<<'\n';
                    break;
                }
            }
        }
        std::cout<<found<<"/"<<tried<<" origin discovery samples\n";
        return 0;
    }
    assert(argc==1);
    const auto started=std::chrono::steady_clock::now();
    constexpr unsigned seed=31337;
    World_Generator g("Classic",seed,Dimension_Id::Overworld);
    g.set_generation_algorithm(9);
    assert(!g.locate_rift_shrine(0,0));
    g.set_classic_landmarks(true);
    g.set_heathwatch_landmarks(true);
    g.set_rift_shrines(true);
    std::optional<V> marker;
    const auto cold=std::chrono::steady_clock::now();
    for(V query:{V{0,0,0},V{512,0,-512},V{1024,0,1536},V{-2048,0,-2048}}){
        marker=g.locate_rift_shrine(query.x,query.z);
        if(marker)break;
    }
    const auto located=std::chrono::steady_clock::now();
    assert(marker);
    std::cout<<"V9 seed "<<seed<<" marker "<<marker->x<<","<<marker->y<<","<<marker->z
             <<" lookup "<<std::chrono::duration<double,std::milli>(located-cold).count()<<" ms"<<std::endl;
    assert(g.locate_rift_shrine(marker->x,marker->z)==marker);
    const V origin=*marker-V{entrance_x,entrance_y,entrance_z};
    assert(std::abs(g.get_height(marker->x,marker->z)-origin.y)<=1);
    std::set<Key> chunks;
    for(int z=min_z;z<=max_z;++z)for(int x=min_x;x<=max_x;++x)for(int y=min_y;y<=max_y;++y)
        if(cell(x,y,z))chunks.insert(key(section(origin+V{x,y,z})));
    struct Data { B type=B::Air; uint8_t meta=0; };
    std::map<Key,Data> written;
    for(auto [cx,cy,cz]:chunks){
        const V c{cx,cy,cz};
        std::vector<uint32_t> a,b;
        Generation_Overlay cpu(cx,cy,cz,a),native(cx,cy,cz,b,nullptr,nullptr,true);
        collect_generation_overlay(g,cpu);
        // Compare exact portal and path IDs on both packet builders; native
        // terrain batches have unrelated markers, not block writes.
        collect_generation_overlay(g,native);
        const auto select=[&](const std::vector<uint32_t>& words){
            std::map<Key,Data> result;
            for(uint32_t word:words){
                const auto p=c*32+V{int((word>>16u)&31),int((word>>26u)&31),int((word>>21u)&31)};
                const V q=p-origin;
                if(!cell(q.x,q.y,q.z))continue;
                if(word&0x80000000u){
                    if(!Gpu_Native_Flora::marker(word)&&!Gpu_Tree_Overlay::marker(word)&&!Gpu_Tree_Overlay::air_write(word))
                        result[key(p)].meta=uint8_t(word);
                }else result[key(p)]={B(word&0xffffu),0};
            }
            return result;
        };
        const auto first=select(a),second=select(b);
        assert(first.size()==second.size());
        for(const auto& [p,value]:first){
            assert(second.at(p).type==value.type&&second.at(p).meta==value.meta);
            written.emplace(p,value);
        }
        g.set_rift_shrines(false);
        std::vector<uint32_t> off;
        Generation_Overlay absent(cx,cy,cz,off);
        g.place_rift_shrines_in_chunk(absent);
        assert(off.empty()&&!g.locate_rift_shrine(marker->x,marker->z));
        g.set_rift_shrines(true);
    }
    for(int z=min_z;z<=max_z;++z)for(int x=min_x;x<=max_x;++x)for(int y=min_y;y<=max_y;++y){
        if(const auto b=cell(x,y,z)){
            const auto actual=written.at(key(origin+V{x,y,z}));
            assert(actual.type==b->type&&actual.meta==b->meta);
        }
    }
    const V portal=origin+V{portal_x,portal_y,portal_z};
    const auto read=[&](V p)->std::optional<B>{return written.at(key(p)).type;};
    assert(!Portal_Ignition::end_ready(portal,read));
    unsigned opened=0;
    for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z){
        const V p=portal+V{x,0,z};
        if(read(p)==B::End_Portal_Frame){
            written.at(key(p)).type=B::End_Portal_Frame_Filled;
            assert(Portal_Ignition::end_ready(portal,read)==(++opened==8));
        }
    }
    assert(opened==8);
    std::cout<<"Natural ring "<<portal.x<<","<<portal.y<<","<<portal.z
             <<"; exact "<<written.size()<<" cells across "<<chunks.size()<<" sections, flag-off and activation readiness pass; "
             <<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()<<" ms total\n";
}
