#include "world/chunks/Orgasm_Far_Ice_Spire.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/blocks/Packed_Ice.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <map>
#include <set>
#include <tuple>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using Point=std::array<int,3>;using Unit=std::tuple<int,int,int,int>;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    size_t rectangles=0,units=0;
    for(unsigned variant=0;variant<16;++variant){
        std::set<Point> cells;
        for(auto p:Ice_Spire::shape({0,0,0},uint8_t(variant)))cells.insert({p.x,p.y,p.z});
        std::set<Unit> expected,actual;
        for(auto p:cells)for(int a=0;a<3;++a)for(int sign:{-1,1}){
            auto q=p;q[a]+=sign;if(cells.contains(q))continue;q=p;q[a]+=sign>0;expected.emplace(q[0],q[1],q[2],sign*(a+1));
        }
        const auto& faces=Chunk_Residency::far_ice_spire_faces(uint8_t(variant));
        for(const auto& f:faces){
            const int a=std::abs(f.direction)-1,u=(a+1)%3,v=(a+2)%3;
            ck(f.lo[a]==f.hi[a]&&f.hi[u]>f.lo[u]&&f.hi[v]>f.lo[v],"rectangular face");
            for(int i=f.lo[u];i<f.hi[u];++i)for(int j=f.lo[v];j<f.hi[v];++j){
                auto p=f.lo;p[u]=i;p[v]=j;ck(actual.emplace(p[0],p[1],p[2],f.direction).second,"no duplicate faces");
            }
        }
        ck(actual==expected&&faces.size()<expected.size(),"all exact exterior unit faces");
        rectangles+=faces.size();units+=expected.size();
    }
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Ice_Fields);
    int sites=0,negative=0,unknown=0,rejected=0;std::set<int> variants;
    auto fd=[](int v){return (v>=0?v:v-31)/32;};
    for(int z=-128;z<128;z+=8)for(int x=-128;x<128;x+=8){
        const auto pending=g.generation_region_missing_parts_at(fd(x),fd(z));
        auto site=g.surface_visual_tree(x,z,8);
        ck(pending==g.generation_region_missing_parts_at(fd(x),fd(z)),"no synchronous regional build");
        unknown+=pending!=0;if(!site)continue;
        auto [sx,y,sz,kind,variant]=*site;
        ck(kind==Ice_Spire::far_kind&&sx>=x&&sx<x+8&&sz>=z&&sz<z+8&&variant>=0&&variant<16,"valid far anchor");
        // Only test fixture requests the real base. Runtime far path must use
        // ready evidence or stay provisional without generating the region.
        for(auto q:Ice_Spire::shape({sx,y+1,sz},uint8_t(variant)))if(q.y==y+1)(void)g.get_block(q.x,y,q.z);
        site=g.surface_visual_tree(x,z,8);
        if(!site){++rejected;continue;}
        ck((*site)[0]==sx&&(*site)[2]==sz,"same globally aligned site");
        std::map<Point,std::vector<uint32_t>> sections;
        for(auto q:Ice_Spire::shape({sx,y+1,sz},uint8_t(variant))){
            Point c{fd(q.x),fd(q.y),fd(q.z)};
            if(!sections.contains(c)){std::vector<uint32_t> ops;Generation_Overlay o(c[0],c[1],c[2],ops);g.place_ice_spires_in_chunk(o);sections.emplace(c,std::move(ops));}
            const uint32_t op=(uint32_t(q.y-c[1]*32)<<26)|(uint32_t(q.z-c[2]*32)<<21)|(uint32_t(q.x-c[0]*32)<<16)|uint32_t(Packed_Ice::block);
            const auto& ops=sections.at(c);ck(std::find(ops.begin(),ops.end(),op)!=ops.end(),"far site exact shape");
        }
        ++sites;negative+=sx<0||sz<0;variants.insert(variant);
    }
    ck(sites>0&&negative>0&&variants.size()>3,"natural diverse far forms");
    std::cout<<"PASS 16 shell variants "<<rectangles<<" rectangles / "<<units<<" exposed unit faces; "<<sites
             <<" exact sites, negative "<<negative<<" variants "<<variants.size()<<" pending probes "<<unknown<<" rejected "<<rejected<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
