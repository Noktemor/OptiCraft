#pragma once

#include "world/generation/Gpu_Cave_Data.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

// V9 network producer. Each edge and entrance is addressed by the
// signed 61-block cell that owns it. All interested chunks regenerate
// exactly the same primitive positions, including negative coordinates
// and corners. The FP32 cave mask / roof / water rules are unchanged.
namespace Addressable_Caves {
constexpr int cell=61;
constexpr int margin=128;
struct Point {float x,y,z;};
struct Rect {int x,z,side;};
struct Seed {
    uint64_t s;
    static uint64_t mix(uint64_t x) noexcept {
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;
        x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);
    }
    uint64_t roll() noexcept {s+=0x9e3779b97f4a7c15ull;return mix(s);}
    float unit() noexcept {return float(roll()>>40)*0x1.0p-24f;}
    float range(float a,float b) noexcept {return a+(b-a)*unit();}
};
inline int floorCell(int x) noexcept {return x/cell-(x<0&&x%cell!=0);}
inline uint64_t key(int x,int z,uint32_t seed,uint64_t salt) noexcept {
    return Seed::mix((uint64_t(uint32_t(x))<<32|uint32_t(z))^salt
                ^(uint64_t(seed)*0x9e3779b97f4a7c15ull));
}
inline bool hit(Rect r,float x,float z,float reach) noexcept {
    return !(int(std::floor(x-reach))>r.x+r.side-1||int(std::ceil(x+reach))<r.x||
             int(std::floor(z-reach))>r.z+r.side-1||int(std::ceil(z+reach))<r.z);
}
inline bool edge_hits(Rect r,Point a,Point b,float margin) noexcept {
    return !(std::min(a.x,b.x)-margin>float(r.x+r.side-1)||std::max(a.x,b.x)+margin<float(r.x)||
             std::min(a.z,b.z)-margin>float(r.z+r.side-1)||std::max(a.z,b.z)+margin<float(r.z));
}
inline void stamp(std::vector<Gpu_Cave_Dispatch::Stamp>& out,Rect r,Point p,
                  float radius,float vertical,uint32_t type) {
    if(hit(r,p.x,p.z,radius))out.push_back({p.x,p.y,p.z,radius,vertical,type,0,0});
}
template<class Height,bool OpeningsOnly=false> class Builder {
    static constexpr int dimension=7;
    uint32_t seed_;
    Rect rect_;
    const Height& height_;
    std::vector<Gpu_Cave_Dispatch::Stamp>& out_;
    int x0_=0,z0_=0;
    struct Coord{Point p{}; bool horizontal=false,vertical=false;};
    std::array<std::array<Coord,dimension*dimension>,2> nodes_{};
    Point node(int x,int z,int stratum,bool full){
        auto& n=nodes_[stratum][size_t(z-z0_)*dimension+x-x0_];
        if(n.vertical||(n.horizontal&&!full))return n.p;
        Seed s{key(x,z,seed_,stratum==0?0x317642dde48844f7ull:0x8a8d77d5fa23e221ull)};
        n.p.x=float(int64_t(x)*cell+cell/2)+s.range(-16,16);
        n.p.z=float(int64_t(z)*cell+cell/2)+s.range(-16,16);
        n.horizontal=true;
        if(!full)return n.p;
        const float h=float(height_(int(std::floor(n.p.x)),int(std::floor(n.p.z))));
        n.p.y=stratum==0?std::clamp(s.range(-32,44)+std::clamp((h-70.f)*.18f,-9.f,23.f),-44.f,std::min(93.f,std::max(-44.f,h-9.f)))
                         :std::clamp(s.range(-55,-39),-55.f,std::min(-39.f,std::max(-55.f,h-12.f)));
        n.vertical=true;return n.p;
    }
    // A curved continuous edge, with overlap between stamps even on steep
    // pieces. The first/end coordinates are exactly the shared lattice nodes.
    void walk(Point a,Point b,Seed& s,float base,bool shaft,bool room) {
        const float dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z;
        const float h2=dx*dx+dz*dz,d=std::sqrt(h2+dy*dy);
        const float inv=h2>1.f?1.f/std::sqrt(h2):0.f;
        const float nx=-dz*inv,nz=dx*inv;
        const float b1=s.range(-16.f,16.f),b2=s.range(-11.f,11.f);
        const float dy1=shaft?0.f:s.range(-7.f,7.f);
        const float twist=s.range(-.7f,.7f);
        const int steps=std::max(2,int(std::ceil((d+std::abs(b1)*2.f+std::abs(b2)+std::abs(dy1))/2.2f)));
        for(int i=0;i<=steps;++i){
            const float t=float(i)/float(steps),wing=4.f*t*(1.f-t);
            const float bend=wing*(b1+b2*(2.f*t-1.f));
            Point p{a.x+t*dx+nx*bend,a.y+t*dy+dy1*wing,a.z+t*dz+nz*bend};
            // Re-normalize the endpoints in FP32; all incident edges meet.
            if(i==0)p=a;else if(i==steps)p=b;
            const float radius=base+wing*twist;
            const bool open=shaft && (b.y-p.y<=10.f);
            constexpr auto network=Gpu_Cave_Dispatch::Network;
            constexpr auto opening=Gpu_Cave_Dispatch::Shaft;
            if constexpr(OpeningsOnly){
                if(open)stamp(out_,rect_,p,radius,radius*.91f,opening);
            }else{
                stamp(out_,rect_,p,radius,shaft?radius*.91f:radius*.82f,open?opening:network);
                if(room&&i==steps/2)stamp(out_,rect_,p,radius+3.5f,(radius+3.5f)*.64f,network);
            }
        }
    }
    void join(int x,int z,int ex,int ez,int stratum,Seed rng,float base,bool room) {
        auto a=node(x,z,stratum,false),b=node(x+ex,z+ez,stratum,false);
        if(!edge_hits(rect_,a,b,32.f))return;
        a=node(x,z,stratum,true);b=node(x+ex,z+ez,stratum,true);
        walk(a,b,rng,base,false,room);
    }
    void gallery(int x,int z,int stratum,Seed s) {
        const auto a=node(x,z,stratum,false);
        const float dx=s.range(-44.f,44.f),dz=s.range(-44.f,44.f);
        if(dx*dx+dz*dz<256.f)return;
        Point b{a.x+dx,0,a.z+dz};
        if(!edge_hits(rect_,a,b,32.f))return;
        const auto junction=node(x,z,stratum,true);
        const float surface=float(height_(int(std::floor(b.x)),int(std::floor(b.z))));
        b.y=std::clamp(junction.y+s.range(-16.f,13.f),-56.f,
            std::min(88.f,std::max(-56.f,surface-8.f)));
        walk(junction,b,s,3.55f,false,true);
    }
    void entrance(int x,int z,Seed s) {
        const auto a=node(x,z,0,false);
        Point b{a.x+s.range(-34.f,34.f),0,a.z+s.range(-34.f,34.f)};
        if(!edge_hits(rect_,a,b,34.f))return;
        const int h=height_(int(std::floor(b.x)),int(std::floor(b.z)));
        if(h<-35||h>130)return;
        b.y=float(h)+.5f;
        const auto junction=node(x,z,0,true);
        walk(junction,b,s,3.1f,true,false);
    }
public:
    Builder(uint32_t seed,Rect r,const Height& height,std::vector<Gpu_Cave_Dispatch::Stamp>& out)
        :seed_(seed),rect_(r),height_(height),out_(out){}
    void generate(){
        // The largest source offset (diagonal neighbour + jitter + bend +
        // chamber radius) fits this cell envelope. Clip addresses, never
        // mutate a shared edge's random state based on the observing tile.
        x0_=floorCell(rect_.x-margin);z0_=floorCell(rect_.z-margin);
        const int xmax=floorCell(rect_.x+rect_.side-1+margin);
        const int zmax=floorCell(rect_.z+rect_.side-1+margin);
        for(int z=z0_;z<=zmax;++z)for(int x=x0_;x<=xmax;++x){
            const auto a0=node(x,z,0,false);
            Seed s{key(x,z,seed_,0x774bfabcd34a0af9ull)};
            const auto choose=s.roll();
            if constexpr(!OpeningsOnly){
            // Two staggered tiers, irregular cross-joins, a subset of
            // diagonal galleries and occasional wide rooms.
            if((choose&255u)<221u)join(x,z,1,0,0,s,4.4f,((choose>>11)&3u)==0);
            if(((choose>>8)&255u)<217u)join(x,z,0,1,0,Seed{Seed::mix(choose+7u)},4.15f,((choose>>13)&7u)==0);
            if(((choose>>16)&255u)<49u)join(x,z,1,1,0,Seed{Seed::mix(choose+9u)},3.85f,true);
            if(((choose>>24)&255u)<171u)join(x,z,1,0,1,Seed{Seed::mix(choose+71u)},3.75f,false);
            if(((choose>>32)&255u)<167u)join(x,z,0,1,1,Seed{Seed::mix(choose+73u)},3.75f,((choose>>40)&7u)==1);
            const auto a1=node(x,z,1,false);
            if(((choose>>52)&7u)<3u&&edge_hits(rect_,a0,a1,34.f)){
                Seed r{Seed::mix(choose+11u)};
                walk(node(x,z,1,true),node(x,z,0,true),r,3.2f,false,false);
            }
            if(((choose>>44)&255u)<115u)gallery(x,z,0,Seed{Seed::mix(choose+1123u)});
            }
            if(((choose>>48)&255u)<243u)entrance(x,z,Seed{Seed::mix(choose+121u)});
            if(((choose>>56)&255u)<115u)entrance(x,z,Seed{Seed::mix(choose+486u)});
        }
    }
};
template<class Height>
void append(std::vector<Gpu_Cave_Dispatch::Stamp>& out,Rect r,uint32_t seed,const Height& height) {
    // This producer is bound to the canonical 32-column horizontal tile.
    if(r.side!=32)throw std::invalid_argument("Addressable cave tile");
    Builder<Height>(seed,r,height,out).generate();
}
// Same signed owner addresses and FP32 shaft primitives, but do not
// create underground network, room, gallery or sealed-region primitives.
template<class Height>
void append_entrances(std::vector<Gpu_Cave_Dispatch::Stamp>& out,Rect r,uint32_t seed,const Height& height) {
    if(r.side!=32)throw std::invalid_argument("Addressable cave tile");
    Builder<Height,true>(seed,r,height,out).generate();
}
} // namespace Addressable_Caves
