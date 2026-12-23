#pragma once
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <limits>
#include <vector>

// Owner-thread planning only. Never stores Chunk pointers, leases or world data.
// All offsets are in chunks. One immutable forecast per planning pass.
namespace Chunk_Residency {
using Mask = std::uint64_t;
static_assert(Config::world_height_chunks <= 64);
constexpr Mask layer(int y) noexcept { return Mask{1} << (y - Config::world_min_chunk_y); }
constexpr int first(Mask mask) noexcept { return Config::world_min_chunk_y + std::countr_zero(mask); }

// Closest set layer to y. Requires a nonempty mask.
constexpr int nearest(Mask mask,int y) noexcept {
    if(y<=Config::world_min_chunk_y)return first(mask);
    const Mask below=y>Config::world_max_chunk_y ? mask : mask&(layer(y)-1);
    const Mask above=mask^below;
    if(!below)return first(above);
    const int lo=Config::world_min_chunk_y+int(std::bit_width(below))-1;
    return !above || y-lo<=first(above)-y ? lo : first(above);
}

// A discontinuity only resets speculation, never the player's physical velocity.
enum class Motion { reset, snap, smooth };
inline Motion motion(float speed2,float alignment,float dt) noexcept {
    if(dt>0.5f || !std::isfinite(speed2) || speed2>2048.0f*2048.0f) return Motion::reset;
    if(speed2>=32.0f*32.0f && alignment<=0.0f) return Motion::snap;
    return Motion::smooth;
}

struct Forecast {
    // Prototype horizon in seconds. No extension of the actual residency window.
    static constexpr float horizon = 0.35f;
    static constexpr int background = 1024;
    std::array<float,3> velocity{};
    std::array<float,3> seconds{};
    std::array<float,3> origin{},before{},after{},reciprocal{};
    float lookahead=horizon;
    bool exact=false;
    static constexpr std::array<float,3> extent{float(Config::chunk_size),float(Config::chunk_height),float(Config::chunk_size)};
    Forecast(float x=0, float y=0, float z=0) noexcept : velocity{x,y,z} {
        for(int i=0;i<3;++i){
            if(!std::isfinite(velocity[i]) || std::abs(velocity[i]) < 0.01f) velocity[i]=0;
            else seconds[i]=(i==1 ? Config::chunk_height : Config::chunk_size)/velocity[i];
        }
    }
    static Forecast body(float vx,float vy,float vz,float ox,float oy,float oz,
                         float width,float height,float lead=horizon) noexcept {
        Forecast f(vx,vy,vz);
        if(!std::isfinite(ox)||!std::isfinite(oy)||!std::isfinite(oz)||
           !std::isfinite(width)||!std::isfinite(height)||width<=0.f||height<=0.f)return f;
        f.exact=true;
        f.origin={std::clamp(ox,0.f,extent[0]),std::clamp(oy,0.f,extent[1]),std::clamp(oz,0.f,extent[2])};
        f.before={width*.5f,.05f,width*.5f};
        f.after={width*.5f,height,width*.5f};
        f.lookahead=std::isfinite(lead)?std::clamp(lead,.05f,2.f):horizon;
        for(int i=0;i<3;++i)if(f.velocity[i])f.reciprocal[i]=1.f/f.velocity[i];
        return f;
    }
    // Exact first possible contact of the moving body (feet origin) with
    // an expanded section. Dependency shell is one section of halo; it
    // receives the contacting consumer's deadline without a full box sweep.
    float contact_time(int dx,int dy,int dz,bool dependency=false) const noexcept {
        if(!exact)return std::numeric_limits<float>::infinity();
        const int delta[3]={dx,dy,dz};
        float enter=0.f,leave=lookahead;
        for(int i=0;i<3;++i){
            const float halo=dependency?extent[i]:0.f;
            const float lo=float(delta[i])*extent[i]-after[i]-halo;
            const float hi=float(delta[i]+1)*extent[i]+before[i]+halo;
            if(!velocity[i]){
                if(origin[i]<lo||origin[i]>hi)return std::numeric_limits<float>::infinity();
                continue;
            }
            const float a=(lo-origin[i])*reciprocal[i],b=(hi-origin[i])*reciprocal[i];
            enter=std::max(enter,std::min(a,b));leave=std::min(leave,std::max(a,b));
            if(leave<enter)return std::numeric_limits<float>::infinity();
        }
        return enter;
    }
    bool shifted_body(const Forecast& old) const noexcept {
        if(exact!=old.exact)return true;
        if(!exact)return false;
        if(std::abs(after[1]-old.after[1])>.1f || std::abs(lookahead-old.lookahead)>.025f)return true;
        const float speed2=velocity[0]*velocity[0]+velocity[1]*velocity[1]+velocity[2]*velocity[2];
        if(speed2<32.f*32.f)return false;
        float d2=0.f,dv2=0.f;
        for(int i=0;i<3;++i){const float d=origin[i]-old.origin[i],dv=velocity[i]-old.velocity[i];d2+=d*d;dv2+=dv*dv;}
        return d2>=16.f||dv2>=32.f*32.f;
    }
    bool changed_direction(const Forecast& old) const noexcept {
        float dot=0, a=0, b=0;
        for(int i=0;i<3;++i){
            dot+=velocity[i]*old.velocity[i];
            a+=velocity[i]*velocity[i]; b+=old.velocity[i]*old.velocity[i];
        }
        return (a>=1024 && (b<256 || dot<=0)) || (a<256 && b>=1024);
    }
    // Conservative rejection in XZ. Every Y then uses the quadratic fallback.
    bool outside(int dx,int dz) const noexcept {
        if(exact){
            const int delta[3]={dx,0,dz};
            for(int i:{0,2}){
                const float lo=float(delta[i])*extent[i]-after[i]-extent[i];
                const float hi=float(delta[i]+1)*extent[i]+before[i]+extent[i];
                const float end=origin[i]+velocity[i]*lookahead;
                if(std::max(origin[i],end)<lo||std::min(origin[i],end)>hi)return true;
            }
            return false;
        }
        return std::abs(dx)>1.51f+std::abs(velocity[0])*horizon/Config::chunk_size ||
               std::abs(dz)>1.51f+std::abs(velocity[2])*horizon/Config::chunk_size;
    }
    // Sweep a 3x3x3 neighbourhood along the predicted trajectory. Intersect
    // the three time intervals, so a diagonal does not request an entire box.
    int priority(int dx,int dy,int dz) const noexcept {
        const int d2=dx*dx+4*dy*dy+dz*dz;
        if(std::max({std::abs(dx),std::abs(dy),std::abs(dz)})<=1) return d2*8;
        const int fallback=background+16*d2;
        if(exact){
            if(outside(dx,dz))return fallback;
            const float need=contact_time(dx,dy,dz,true);
            if(!std::isfinite(need))return fallback;
            // Slack = need - lookahead (the initial pipeline+reserve estimate).
            // Keep the existing bounded priority bands: urgent work remains
            // below background and exact source sections beat equal halo deadlines.
            const float direct=contact_time(dx,dy,dz,false);
            return 64+std::clamp(int(need/lookahead*800.f),0,800)+
                (std::isfinite(direct)?0:64)+std::min(d2,63);
        }
        float enter=0, leave=horizon;
        const int delta[3]={dx,dy,dz};
        for(int i=0;i<3;++i){
            if(seconds[i]==0){
                if(std::abs(delta[i])>1) return fallback;
                continue;
            }
            const float center=delta[i]*seconds[i], half=1.5f*std::abs(seconds[i]);
            enter=std::max(enter,center-half);
            leave=std::min(leave,center+half);
            if(leave<enter) return fallback;
        }
        return 64+int(enter*2000)+std::min(d2,127);
    }
};

// Surface and the ordinary fair background admission share the same bucket.
// Neither can outrank a deadline (<1024) or replace its exact computed score.
constexpr int visual_priority(int normal,bool visual) noexcept {
    return visual&&normal>=Forecast::background?Forecast::background:normal;
}

struct Column {
    Mask pending{};
    int chunk_x{}, chunk_z{}, priority{};
    // Materialize only a bounded prefix. Do not mutate pending until enqueue succeeds.
    template<class Score, class Emit>
    Mask preview(std::size_t limit, Score score, Emit emit) const {
        struct Entry { int y, priority; };
        std::array<Entry,Config::world_height_chunks> entries;
        std::size_t n=0;
        for(Mask bits=pending;bits;bits&=bits-1){
            const int y=first(bits);
            entries[n++]={y,score(y)};
        }
        std::sort(entries.begin(),entries.begin()+n,[](Entry a,Entry b){
            return std::tie(a.priority,a.y)<std::tie(b.priority,b.y);
        });
        Mask selected=0;
        for(std::size_t i=0;i<std::min(limit,n);++i){
            selected|=layer(entries[i].y);
            emit(entries[i].y,entries[i].priority);
        }
        return selected;
    }
    void commit(Mask selected) noexcept { pending &= ~selected; }
};

// Separate the collision neighbourhood, the swept corridor and the rest.
// A tall column cannot spend all available CPU credits before the next near column.
template<class Score,class Emit>
inline void partition(int x,int z,Mask bits,Score score,Emit emit){
    Column groups[3]{};
    for(;bits;bits&=bits-1){
        const int y=first(bits), p=score(y);
        auto& c=groups[p<64 ? 0 : p<Forecast::background ? 1 : 2];
        if(!c.pending || p<c.priority)c.priority=p;
        c.pending|=layer(y);
    }
    for(auto c:groups)if(c.pending){
        c.chunk_x=x; c.chunk_z=z;
        emit(c);
    }
}
template<class Score>
inline void append(std::vector<Column>& columns,int x,int z,Mask bits,Score score){
    partition(x,z,bits,score,[&](Column c){columns.push_back(c);});
}
inline void order(std::vector<Column>& columns){
    std::sort(columns.begin(),columns.end(),[](const Column& a,const Column& b){
        return std::tie(a.priority,a.chunk_x,a.chunk_z)<std::tie(b.priority,b.chunk_x,b.chunk_z);
    });
}
// Only the unsent masks need new lane priorities after a reversal. Never
// query terrain/storage or rediscover consumed positions. Build independently
// so allocation failure leaves the original queue intact.
template<class Score>
void reprioritize_suffix(std::vector<Column>& columns,size_t cursor,Score score,
                         const Forecast* forecast=nullptr,int centerX=0,int centerY=0,int centerZ=0){
    cursor=std::min(cursor,columns.size());
    std::vector<Column> replacement;replacement.reserve(columns.size()-cursor);
    for(size_t i=cursor;i<columns.size();++i){
        const auto& c=columns[i];
        if(!c.pending)continue;
        if(forecast&&forecast->outside(c.chunk_x-centerX,c.chunk_z-centerZ)){
            replacement.push_back({c.pending,c.chunk_x,c.chunk_z,score(c.chunk_x,nearest(c.pending,centerY),c.chunk_z)});
            continue;
        }
        append(replacement,c.chunk_x,c.chunk_z,c.pending,[&](int y){return score(c.chunk_x,y,c.chunk_z);});
    }
    order(replacement);columns.swap(replacement);
}

}
