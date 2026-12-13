#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#include "world/generation/Tree_Generator.h"

// Offline art: the CPU and Vulkan world generators use the same baked voxels.
namespace Tree_Silhouette {
using B=Block_Types;
struct P {
    int x,y,z;
    auto operator<=>(const P&) const=default;
    P operator+(P p)const{return {x+p.x,y+p.y,z+p.z};}
};
inline constexpr std::array directions{P{1,0,0},P{1,0,1},P{0,0,1},P{-1,0,1},
    P{-1,0,0},P{-1,0,-1},P{0,0,-1},P{1,0,-1}};
inline constexpr std::array adjacent{P{1,0,0},P{-1,0,0},P{0,1,0},P{0,-1,0},P{0,0,1},P{0,0,-1}};
struct Species { B wood,leaves; int radius; };
inline constexpr std::array species{
    Species{B::Oak_Log,B::Oak_Leaf,7},Species{B::Palm_Log,B::Palm_Leaves,7},
    Species{B::Acacia_Log,B::Acacia_Leaves,6},Species{B::Birch_Log,B::Birch_Leaves,6},
    Species{B::Spruce_Log,B::Spruce_Leaves,5},Species{B::Jungle_Log,B::Jungle_Leaves,5},
    Species{B::Slimewood_Log,B::Slimewood_Leaves,7},Species{B::Beech_Log,B::Beech_Leaves,6},
    Species{B::Redwood_Log,B::Redwood_Leaves,10},Species{B::Mangrove_Log,B::Mangrove_Leaves,5},
    Species{B::Willow_Log,B::Willow_Leaves,7},Species{B::Skywood_Log,B::Skywood_Leaves,7},
    Species{B::Glowwood_Log,B::Glowwood_Leaves,5},Species{B::Baobab_Log,B::Baobab_Leaves,4},
    Species{B::Cherry_Log,B::Cherry_Leaves,9},Species{B::Aspen_Log,B::Aspen_Leaves,8}};
class Sculpt {
    const Species s;
    Fast_Rng& rng;
public:
    std::map<P,B> solid, canopy;
    Sculpt(Tree_Type id,Fast_Rng& r):s(species[static_cast<unsigned>(id)]),rng(r){}
    int range(int a,int b){return a+int(rng()%uint64_t(b-a+1));}
    P dir(int d)const{return directions[d&7];}
    bool inside(P p)const{return std::max(std::abs(p.x),std::abs(p.z))<=s.radius;}
    void wood(P p,B id=B::Air){if(inside(p)){if(id==B::Air)solid[p]=s.wood;else solid.try_emplace(p,id);}}
    void leaf(P p,B id=B::Air){if(inside(p))canopy[p]=id==B::Air?s.leaves:id;}
    // A lattice walk with shared faces, including diagonal branches and bends.
    void line(P a,P b,bool twig=false,B type=B::Air){
        const auto put=[&](P p){if(twig)leaf(p,type);else wood(p,type);};
        const P start=a;
        const int dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z;
        const int n=std::max({std::abs(dx),std::abs(dy),std::abs(dz),1});
        const auto lerp=[&](int delta,int i){return (delta*i+(delta>=0?n/2:-n/2))/n;};
        put(a);
        for(int i=1;i<=n;++i){
            const P target{start.x+lerp(dx,i),start.y+lerp(dy,i),start.z+lerp(dz,i)};
            if(target.y!=a.y){a.y=target.y;put(a);}
            if(target.x!=a.x){a.x=target.x;put(a);}
            if(target.z!=a.z){a.z=target.z;put(a);}
        }
    }
    std::vector<P> trunk(int h,int heading,int bend=0,int wide=0){
        std::vector<P> p(h+1);
        P d=dir(heading);
        for(int y=1;y<=h;++y){
            p[y]={0,y,0};
            const int b=bend*((y>=h*2/3)+(y>=h-1&&bend>0&&h>=11));
            p[y].x=d.x*b;
            p[y].z=d.z*b;
            line(y==1?p[y]:p[y-1],p[y]);
            if(wide&&y<=h*3/4){
                wood(p[y]+P{1,0,0});wood(p[y]+P{0,0,1});wood(p[y]+P{1,0,1});
            }
        }
        return p;
    }
    P branch(P a,int heading,int length,int rise){
        const auto d=dir(heading);P q{a.x+d.x*length,a.y+rise,a.z+d.z*length};
        line(a,q);return q;
    }
    void lobe(P p,int ax,int ay,int az,int ragged=21){
        const int xx=ax*ax,yy=ay*ay,zz=az*az,limit=xx*yy*zz;
        for(int dy=-ay;dy<=ay;++dy)for(int dz=-az;dz<=az;++dz)for(int dx=-ax;dx<=ax;++dx){
            const int v=(dx*dx*yy+dy*dy*xx)*zz+dz*dz*xx*yy;
            if(v>limit || (v*8>limit*5&&range(0,99)<ragged))continue;
            leaf(p+P{dx,dy,dz});
        }
    }
    void skirt(int y,P center,int radius,int phase){
        for(int z=-radius;z<=radius;++z)for(int x=-radius;x<=radius;++x){
            const int r2=x*x+z*z;
            if(r2>radius*radius+1)continue;
            const bool edge=r2>(radius-1)*(radius-1);
            if(edge&&radius>1&&((x+2*z+phase+64)%6==0||range(0,99)<18))continue;
            leaf(center+P{x,y-center.y,z});
        }
    }
    // The standard visual grammar is a blocky cap: broad middle, uneven
    // clipped corners, short shoulder and a distinct 2-3 block-wide crest.
    // It is authored parametrically, not read from another game's templates.
    void crown_layers(P top,int radius,int depth,int heading,int oval=0){
        const auto wind=dir(heading);
        const int skew=range(0,1);
        for(int j=0;j<depth;++j){
            const int ry=top.y-j;
            const int r=j==0?std::max(1,radius-1):
                j==depth-1?std::max(1,radius-(depth>=4&&range(0,1))):radius;
            const int rz=std::max(1,r+oval);
            const int cx=top.x+(j==1&&skew?wind.x:0);
            const int cz=top.z+(j==1&&skew?wind.z:0);
            for(int z=-rz;z<=rz;++z)for(int x=-r;x<=r;++x){
                if(std::abs(x)==r&&std::abs(z)==rz){
                    if(j==0||range(0,99)<77)continue;
                }else if((std::abs(x)==r||std::abs(z)==rz)&&j>1&&range(0,99)<12)continue;
                leaf({cx+x,ry,cz+z});
            }
        }
    }
    // Radial envelope with angle-dependent branch tips. Every height has a
    // connected core; the outline tapers continuously instead of stacking
    // unrelated disks. Integer distance tests make the bake reproducible.
    void evergreen(int start,int top,int spread,int heading){
        constexpr int unit=16;
        const int span=top-start;
        std::array<int,8> length{};
        for(auto& d:length)d=range(-3,4);
        const auto lean=dir(heading)+dir(heading+1);
        for(int y=start;y<=top;++y){
            const int above=top-y,fromBase=y-start;
            if(above==0){leaf({0,y,0});continue;}
            // Broad skirt directly above the trunk; never contract into a
            // round lower half. Each later flare is weaker than the base.
            const int radius=std::max(unit,unit/2+(spread*unit-unit/2)*above/span);
            const int tier=(fromBase+heading)%3;
            const int bend=fromBase>2&&above>2?std::min(7,above*2):0;
            const int extent=(radius+unit-1)/unit+1;
            for(int z=-extent;z<=extent;++z)for(int x=-extent;x<=extent;++x){
                const int sx=x*unit-lean.x*bend/2,sz=z*unit-lean.z*bend/2;
                const int side=(sx<0?4:0)+(sz<0?2:0)+(std::abs(sz)>std::abs(sx));
                const int twig=above>2?length[(side+heading)&7]+(tier==1?3:tier==2?-3:0):0;
                const int local=std::min(spread*unit+4,radius+twig);
                const int dist=sx*sx+sz*sz;
                if(dist>local*local)continue;
                if(above>2&&fromBase>0&&dist>(local-6)*(local-6)&&dist>unit*unit&&range(0,99)<14)continue;
                leaf({x,y,z});
            }
        }
    }
    void trails(P p,int length,B type=B::Air){
        for(int i=0;i<length;++i)leaf(p+P{0,-i,0},type);
    }
    void emit(const Tree_Generator::Block_Setter& out){
        // Remove detached edge scraps after clipping/ragged cuts. Grow only
        // from actual wood, so fronds, roots and canopy are one object.
        for(const auto& [p,id]:solid)canopy.erase(p);
        std::vector<P> visit;
        std::set<P> seen;
        for(const auto& [p,id]:solid)for(P a:adjacent)
            if(canopy.contains(p+a)&&seen.insert(p+a).second)visit.push_back(p+a);
        for(size_t i=0;i<visit.size();++i)for(P a:adjacent){
            const P p=visit[i]+a;
            if(canopy.contains(p)&&seen.insert(p).second)visit.push_back(p);
        }
        for(P p:seen)out(p.x,p.y,p.z,canopy.at(p));
        for(const auto& [p,id]:solid)out(p.x,p.y,p.z,id);
    }
};
inline void build(Tree_Type type,const Tree_Generator::Block_Setter& put,Fast_Rng& rng){
    Sculpt t(type,rng);
    const int angle=t.range(0,7), drift=t.range(0,7);
    const auto crown=[&](auto& p,int d,int len,int rise,int r,int tall){
        const auto q=t.branch(p,d,len,rise);t.lobe(q+P{0,1,0},r,tall,r);return q;
    };
    switch(type){
    case Tree_Type::Oak: {
        // Ordinary oak: short stem and one readable, compact block crown.
        // A minority of taller trees fork to add some variation to a forest.
        const bool fork=t.range(0,9)>=7;
        const int h=fork?t.range(7,10):t.range(4,6);
        auto p=t.trunk(h,drift,0);
        t.crown_layers(p[h]+P{0,1,0},fork?3:2,std::min(h-1,t.range(4,5)),angle);
        if(fork){
            const auto q=t.branch(p[h-2],angle,2,t.range(0,1));
            t.crown_layers(q+P{0,2,0},2,3,angle+2,0);
        }break;
    }
    case Tree_Type::Palm: { // A curved stem with arching feathered fronds.
        const int h=t.range(8,12);auto p=t.trunk(h,drift,1);
        const P tip=p[h]+P{0,1,0};t.leaf(tip);
        for(int i=0;i<7;++i){
            const auto d=t.dir(angle+i);const int n=t.range(3,5);
            const P shoulder=tip+P{2*d.x,1,2*d.z},end=tip+P{n*d.x,-t.range(0,2),n*d.z};
            t.line(tip,shoulder,true);t.line(shoulder,end,true);
            const P blade=t.dir(angle+i+2);
            t.leaf(shoulder+blade);if(i%2==0)t.leaf(shoulder+P{-blade.x,0,-blade.z});
        }break;
    }
    case Tree_Type::Acacia: {
        const int h=t.range(5,7);auto p=t.trunk(h,angle,1);
        const auto lead=t.branch(p[h-1],angle,2,1);
        t.crown_layers(lead+P{0,1,0},3,2,angle,-1);
        const auto spare=t.branch(p[h-2],angle+3,2,t.range(0,1));
        t.crown_layers(spare+P{0,1,0},2,2,angle+3,0);
        t.crown_layers(p[h]+P{0,1,0},2,2,angle+1,0);break;
    }
    case Tree_Type::Birch: {
        // Distinct from oak through its taller exposed stem, narrow crown,
        // and a little offset on the upper shoulder, not satellite puffs.
        const int h=t.range(6,10);auto p=t.trunk(h,drift,0);
        const auto d=t.dir(angle);
        t.crown_layers(p[h]+P{0,1,0},2,t.range(4,5),angle,0);
        if(t.range(0,2)==0)t.lobe(p[h-1]+d,1,1,1,14);
        break;
    }
    case Tree_Type::Spruce: {
        // Short spruce silhouettes with dense tapering needles; keep the
        // separate huge old-growth trees on their existing routes.
        const bool slender=t.range(0,3)==0;
        const int h=slender?t.range(12,14):t.range(10,12);
        const int bare=slender?t.range(4,5):t.range(3,4);
        t.trunk(h,drift,0);
        t.evergreen(bare,h+1,slender?2:3,angle);break;
    }
    case Tree_Type::Jungle: {
        const bool big=t.range(0,4)==0;
        const int h=big?t.range(13,15):t.range(8,12);
        auto p=t.trunk(h,drift,0,big?1:0);
        t.crown_layers(p[h]+P{0,2,0},big?3:2,big?4:3,angle,0);
        if(big){
            for(int i=0;i<2;++i){
                const P q=t.branch(p[h-4+i],angle+i*3,2,1);
                t.crown_layers(q+P{0,2,0},2,3,angle+i*3,0);
            }
        }else if(t.range(0,2)==0){
            const P q=t.branch(p[h-3],angle+2,1,1);
            t.crown_layers(q+P{0,2,0},2,2,angle+2,-1);
        }
        break;
    }
    case Tree_Type::Slimewood: { // Low gnarled arches carrying drooping jelly clumps.
        const int h=t.range(4,5);auto p=t.trunk(h,drift,1);
        for(int i=0;i<4;++i){
            const P q=t.branch(p[h-i%2],angle+i*2,t.range(2,3),i%2);
            t.lobe(q+P{0,1,0},t.range(2,3),1,2);
            t.trails(q+P{1,1,0},t.range(3,5));t.trails(q+P{0,1,1},t.range(2,4));
        }t.lobe(p[h]+P{0,1,0},2,2,2);break;
    }
    case Tree_Type::Beech: { // High dome with smooth bark visible around a fork.
        const int h=t.range(8,12);auto p=t.trunk(h,drift,t.range(0,1));
        for(int i=0;i<3;++i)crown(p[h-3+i],angle+i*3,2,1,2+(i==1),2);
        t.lobe(p[h]+P{0,1,0},2,2,3);break;
    }
    case Tree_Type::Redwood: {
        const int h=t.range(23,29);auto p=t.trunk(h,drift,0,1);
        for(int i=0,y=h/2;y<h-4;y+=t.range(2,4),++i){
            const P q=t.branch(p[y],angle+i*3,t.range(2,4),1);
            t.lobe(q+P{0,1,0},3,2,3,28);
            if(i%2==0)t.lobe(p[y]+P{0,1,0},2,2,2,22);
        }
        const P upper=t.branch(p[h-6],angle+4,2,3);
        t.lobe(upper+P{0,1,0},3,3,3,21);
        t.lobe(p[h-3],3,4,3,18);
        t.lobe(p[h]+P{0,1,0},2,2,2,19);break;
    }
    case Tree_Type::Mangrove: {
        const int h=t.range(6,9);auto p=t.trunk(h,drift,0);
        for(int i=0;i<4;++i){
            const auto d=t.dir(angle+i*2);const int reach=t.range(2,3);
            t.line(p[3],P{d.x*2,1,d.z*2},false,B::Mangrove_Root);
            t.line(P{d.x*2,1,d.z*2},P{d.x*reach,0,d.z*reach},false,B::Mangrove_Root);
        }
        t.crown_layers(p[h]+P{0,1,0},3,4,angle,-1);
        const P b=t.branch(p[h-2],angle+2,2,1);
        t.crown_layers(b+P{0,2,0},2,3,angle+1,0);break;
    }
    case Tree_Type::Willow: {
        const int h=t.range(6,8);auto p=t.trunk(h,drift,1);
        for(int i=0;i<4;++i){
            const int heading=angle+i*2;
            const P q=t.branch(p[h-2+i%2],heading,t.range(2,3),1);
            t.lobe(q+P{0,1,0},2,2,2,21);
            const auto d=t.dir(heading);
            t.trails(q+P{d.x,1,d.z},t.range(3,6));
            if(i%2==0)t.trails(q+P{-d.z,1,d.x},t.range(3,5));
        }
        t.lobe(p[h]+P{0,1,0},3,2,3,19);break;
    }
    case Tree_Type::Skywood: {
        const int h=t.range(8,11);auto p=t.trunk(h,drift,1);
        for(int i=0;i<3;++i){
            const auto q=crown(p[h-3+i],angle+i*3,t.range(1,2),1+i%2,2,2);
            const auto d=t.dir(angle+i*3);
            t.trails(q+d,t.range(2,4),B::Sky_Vine);
        }
        t.lobe(p[h]+P{0,1,0},3,2,3,21);break;
    }
    case Tree_Type::Glowwood: { // Luminous buds on an upward spiral of staggered arms.
        const int h=t.range(15,20);auto p=t.trunk(h,drift,0);
        for(int i=0,y=4;y<h;y+=3,++i){
            const auto q=t.branch(p[y],angle+i*3,t.range(2,3),1);
            t.lobe(q+P{0,1,0},2,1,2);
            t.leaf(q+P{0,2,0},B::Glow_Bloom);
            t.trails(q+P{1,0,0},2);t.leaf(q+P{1,-2,0},B::Glow_Berry);
        }t.lobe(p[h]+P{0,1,0},2,2,2);break;
    }
    case Tree_Type::Baobab: { // Barrel-like lower trunk, bare knuckles, short flat domes.
        const int h=t.range(7,9);auto p=t.trunk(h,drift,0,1);
        for(int y=1;y<=h-2;++y)for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x)
            if(y<=h/2||!x||!z)t.wood({x,y,z});
        for(int i=0;i<3;++i){
            P q=t.branch(p[h-2],angle+i*3,2,t.range(1,2));
            t.lobe(q+P{0,1,0},2,1,2,30);
        }t.lobe(p[h]+P{0,1,0},2,1,2);break;
    }
    case Tree_Type::Cherry: {
        const int h=t.range(7,9);auto p=t.trunk(h,drift,1);
        // Flat overlapping blossom fans with two visible ascending branches.
        for(int i=0;i<2;++i){
            P q=t.branch(p[h-3+i],angle+i*3,t.range(2,3),i+1);
            t.crown_layers(q+P{0,2,0},3,3,angle+i,-1);
            const auto d=t.dir(angle+i*3+1);
            t.lobe(q+d,2,1,2,25);
        }
        t.crown_layers(p[h]+P{0,2,0},3,3,angle+2,0);break;
    }
    case Tree_Type::Aspen: {
        const int h=t.range(11,16);auto p=t.trunk(h,drift,0);
        for(int i=0;i<3;++i){
            const P q=t.branch(p[h-2-i*2],angle+i*3,1+(i==2),1);
            t.lobe(q+P{0,1,0},2,2,2,26);
        }
        t.lobe(p[h-2],2,4,2,16);
        t.lobe(p[h]+t.dir(angle)+P{0,1,0},2,2,2,25);break;
    }
    }
    t.emit(put);
}
}
