#pragma once
#include "world/crafting/Mushroom_Shape.h"
#include <array>
#include <vector>
namespace Chunk_Residency {
// Both shapes are at most 5x6x5. Greedy exposed faces preserve the exact
// material and integer silhouette; no face is emitted between cap and stem.
struct Far_Mushroom_Face {
    std::array<int,3> lo{},hi{};
    int direction=0;
    Block_Types material=Block_Types::Air;
};
inline std::vector<Far_Mushroom_Face> far_mushroom_shell(Block_Types species){
    using B=Block_Types;
    constexpr std::array<int,3> n{5,6,5},offset{-2,0,-2};
    std::array<B,150> cells{};
    auto index=[](const auto& p){return size_t(p[0]+5*(p[1]+6*p[2]));};
    for(const auto& [p,b]:Mushroom_Growth::shape({0,0,0},species))
        cells[index(std::array<int,3>{p.x+2,p.y,p.z+2})]=b;
    const auto sample=[&](const auto& p){for(int a=0;a<3;++a)if(p[a]<0||p[a]>=n[a])return B::Air;return cells[index(p)];};
    std::vector<Far_Mushroom_Face> faces;
    for(int a=0;a<3;++a){
        const int u=(a+1)%3,v=(a+2)%3,U=n[u],V=n[v];
        std::array<B,30> mask{};
        for(int sign:{-1,1})for(int slice=0;slice<n[a];++slice){
            for(int j=0;j<V;++j)for(int i=0;i<U;++i){
                std::array<int,3> p{};p[a]=slice;p[u]=i;p[v]=j;
                auto m=sample(p);p[a]+=sign;
                mask[j*U+i]=sample(p)==B::Air?m:B::Air;
            }
            for(int j=0;j<V;++j)for(int i=0;i<U;++i){
                const B m=mask[j*U+i];if(m==B::Air)continue;
                int w=1,h=1;
                while(i+w<U&&mask[j*U+i+w]==m)++w;
                for(;j+h<V;++h){bool ok=true;for(int k=0;k<w;++k)ok&=mask[(j+h)*U+i+k]==m;if(!ok)break;}
                for(int y=0;y<h;++y)for(int x=0;x<w;++x)mask[(j+y)*U+i+x]=B::Air;
                Far_Mushroom_Face f{};f.material=m;f.direction=sign*(a+1);
                f.lo[a]=f.hi[a]=offset[a]+slice+(sign>0);
                f.lo[u]=offset[u]+i;f.hi[u]=offset[u]+i+w;
                f.lo[v]=offset[v]+j;f.hi[v]=offset[v]+j+h;
                faces.push_back(f);
            }
        }
    }
    return faces;
}
inline const std::vector<Far_Mushroom_Face>& far_mushroom_faces(int kind){
    static const auto red=far_mushroom_shell(Block_Types::Mushroom);
    static const auto brown=far_mushroom_shell(Block_Types::Brown_Mushroom);
    return kind==Mushroom_Growth::far_red?red:brown;
}
}
