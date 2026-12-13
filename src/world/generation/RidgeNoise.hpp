#pragma once
#include <cmath>
#include <cstdint>
namespace oc::noise {
// Prototype. Finite world coordinates whose rotated floors fit int32 with a one-cell margin.
struct RidgeNoise {
    std::uint32_t seed;
    static constexpr float fade(float x) noexcept { return x*x*x*(x*(x*6.f-15.f)+10.f); }
    static constexpr float blend(float x,float y,float t) noexcept { return x+t*(y-x); }
    static constexpr int floor_i(float x) noexcept { const auto i=static_cast<int>(x);return i-(float(i)>x); }
    static constexpr std::uint32_t mix(std::uint32_t x) noexcept {
        x=(x^(x>>16))*0x7feb352du;x=(x^(x>>15))*0x846ca68bu;return x^(x>>16);
    }
    struct Grad {float x,y,z;};
    static constexpr float diag=.7071067811865475f;
    static constexpr Grad gradients2[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},
        {diag,0,diag},{diag,0,-diag},{-diag,0,diag},{-diag,0,-diag}};
    static constexpr float c=.816496580927726f;
    static constexpr Grad gradients3[]={
        {1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},
        {1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},
        {0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1},
        {1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},
        {1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},
        {0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1},
        {c,c,c},{c,c,-c},{c,-c,c},{c,-c,-c},
        {-c,c,c},{-c,c,-c},{-c,-c,c},{-c,-c,-c}};
    static constexpr float g2(std::uint32_t h,float x,float z) noexcept {
        const auto g=gradients2[h>>29];
        return g.x*x+g.z*z;
    }
    static constexpr float g3(std::uint32_t hash,float x,float y,float z) noexcept {
        const auto g=gradients3[hash>>27];
        return g.x*x+g.y*y+g.z*z;
    }
    float noise2(float x,float z) const noexcept {
        const float a=.8f*x-.6f*z,b=.6f*x+.8f*z;
        const auto i=floor_i(a),j=floor_i(b);
        const float dx=a-float(i),dz=b-float(j);
        const auto p=std::uint32_t(i)*0x9e3779b1u,q=std::uint32_t(j)*0x85ebca77u;
        const auto x1=p+0x9e3779b1u,z1=q+0x85ebca77u;
        const float u=fade(dx),v=fade(dz);
        return 1.94f*blend(blend(g2(mix(p^q^seed),dx,dz),g2(mix(x1^q^seed),dx-1.f,dz),u),
                          blend(g2(mix(p^z1^seed),dx,dz-1.f),g2(mix(x1^z1^seed),dx-1.f,dz-1.f),u),v);
    }
    float noise3(float x,float y,float z) const noexcept {
        const float p0=.8f*x-.6f*z,r0=.6f*x+.8f*z;
        const float a=p0,b=.8f*y-.6f*r0,c=.6f*y+.8f*r0;
        const auto i=floor_i(a),j=floor_i(b),k=floor_i(c);
        const float dx=a-float(i),dy=b-float(j),dz=c-float(k);
        const float u=fade(dx),v=fade(dy),w=fade(dz);
        const auto hx=std::uint32_t(i)*0x9e3779b1u,hx1=hx+0x9e3779b1u;
        const auto hy=std::uint32_t(j)*0x85ebca77u,hy1=hy+0x85ebca77u;
        const auto hz=std::uint32_t(k)*0xc2b2ae3du,hz1=hz+0xc2b2ae3du;
        const auto row=[&](std::uint32_t h,float yy,float zz){
            return blend(g3(mix(hx^h^seed),dx,yy,zz),g3(mix(hx1^h^seed),dx-1.f,yy,zz),u);
        };
        return 1.32f*blend(blend(row(hy^hz,dy,dz),row(hy1^hz,dy-1.f,dz),v),
                           blend(row(hy^hz1,dy,dz-1.f),row(hy1^hz1,dy-1.f,dz-1.f),v),w);
    }
};
}
