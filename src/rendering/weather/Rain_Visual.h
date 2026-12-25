#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace Rain_Visual {
struct Floor {int height{};bool solid{};bool snow{};};
struct Column {
    int x{}, z{}, floor{}, top{};
    bool solid{};
    bool snow{};
};
constexpr int side=9;
constexpr int span=side*side;
constexpr int sample_budget=6;
constexpr int drops_per_column=14;
constexpr int max_drops=span*drops_per_column;

// Simulation-owner sampler. Entries belong to world coordinates, not to the
// player. Refresh at most the fixed budget once per simulation tick.
class Capture {
    struct Entry {
        int x{},z{},band{};
        std::optional<Floor> floor{};
    };
    std::array<Entry,span> cache_{};
    uint64_t world_=0,last_tick_=0;
    int cursor_=0;
    bool valid_=false;
    glm::ivec3 last_origin_{0};
    static constexpr int slot(int grid){return (grid%side+side)%side;}
public:
    template<class Sample>
    void update(bool enabled,glm::vec3 eye,uint64_t identity,uint64_t tick,Sample&& sample,std::vector<Column>& output){
        output.clear();
        if(!enabled){valid_=false;return;}
        const int gx=int(std::floor(double(eye.x)*.5)),gz=int(std::floor(double(eye.z)*.5));
        const int band=int(std::floor(double(eye.y)*.25))*4;
        const glm::ivec3 origin(gx,band,gz);
        if(!valid_||identity!=world_||tick<last_tick_){
            cache_={};cursor_=0;valid_=true;world_=identity;
            last_tick_=tick==0?UINT64_MAX:tick-1;
        }
        // A new center is sampled immediately, but never repeat the batch on
        // every render frame when Game shares its world and graphics owner.
        if(tick!=last_tick_||origin!=last_origin_){
            if(last_origin_!=origin &&
                (std::abs(last_origin_.x-gx)>=side || std::abs(last_origin_.z-gz)>=side || last_origin_.y!=band))
                cursor_=0;
            for(int i=0;i<sample_budget;++i){
                // 29 is coprime to 81: spread the first samples across the patch.
                const int j=cursor_*29%span;
                cursor_=(cursor_+1)%span;
                const int ix=gx+j%side-side/2,iz=gz+j/side-side/2;
                auto& entry=cache_[slot(ix)+slot(iz)*side];
                entry={2*ix,2*iz,band,sample(2*ix,2*iz,band-10,band+13)};
            }
            last_tick_=tick;
            last_origin_=origin;
        }
        for(int dz=-side/2;dz<=side/2;++dz) for(int dx=-side/2;dx<=side/2;++dx){
            const int ix=gx+dx,iz=gz+dz;
            const auto& c=cache_[slot(ix)+slot(iz)*side];
            if(c.x==ix*2&&c.z==iz*2&&c.band==band&&c.floor&&c.floor->height<band+12)
                output.push_back({c.x,c.z,c.floor->height,band+13,c.floor->solid,c.floor->snow});
        }
    }
};
inline uint32_t hash(uint32_t v) noexcept {
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
inline float unit(uint32_t v) noexcept {return float(hash(v)&65535u)/65536.0f;}

struct Drop {glm::vec3 bottom,top;float width,alpha;bool snow{};};
struct Splash {glm::vec3 center;float age,angle,alpha;};

template<class Emit,class Impact>
void weather(const std::vector<Column>& columns,glm::vec3 eye,double time,float daylight,Emit&& emit,Impact&& impact){
    constexpr float impact_time=.145f;
    for(const Column& c:columns){
        const glm::vec2 p(float(c.x)+.5f,float(c.z)+.5f);
        const glm::vec2 dx=p-glm::vec2(eye.x,eye.z);
        const float d2=glm::dot(dx,dx);
        if(d2>145.f || c.top<=c.floor)continue;
        const uint32_t seed=hash(uint32_t(c.x)*0x9e3779b1u^uint32_t(c.z)*0x85ebca77u);
        const float spanY=float(c.top-c.floor);
        const float distance_fade=std::clamp((145.f-d2)/69.f,0.f,1.f);
        const float brightness=.30f+.41f*daylight;
        if(c.snow){
            // Original voxel flakes, slow vertical drift and independent
            // horizontal sway. Same finite column/vertex budget as rain.
            for(unsigned i=0;i<11;++i){
                const uint32_t key=seed+i*70189u;
                const float speed=.85f+.90f*unit(key+127u);
                const double phase=double(unit(key+554u))*19.0+double(i)*4.21-time*speed;
                const float y=float(phase-std::floor(phase/spanY)*spanY)+float(c.floor);
                const float sway=.15f*std::sin(float(time*.8+double(unit(key+271u))*6.2831853));
                const float x=p.x+(unit(key+271u)-.5f)*.71f+sway;
                const float z=p.y+(unit(key+887u)-.5f)*.71f+.08f*std::sin(float(time*.67+double(i)));
                const float width=.023f+.020f*unit(key+331u);
                const float high=std::min(float(c.top),y+2.f*width);
                const float a=(.40f+.35f*daylight)*distance_fade*std::clamp((float(c.top)-y)/.4f,0.f,1.f);
                const glm::vec3 delta(x-eye.x,y-eye.y,z-eye.z);
                if(high-y<.02f||glm::dot(delta,delta)<1.44f||a<.02f)continue;
                emit(Drop{{x,y,z},{x,high,z},width,a,true});
            }
            continue; // snow never makes liquid splash arcs
        }
        bool splashed=false;
        for(unsigned i=0;i<drops_per_column;++i){
            const uint32_t key=seed+i*70189u;
            const float x=p.x+(unit(key+271u)-.5f)*.71f;
            const float z=p.y+(unit(key+887u)-.5f)*.71f;
            const float speed=12.f+6.0f*unit(key+127u);
            const double phase=double(unit(key+554u))*19.0+double(i)*4.21-time*speed;
            const float after_hit=impact_time*speed;
            const float period=spanY+after_hit;
            const float relative=float(phase-std::floor(phase/period)*period)-after_hit;
            const float a=brightness*(.70f+.30f*unit(key+919u))*distance_fade;
            if(relative<0.f){
                // A real impact shares its location and timing with a drop.
                // No particles on a scan limit, partial block, or liquid.
                if(c.solid&&!splashed&&d2<55.f&&std::abs(float(c.floor)-eye.y)<6.f){
                    const float age=-relative/after_hit;
                    impact(Splash{{x,float(c.floor)+.013f,z},age,unit(key+773u)*6.2831853f,
                           a*(1.f-age)*(.86f+.20f*age)});
                    splashed=true;
                }
                continue;
            }
            const float y=float(c.floor)+relative;
            const float length=.50f+.64f*unit(key+461u);
            const float high=std::min(float(c.top),y+length);
            const float top_fade=std::clamp((spanY-relative)/1.15f,0.f,1.f);
            const glm::vec3 delta(x-eye.x,y-eye.y,z-eye.z);
            if(high-y<.08f||glm::dot(delta,delta)<1.44f||a*top_fade<.015f)continue;
            emit(Drop{{x,y,z},{x+.073f*(high-y),high,z},.009f+.017f*unit(key+331u),a*top_fade});
        }
    }
}

template<class Vertex>
void append_mesh(std::vector<Vertex>& mesh,const std::vector<Column>& columns,
                 glm::vec3 eye,glm::vec3 cameraRight,double time,float daylight){
    auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,float alpha,float material){
        // Weather material markers are above the ordinary full-bright range.
        const auto v=[&](glm::vec3 p,float y){return Vertex{p.x,p.y,p.z,alpha,y,0.f,1.f,0.f,material};};
        mesh.insert(mesh.end(),{v(a,0),v(b,0),v(c,1),v(a,0),v(c,1),v(d,1)});
    };
    weather(columns,eye,time,daylight,[&](const Drop& d){
        const glm::vec3 r=cameraRight*d.width;
        if(d.snow)quad(d.bottom-r,d.bottom+r,d.top+r,d.top-r,d.alpha,262.f);
        else quad(d.bottom-r,d.bottom+r,d.top+r*.32f,d.top-r*.32f,d.alpha,260.f);
    },[&](const Splash& s){
        // Four original pixel droplets in a short expanding arc, not a decal.
        const glm::vec3 dx=cameraRight*.026f;
        const glm::vec3 dy(0.f,.026f,0.f);
        for(int i=0;i<4;++i){
            const float angle=s.angle+1.5707963f*i;
            const float radius=.07f+.22f*s.age;
            const float height=(.095f+.026f*(i%2))*4.f*s.age*(1.f-s.age);
            const glm::vec3 p=s.center+glm::vec3(std::cos(angle)*radius,height,std::sin(angle)*radius);
            quad(p-dx-dy,p+dx-dy,p+dx+dy,p-dx+dy,s.alpha,261.f);
        }
    });
}
}
