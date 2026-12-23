#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>
namespace Chunk_Residency {
// Render-only shell of the actual template's leaf occupancy, coarsened to
// rectangular voxels. Face planes have one zero-length axis, with signed
// direction -(axis+1) or +(axis+1). No interior faces or gameplay blocks.
struct Far_Tree_Face {
    std::array<int,3> lo{},hi{};
    int direction=0;
    bool operator==(const Far_Tree_Face&) const=default;
};
inline std::vector<Far_Tree_Face> far_tree_crown_shell(
        std::span<const std::array<int,3>> leaves,int step,size_t faceLimit=96){
    if(leaves.empty()||step<=0||!faceLimit)return {};
    auto min=leaves.front(),max=min;
    for(const auto& b:leaves)for(int a=0;a<3;++a){
        min[a]=std::min(min[a],b[a]);max[a]=std::max(max[a],b[a]);
    }
    std::array<int,3> n{};
    size_t volume=1;
    for(int a=0;a<3;++a){
        const auto span=int64_t(max[a])-min[a]+1;
        if(span>128)return {};
        n[a]=int((span+step-1)/step);volume*=n[a];
    }
    if(volume>8192)return {};
    std::vector<uint8_t> occupied(volume);
    const auto index=[&](const auto& p){return size_t(p[0])+size_t(n[0])*(p[1]+size_t(n[1])*p[2]);};
    for(const auto& b:leaves){
        std::array<int,3> p{};for(int a=0;a<3;++a)p[a]=(b[a]-min[a])/step;
        occupied[index(p)]=1;
    }
    const auto boundary=[&](int axis,int q){return int(std::min(int64_t(max[axis])+1,int64_t(min[axis])+int64_t(q)*step));};
    std::vector<Far_Tree_Face> faces;
    faces.reserve(std::min<size_t>(faceLimit,128));
    for(int a=0;a<3;++a){
        const int u=(a+1)%3,v=(a+2)%3,U=n[u],V=n[v];
        std::vector<uint8_t> mask(size_t(U)*V);
        for(int sign:{-1,1})for(int slice=0;slice<n[a];++slice){
            for(int j=0;j<V;++j)for(int i=0;i<U;++i){
                std::array<int,3> p{};p[a]=slice;p[u]=i;p[v]=j;
                const bool solid=occupied[index(p)];
                p[a]+=sign;
                mask[j*U+i]=solid&&(p[a]<0||p[a]>=n[a]||!occupied[index(p)]);
            }
            for(int j=0;j<V;++j)for(int i=0;i<U;++i)if(mask[j*U+i]){
                int w=1,h=1;
                while(i+w<U&&mask[j*U+i+w])++w;
                while(j+h<V){
                    bool all=true;
                    for(int k=0;k<w;++k)if(!mask[(j+h)*U+i+k]){all=false;break;}
                    if(!all)break;++h;
                }
                for(int y=0;y<h;++y)for(int x=0;x<w;++x)mask[(j+y)*U+i+x]=0;
                if(faces.size()==faceLimit)return {}; // entire crown or original fallback
                Far_Tree_Face f{};
                f.direction=sign*(a+1);
                f.lo[a]=f.hi[a]=boundary(a,slice+(sign>0));
                f.lo[u]=boundary(u,i);f.hi[u]=boundary(u,i+w);
                f.lo[v]=boundary(v,j);f.hi[v]=boundary(v,j+h);
                faces.push_back(f);
            }
        }
    }
    return faces;
}
inline int far_tree_shape_distance(int coarseDistance,int refinedDistance,bool refined) noexcept {
    return refined?refinedDistance:coarseDistance;
}
}
