#pragma once
#include "world/chunks/Orgasm_Far_Saved.h"
#include <array>
#include <span>
#include <vector>
#include <stop_token>
namespace Chunk_Residency {
// Conservative dry-ground cuts: baseline is the exact procedural section,
// not an interpolated LOD. Only complete 2x2 groups of actual air above a
// full-cube floor are admitted; non-admitted positions retain prior LOD.
template<class Grid,class Solid>
bool extract_far_cut(const Grid& authored,const Grid& baseline,
        const Visual_Record& record,std::span<const int> terrain,
        Solid solid,Far_Saved_Cut& cut,std::vector<Far_Saved_Face>& faces,
        size_t limit,std::stop_token stop={}){
    constexpr int N=32;
    if(terrain.size()!=N*N)return false;
    using ID=uint16_t;
    std::array<ID,N*N*N> a{},b{};
    authored.unpack(a.data());baseline.unpack(b.data());
    const auto at=[](int x,int y,int z){return (y*N+z)*N+x;};
    std::array<uint8_t,N*N> candidate;candidate.fill(255);
    cut={record.x,record.y,record.z};cut.top.fill(255);faces.clear();
    const auto top=[&](const auto& ids,int x,int z){
        for(int y=N-1;y>=0;--y)if(ids[at(x,y,z)]!=ID(0))return y;
        return -1;
    };
    for(int z=1;z<N-1;++z)for(int x=1;x<N-1;++x){
        if(stop.stop_requested())return false;
        const int i=z*N+x,now=top(a,x,z),old=top(b,x,z),base=record.y*N;
        // Actual floor and original dry terrain surface are within the
        // same section. Never invent a floor below the recorded section.
        if(now<2||old>29||old-now<4||std::abs(base+old-terrain[i])>1)continue;
        if(!solid(a[at(x,now,z)],base+now)||!solid(b[at(x,old,z)],base+old))continue;
        candidate[i]=uint8_t(now);
    }
    for(int z=2;z<N-2;z+=2)for(int x=2;x<N-2;x+=2){
        if(candidate[z*N+x]==255||candidate[z*N+x+1]==255||
           candidate[(z+1)*N+x]==255||candidate[(z+1)*N+x+1]==255)continue;
        for(int dz=0;dz<2;++dz)for(int dx=0;dx<2;++dx)
            cut.top[(z+dz)*N+x+dx]=candidate[(z+dz)*N+x+dx];
    }
    const auto add=[&](int x,int y,int z,int X,int Y,int Z,uint8_t normal,ID material){
        if(faces.size()>=limit)return false;
        faces.push_back({uint8_t(x),uint8_t(y),uint8_t(z),uint8_t(X),uint8_t(Y),uint8_t(Z),normal,uint16_t(material)});
        return true;
    };
    // Exact floors and exposed actual neighbor faces. Normals follow
    // -X,+X,-Y,+Y,-Z,+Z; contiguous Y-runs of a material form one quad.
    constexpr int dx[4]={-1,1,0,0},dz[4]={0,0,-1,1};
    for(int z=2;z<N-2;++z)for(int x=2;x<N-2;++x){
        if(stop.stop_requested())return false;
        int y=cut.top[z*N+x];if(y==255)continue;
        if(!add(x,y+1,z,x+1,y+1,z+1,3,a[at(x,y,z)]))return false;
        for(int d=0;d<4;++d){
            const int nx=x+dx[d],nz=z+dz[d];
            for(int from=y+1;from<N;){
                ID id=a[at(nx,from,nz)];
                if(!solid(id,record.y*N+from)){++from;continue;}
                int end=from+1;
                while(end<N&&a[at(nx,end,nz)]==id)++end;
                bool ok=false;
                if(d==0)ok=add(x,from,z,x,end,z+1,1,id);
                if(d==1)ok=add(x+1,from,z,x+1,end,z+1,0,id);
                if(d==2)ok=add(x,from,z,x+1,end,z,5,id);
                if(d==3)ok=add(x,from,z+1,x+1,end,z+1,4,id);
                if(!ok)return false;
                from=end;
            }
        }
    }
    return true;
}
}
