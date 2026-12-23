#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include "entities/effects/Beacon_Arrow.h"

namespace Beacon_Arrow {
// Simulation owns meshes and pose. The render pass receives only these world-space
// voxel body pieces, never terrain/mob pointers, skins, equipment or weapons.
struct Body {
    static constexpr unsigned cap=20;
    using Part=std::array<glm::vec3,8>;
    std::array<Part,cap> parts{};
    std::uint64_t actor=0;
    unsigned count=0;
    float remaining=0.f;
};
struct Settings {
    static constexpr int max_width=144,max_height=188;
    static constexpr int max_runs=640;
};
namespace detail {
inline float cross(glm::vec2 a,glm::vec2 b,glm::vec2 c) noexcept {
    return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
}
struct Hull {
    std::array<glm::vec2,16> vertices{};
    std::size_t size=0;
};
inline Hull hull(std::array<glm::vec2,8> p) noexcept {
    std::sort(p.begin(),p.end(),[](auto a,auto b){return a.x!=b.x?a.x<b.x:a.y<b.y;});
    Hull h;
    for(const auto v:p){
        while(h.size>1&&cross(h.vertices[h.size-2],h.vertices[h.size-1],v)<=0.f)--h.size;
        h.vertices[h.size++]=v;
    }
    const auto split=h.size+1;
    for(int i=6;i>=0;--i){
        const auto v=p[static_cast<std::size_t>(i)];
        while(h.size>=split&&cross(h.vertices[h.size-2],h.vertices[h.size-1],v)<=0.f)--h.size;
        h.vertices[h.size++]=v;
    }
    if(h.size>1)--h.size;
    return h;
}
}
template<class Run>
unsigned raster(const Body& body,const glm::mat4& vp,glm::vec3 offset,int w,int h,Run&& emit) {
    if(w<=0||h<=0||body.count==0||body.count>Body::cap||!(body.remaining>0.f))return 0;
    std::array<detail::Hull,Body::cap> hulls;
    glm::vec2 lo(1.e8f),hi(-1.e8f);
    for(unsigned n=0;n<body.count;++n){
        std::array<glm::vec2,8> points;
        for(unsigned i=0;i<points.size();++i){
            const auto q=vp*glm::vec4(body.parts[n][i]+offset,1.f);
            if(!(q.w>.22f)||!std::isfinite(q.w))return 0; // no smear through eye plane
            const auto xy=glm::vec2(q)/q.w;
            if(!std::isfinite(xy.x)||!std::isfinite(xy.y)||std::abs(xy.x)>5.f||std::abs(xy.y)>5.f)return 0;
            points[i]={(.5f+.5f*xy.x)*float(w),(.5f-.5f*xy.y)*float(h)};
            lo=glm::min(lo,points[i]); hi=glm::max(hi,points[i]);
        }
        hulls[n]=detail::hull(points);
    }
    const auto span=hi-lo;
    if(span.x<3.f||span.y<4.f||lo.x>=float(w)||lo.y>=float(h)||hi.x<=0.f||hi.y<=0.f)return 0;
    const int step=std::max(1,int(std::ceil(std::max(span.x/float(Settings::max_width-4),
                                                  span.y/float(Settings::max_height-4)))));
    // Close oversized silhouettes would obscure the view, not provide a beacon.
    if(step>3)return 0;
    const int x0=std::max(0,int(std::floor(lo.x))-step),y0=std::max(0,int(std::floor(lo.y))-step);
    constexpr int stride=Settings::max_width;
    const int nx=std::min(stride,(std::min(w,int(std::ceil(hi.x))+step)-x0+step-1)/step);
    const int ny=std::min(Settings::max_height,(std::min(h,int(std::ceil(hi.y))+step)-y0+step-1)/step);
    std::array<bool,stride*Settings::max_height> inside{};
    for(unsigned n=0;n<body.count;++n){
        const auto& part=hulls[n];
        if(part.size<3)continue;
        for(int y=0;y<ny;++y){
            const float sy=float(y0)+(float(y)+.5f)*float(step);
            float first=1.e9f,last=-1.e9f;
            for(std::size_t k=0;k<part.size;++k){
                const auto a=part.vertices[k],b=part.vertices[(k+1)%part.size];
                if((a.y>sy)==(b.y>sy))continue;
                const float x=a.x+(b.x-a.x)*(sy-a.y)/(b.y-a.y);
                first=std::min(first,x); last=std::max(last,x);
            }
            if(first>last)continue;
            const int x1=std::max(0,int(std::ceil((first-float(x0))/float(step)-.5f)));
            const int x2=std::min(nx-1,int(std::floor((last-float(x0))/float(step)-.5f)));
            for(int x=x1;x<=x2;++x)inside[y*stride+x]=true;
        }
    }
    const auto has=[&](int x,int y){return x>=0&&x<nx&&y>=0&&y<ny&&inside[y*stride+x];};
    unsigned runs=0;
    for(int y=0;y<ny;++y)for(int x=0;x<nx;){
        const auto edge=[&](int i){return i<nx&&has(i,y)&&
            (!has(i-1,y)||!has(i+1,y)||!has(i,y-1)||!has(i,y+1));};
        if(!edge(x)){++x;continue;}
        const int first=x++;
        while(edge(x))++x;
        emit(x0+first*step,y0+y*step,(x-first)*step,step);
        if(++runs==unsigned(Settings::max_runs))return runs;
    }
    return runs;
}
}
