#include "world/chunks/Orgasm_Far_Mushroom.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <map>
#include <set>
#include <tuple>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using Point=std::array<int,3>;using Unit=std::tuple<int,int,int,int,uint16_t>;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static size_t shell(int kind){
    std::map<Point,B> cells;
    for(auto [p,b]:Mushroom_Growth::shape({0,0,0},Mushroom_Growth::far_species(kind)))cells[{p.x,p.y,p.z}]=b;
    std::set<Unit> expected,actual;
    for(auto [p,b]:cells)for(int a=0;a<3;++a)for(int sign:{-1,1}){
        auto q=p;q[a]+=sign;if(cells.contains(q))continue;
        q=p;q[a]+=sign>0;
        expected.emplace(q[0],q[1],q[2],sign*(a+1),uint16_t(b));
    }
    const auto& faces=Chunk_Residency::far_mushroom_faces(kind);
    for(const auto& f:faces){
        const int a=std::abs(f.direction)-1,u=(a+1)%3,v=(a+2)%3;
        ck(f.lo[a]==f.hi[a]&&f.hi[u]>f.lo[u]&&f.hi[v]>f.lo[v],"rectangular plane");
        for(int i=f.lo[u];i<f.hi[u];++i)for(int j=f.lo[v];j<f.hi[v];++j){
            Point p=f.lo;p[u]=i;p[v]=j;
            ck(actual.emplace(p[0],p[1],p[2],f.direction,uint16_t(f.material)).second,"no duplicate faces");
        }
    }
    ck(actual==expected&&faces.size()<expected.size(),"greedy exact exposed material faces");
    std::cout<<"kind="<<kind<<" rectangles="<<faces.size()<<" exposed unit faces="<<expected.size()<<'\n';
    return faces.size();
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto red=shell(Mushroom_Growth::far_red),brown=shell(Mushroom_Growth::far_brown);
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Mushroom_Fields);
    int accepted=0,negative=0,r=0,b=0,provisional=0,pendingProof=0;
    std::set<Point> unique;
    auto fd=[](int v){return (v>=0?v:v-31)/32;};
    for(int z=-128;z<128;z+=8)for(int x=-128;x<128;x+=8){
        const auto before=g.generation_region_missing_parts_at(fd(x),fd(z));
        auto site=g.surface_visual_tree(x,z,8);
        ck(before==g.generation_region_missing_parts_at(fd(x),fd(z)),"far sampling does not prepare region");
        pendingProof+=before!=0;
        if(!site)continue;
        // Provisional far query must not enqueue regional preparation.
        // Force real base access here only, for QA, then repeat the visual query.
        const auto initial=*site;
        const auto initialRoot=g.get_block(initial[0],initial[1],initial[2]);
        if(initialRoot!=Mushroom_Growth::mycelium)++provisional;
        site=g.surface_visual_tree(x,z,8);
        if(!site)continue;
        auto [sx,y,sz,k,variant]=*site;
        ck(sx>=x&&sx<x+8&&sz>=z&&sz<z+8&&variant==0&&Mushroom_Growth::far_kind(k),"real in-bounds visual site");
        ck(unique.emplace(Point{sx,y,sz}).second,"no duplicate root");
        ck(g.get_block(sx,y,sz)==Mushroom_Growth::mycelium,"natural root");
        auto plan=Mushroom_Growth::shape({sx,y+1,sz},Mushroom_Growth::far_species(k));
        std::map<Point,std::vector<uint32_t>> section;
        for(auto [pos,t]:plan){
            Point c{fd(pos.x),fd(pos.y),fd(pos.z)};
            if(!section.contains(c)){
                std::vector<uint32_t> ops;Generation_Overlay o(c[0],c[1],c[2],ops);g.place_giant_mushrooms_in_chunk(o);section.emplace(c,std::move(ops));
            }
            const uint32_t op=(uint32_t(pos.y-c[1]*32)<<26)|(uint32_t(pos.z-c[2]*32)<<21)|(uint32_t(pos.x-c[0]*32)<<16)|uint32_t(t);
            const auto& ops=section.at(c);ck(std::find(ops.begin(),ops.end(),op)!=ops.end(),"far site exact generation shape");
        }
        ++accepted;if(sx<0||sz<0)++negative;if(k==Mushroom_Growth::far_red)++r;else ++b;
    }
    ck(accepted>0&&negative>0&&r>0&&b>0&&red>0&&brown>0,"both species and negative coordinates");
    std::cout<<"PASS "<<accepted<<" far anchor shapes, red="<<r<<" brown="<<b<<" negative="<<negative<<" unknown-region checks="<<pendingProof<<" provisional wet/cave rejected="<<provisional<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
