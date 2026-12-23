#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include "world/chunks/Orgasm_Visual_Surface.h"
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>

namespace Chunk_Residency {
// Priority hint only. It never proves air, material, light or persistence.
// Nearby sampled heights prioritize the visible cliff/surface interval and water.
constexpr int section_y(int y) noexcept {
    const int h=Config::chunk_height;
    return y>=0?y/h:(y+1)/h-1;
}
template<class Height>
Mask surface_mask(int x,int z,Height height,int sea) {
    int lo=Config::world_max_y,hi=Config::world_min_y;
    for(int dz:{0,15,31})for(int dx:{0,15,31}){
        const auto world=[](int c,int offset){return int(std::clamp(int64_t(c)*Config::chunk_size+offset,
            int64_t(std::numeric_limits<int>::min()),int64_t(std::numeric_limits<int>::max())));};
        const int h=std::clamp(height(world(x,dx),world(z,dz)),
                               Config::world_min_y,Config::world_max_y);
        lo=std::min(lo,h);hi=std::max(hi,h);
    }
    // Submerged terrain is not part of the first visible horizon. Do not
    // demand every section of the deep ocean before its water surface.
    lo=std::max(lo,sea);hi=std::max(hi,sea);
    Mask result=0;
    for(int y=std::max(Config::world_min_chunk_y,section_y(lo));
        y<=std::min(Config::world_max_chunk_y,section_y(hi));++y)result|=layer(y);
    return result;
}

// CPU worldgen has no GPU guard plan in small windows. Enumerate horizontal
// rings without allocating one entry per column; actual collision deadlines
// remain in the authoritative scheduler, even for columns selected here. Surface hints cover the remaining visual
// columns irrespective of backend or generator version.
// Visual-only turn rebalance. Integer tile-center coordinates avoid
// overflow and do not depend on a transient projection matrix.
constexpr int surface_facing_rank(int x,int z,int span,int cx,int cz,int octant)noexcept{
    if(octant<0||octant>7)return -1;
    constexpr int vx[8]={-1,0,1,1,1,0,-1,-1},vz[8]={-1,-1,-1,0,1,1,1,0};
    const int64_t dx=2*(int64_t(x)-cx)+span-1,dz=2*(int64_t(z)-cz)+span-1;
    const int64_t dot=dx*vx[octant]+dz*vz[octant],cross=dx*vz[octant]-dz*vx[octant];
    if(dot<=0)return 0;
    return cross>=-dot&&cross<=dot?2:1;
}
// Quantized horizontal ray. Near-vertical or nonfinite input keeps the
// old heading; a neutral caller retains canonical ring enumeration.
inline int surface_view_octant(float x,float z,int current=-1)noexcept{
    const float length=std::hypot(x,z);
    if(!std::isfinite(length)||length<.15f)return current;
    x/=length;z/=length;
    constexpr float q=.70710678118f;
    constexpr std::array<std::array<float,2>,8> rays{{{-q,-q},{0,-1},{q,-q},{1,0},{q,q},{0,1},{-q,q},{-1,0}}};
    if(current>=0&&current<8&&x*rays[current][0]+z*rays[current][1]>=.8660254f)return current;
    int best=0;float dot=-2.f;
    for(int k=0;k<8;++k){const float d=x*rays[k][0]+z*rays[k][1];if(d>dot){dot=d;best=k;}}
    return best;
}
struct Surface_Columns {
    int x,z,r;
    size_t size()const noexcept {
        return r<0?0:size_t(2*r+1)*(2*r+1);
    }
    std::pair<int,int> at(size_t i)const noexcept {return facing_at(i,-1);}
    std::pair<int,int> facing_at(size_t i,int octant)const noexcept {
        if(i==0)return {x,z};
        --i;int ring=1;
        while(i>=size_t(8*ring)){i-=size_t(8*ring);++ring;}
        // Start at the nearest point to the view ray, spread alternately
        // left and right, and still enumerate every ring cell exactly once.
        if(octant>=0&&octant<8){
            const int offset=int((i+1)/2)*(i%2?1:-1);
            i=size_t((octant*ring+offset+8*ring)%(8*ring));
        }
        const int side=2*ring,t=int(i%side);
        switch(i/side){
            case 0:return {x-ring+t,z-ring};
            case 1:return {x+ring,z-ring+t};
            case 2:return {x+ring-t,z+ring};
            default:return {x-ring,z+ring-t};
        }
    }
};
// Bounded front-band order for wide tiles. The legacy far-ray mode
// remains available for comparison, while the broad mode covers contiguous
// aligned bands rather than isolated far points. Only the visual request
// order is affected; authority and physical loading remain unchanged.
inline bool wide_horizon_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_WIDE_HORIZON");return !v||v[0]!='0';}();
    return on;
}
inline bool bridge_surface_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_BRIDGE_SURFACE");return !v||v[0]!='0';}();
    return on;
}
// The additional visual bridge requires a resident skylight proof. It
// never admits the interaction ring or changes collision/light authority.
constexpr int visual_bridge_floor(int base,int radius,SurfaceProxyMode mode,bool residentSky,bool enabled)noexcept{
    return enabled&&mode==SurfaceProxyMode::Auto&&radius>=16&&base<=radius&&residentSky?std::min(base,4):base;
}
constexpr int wide_min_radius(bool broad)noexcept{return broad?16:24;}
inline bool middle_horizon_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_MIDDLE_HORIZON");return !v||v[0]!='0';}();
    return on;
}
inline bool near_bridge_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_NEAR_BRIDGE");return !v||v[0]!='0';}();
    return on;
}
inline bool masked_wide_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_MASKED_WIDE");return !v||v[0]!='0';}();
    return on;
}
inline bool refill_wide_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_REFILL_WIDE");return !v||v[0]!='0';}();
    return on;
}
constexpr int masked_wide_min_columns(int span)noexcept{return span*span*3/4;}
inline bool bulk_macro_enabled()noexcept{
    static const bool on=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_BULK_MACRO");return v&&v[0]!='0';}();
    return on;
}
constexpr int wide_near(int radius,int floor,bool broad,bool middle=false)noexcept{
    // Smaller wide regions bridge the interaction ring and distant horizon.
    return broad?std::max(floor+1,middle&&radius>=24?std::min(radius/2,10):radius/2):17;
}
constexpr int macro_near(int radius,int floor,bool bulk=false)noexcept{
    return bulk?std::max(wide_near(radius,floor,true,true)+2,radius/3):
        std::max(wide_near(radius,floor,true)+2,radius-16);
}
constexpr int parent_near(int radius,int floor,bool broad,bool middle=false)noexcept{
    return broad?std::max(floor+1,wide_near(radius,floor,true,middle)-(middle&&radius>=24?3:2)):14;
}
struct Wide_Region_Order {
    struct Region {int x=0,z=0;int near=0,cross=0,facing=2;};
    std::array<Region,64> region{};
    size_t count=0;
    size_t limit(bool broad,int radius=0,bool extended=false,bool dense=false)const noexcept{
        const size_t cap=broad?surface_tile_budget(radius,extended,dense)/4:4;
        return std::min(cap,count);
    }
};
inline Wide_Region_Order wide_region_order(Surface_Columns col,int octant,int floor,bool broad,int span=4,bool middle=false,bool allDirections=false)noexcept{
    Wide_Region_Order o;
    if(octant<0||octant>7||col.r<wide_min_radius(broad)||(span!=2&&span!=4&&span!=8)||(span==2&&(!broad||col.r<24))||(span==8&&(!broad||col.r<32)))return o;
    constexpr int vx[8]={-1,0,1,1,1,0,-1,-1},vz[8]={-1,-1,-1,0,1,1,1,0};
    const auto align4=[span](int x){return x-(x%span+span)%span;};
    if(!broad){
        const int ax=align4(col.x+vx[octant]*21),az=align4(col.z+vz[octant]*21);
        constexpr int off[9][2]={{0,0},{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
        for(auto& a:off)o.region[o.count++]={ax+a[0]*4,az+a[1]*4,0,0};
        return o;
    }
    const auto distance=[](int x,int z){return std::max(std::abs(x),std::abs(z));};
    const auto less=[](const auto& a,const auto& b){
        if(a.facing!=b.facing)return a.facing>b.facing;
        if(a.near!=b.near)return a.near<b.near;
        if(a.cross!=b.cross)return a.cross<b.cross;
        if(a.z!=b.z)return a.z<b.z;
        return a.x<b.x;
    };
    // The extra one-column cross halo must be within this requested window.
    // Candidate alignment is global, including negative coordinates.
    for(int z=align4(col.z-col.r);z<=col.z+col.r-span+1;z+=span)
      for(int x=align4(col.x-col.r);x<=col.x+col.r-span+1;x+=span){
        if(x-1<col.x-col.r||x+span>col.x+col.r||z-1<col.z-col.r||z+span>col.z+col.r)continue;
        const int facing=surface_facing_rank(x,z,span,col.x,col.z,octant);
        if(facing!=2&&!allDirections)continue;
        int near=std::numeric_limits<int>::max();
        for(int dz=0;dz<span;++dz)for(int dx=0;dx<span;++dx)near=std::min(near,distance(x+dx-col.x,z+dz-col.z));
        if(span==2){
            if(near<floor||near+1>=wide_near(col.r,floor,true,middle))continue;
        }else if(near<(span==8?macro_near(col.r,floor,allDirections):wide_near(col.r,floor,true,middle)))continue;
        const int cx=2*(x-col.x)+span-1,cz=2*(z-col.z)+span-1;
        Wide_Region_Order::Region item{x,z,near,std::abs(cx*vz[octant]-cz*vx[octant]),facing};
        auto end=o.region.begin()+o.count;
        auto at=std::lower_bound(o.region.begin(),end,item,less);
        if(at==o.region.end())continue;
        if(o.count==o.region.size()){
            std::move_backward(at,end-1,end);*at=item;
        }else{
            std::move_backward(at,end,end+1);*at=item;++o.count;
        }
      }
    return o;
}
// One small worker and fixed mailboxes. A view change drops only outstanding
// visual priorities, not useful immutable height hints from overlapping views.
// No world-owner blocking on terrain or on the worker's mutex.
class Surface_Lane {
public:
    struct Key {int x=0,z=0;bool operator==(const Key&)const=default;};
    struct Candidate {int x=0,y=0,z=0;};
    using Compute=std::function<SurfaceHint(int,int)>;
    enum class WorkKind:uint8_t {Priority,PriorityAndPreview,PreviewOnly};
    using ComputeDemand=std::function<SurfaceHint(int,int,WorkKind)>;
    static constexpr size_t mailbox=32, cache_size=8192, ready_size=64;
private:
    struct Request{Key key;WorkKind kind=WorkKind::Priority;uint64_t incarnation=0;};
    struct Result{Request request;SurfaceHint hint;};
    struct ReadyHint{Key key;Mask mask;};
    template<class T,size_t N> struct Ring{
        std::array<T,N> a{};size_t head=0,count=0;
        bool empty()const{return !count;}
        bool full()const{return count==N;}
        T& front(){return a[head];}
        void push(T t){a[(head+count)%N]=std::move(t);++count;}
        void pop(){head=(head+1)%N;--count;}
        void clear(){head=count=0;}
    };
    struct Entry{
        Key key{};SurfaceHint hint{};uint64_t emitted=0,incarnation=0;
        bool priorityReady=false,priorityPending=false,previewAttempted=false,previewPending=false;
    };
    ComputeDemand compute_;
    std::array<Entry,cache_size> cache_{};
    Ring<Request,mailbox> requests_;
    Ring<Result,mailbox> results_;
    Ring<ReadyHint,ready_size> ready_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_=false;
    std::thread worker_;
    uint64_t view_=1;
    size_t cursor_=0,previewCursor_=0;
    uint64_t incarnation_=0;
    size_t ordinarySincePreview_=0;
    size_t firstPublicationAttempts_=0;
    static size_t hash(Key k)noexcept {
        uint64_t x=(uint64_t(uint32_t(k.x))<<32)|uint32_t(k.z);
        x^=x>>30;x*=0xbf58476d1ce4e5b9ULL;x^=x>>27;x*=0x94d049bb133111ebULL;x^=x>>31;
        // Eight-way sets with the same fixed 8192 entries. A large
        // visual tile needs 32 simultaneous samples, so a single colliding
        // nearby priority key must not evict an entire distant footprint.
        return (x&(cache_size/8-1))*8;
    }
    const Entry* find(Key key)const noexcept{
        const size_t base=hash(key);
        for(size_t i=base;i<base+8;++i)
            if(cache_[i].incarnation&&cache_[i].key==key)return &cache_[i];
        return nullptr;
    }
    Entry* find(Key key)noexcept{
        return const_cast<Entry*>(std::as_const(*this).find(key));
    }
    template<class Eligible>
    Entry* choose(Key key,const Eligible& eligible,bool mandatory)noexcept{
        if(auto* entry=find(key))return entry;
        const size_t base=hash(key);
        Entry* outside=nullptr;Entry* oldest=nullptr;Entry* any=nullptr;
        for(size_t i=base;i<base+8;++i){
            auto& e=cache_[i];
            if(!e.incarnation)return &e;
            if(!any||e.incarnation<any->incarnation)any=&e;
            if(e.priorityPending||e.previewPending)continue;
            if(!oldest||e.incarnation<oldest->incarnation)oldest=&e;
            if(!eligible(e.key)&&(!outside||e.incarnation<outside->incarnation))outside=&e;
        }
        if(outside)return outside;
        // Speculation cannot evict current-view or in-flight samples.
        // Mandatory priority can still replace an entry in a truly full
        // set; the incarnation rejects any late result of the old key.
        return mandatory?(oldest?oldest:any):nullptr;
    }
    void run(){
        std::unique_lock lock(mutex_);
        while(!stop_){
            cv_.wait(lock,[&]{return stop_||(!requests_.empty()&&!results_.full());});
            if(stop_)break;
            const auto request=requests_.front();requests_.pop();
            lock.unlock();
            SurfaceHint hint;
            try{hint=compute_(request.key.x,request.key.z,request.kind);}catch(...){/* ordinary visual traversal remains authoritative */}
            lock.lock();
            if(!stop_)results_.push({request,std::move(hint)});
        }
    }
    void emit(Entry& e){
        if(!e.priorityReady||e.emitted==view_||!e.hint.priority)return;
        if(ready_.full())return;
        ready_.push({e.key,e.hint.priority});e.emitted=view_;
    }
public:
    explicit Surface_Lane(ComputeDemand compute):compute_(std::move(compute)),worker_([this]{run();}){}
    explicit Surface_Lane(Compute compute):Surface_Lane(ComputeDemand(
        [value=std::move(compute)](int x,int z,WorkKind){return value(x,z);})){}
    Surface_Lane(const Surface_Lane&)=delete;
    Surface_Lane& operator=(const Surface_Lane&)=delete;
    ~Surface_Lane(){
        {std::lock_guard lock(mutex_);stop_=true;}
        cv_.notify_all();
        if(worker_.joinable())worker_.join();
    }
    void restart()noexcept{ready_.clear();cursor_=previewCursor_=ordinarySincePreview_=firstPublicationAttempts_=0;if(++view_==0)++view_;}
    void restartPreview()noexcept{previewCursor_=firstPublicationAttempts_=0;}
    // On a cold/reenabled frame, give the requested forward arc a short
    // bounded chance to become ready before scanning behind the camera.
    bool preferFirstPublication()noexcept{
        if(firstPublicationAttempts_>=12)return false;
        ++firstPublicationAttempts_;return true;
    }
    // Fresh far previews do not wait for the ordinary radius traversal.
    // Independent channel readiness and incarnation prevent a delayed result
    // from invalidating another channel or a replaced cache entry.
    // One worker, same mailboxes, max 8 admissions and 2 independent previews.
    template<class Column,class Eligible,class WantPreview,class PreviewColumn>
    void pump(size_t count,Column column,Eligible eligible,WantPreview wantPreview,bool previewEnabled,size_t previewStart,PreviewColumn previewColumn){
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock.owns_lock())return;
        size_t done=0;
        while(!results_.empty()&&done<mailbox){
            if(results_.front().request.kind!=WorkKind::PreviewOnly&&ready_.full())break;
            auto r=std::move(results_.front());results_.pop();++done;
            const auto key=r.request.key;
            auto* entry=find(key);
            if(!entry||entry->incarnation!=r.request.incarnation)continue;
            auto& e=*entry;
            if(r.request.kind!=WorkKind::Priority&&e.previewPending){
                e.previewPending=false;e.previewAttempted=true;
                if(r.hint.preview)e.hint.preview=std::move(r.hint.preview);
            }
            if(r.request.kind==WorkKind::PreviewOnly||!e.priorityPending)continue;
            e.priorityPending=false;e.priorityReady=true;e.hint.priority=r.hint.priority;
            if(eligible(key))emit(e);
        }
        size_t checked=0,submitted=0;
        const size_t slots=std::min<size_t>(8,mailbox-requests_.count);
        const auto initialize=[&](Entry& e,Key k){
            e={};e.key=k;if(++incarnation_==0)++incarnation_;e.incarnation=incarnation_;
        };
        const auto scanNew=[&](size_t limit){
            while(cursor_<count&&!ready_.full()&&checked++<32&&submitted<limit){
                const Key k=column(cursor_);
                auto& e=*choose(k,eligible,true);
                if(e.incarnation&&e.key==k){
                    if(e.priorityReady){emit(e);++cursor_;continue;}
                    if(e.priorityPending){++cursor_;continue;}
                }else initialize(e,k);
                if(requests_.full())break;
                const bool both=previewEnabled&&wantPreview(k)&&!e.previewAttempted&&!e.previewPending;
                requests_.push({k,both?WorkKind::PriorityAndPreview:WorkKind::Priority,e.incarnation});
                e.priorityPending=true;e.previewPending|=both;++cursor_;++submitted;
                ordinarySincePreview_=std::min<size_t>(6,ordinarySincePreview_+1);
            }
        };
        const size_t reserved=previewEnabled&&previewStart<count?
            (slots>=4?2:slots>=2?1:slots==1&&ordinarySincePreview_>=6?1:0):0;
        scanNew(slots-reserved);
        if(previewEnabled&&previewStart<count){
            for(size_t probes=0,upgrades=0;probes<std::min<size_t>(count-previewStart,32)&&
                upgrades<2&&submitted<slots&&!requests_.full();++probes){
                if(previewCursor_<previewStart||previewCursor_>=count)previewCursor_=previewStart;
                const Key k=previewColumn(previewCursor_++);
                if(!wantPreview(k))continue;
                auto* entry=choose(k,eligible,false);
                if(!entry)continue;
                auto& e=*entry;
                if(!e.incarnation||e.key!=k)initialize(e,k);
                if(e.previewAttempted||e.previewPending)continue;
                requests_.push({k,WorkKind::PreviewOnly,e.incarnation});
                e.previewPending=true;++upgrades;++submitted;ordinarySincePreview_=0;
            }
            scanNew(slots);
        }
        lock.unlock();cv_.notify_one();
    }
    template<class Column,class Eligible,class WantPreview>
    void pump(size_t count,Column column,Eligible eligible,WantPreview wantPreview,bool previewEnabled,size_t previewStart=0){
        pump(count,column,std::move(eligible),std::move(wantPreview),previewEnabled,previewStart,column);
    }
    template<class Column,class Eligible>
    void pump(size_t count,Column column,Eligible eligible){
        pump(count,std::move(column),std::move(eligible),[](Key){return false;},false);
    }
    bool peek(Mask levels,Candidate& out){
        while(!ready_.empty()){
            auto& r=ready_.front();r.mask&=levels;
            if(!r.mask){ready_.pop();continue;}
            out={r.key.x,Config::world_min_chunk_y+int(std::bit_width(r.mask))-1,r.key.z};return true;
        }
        return false;
    }
    void consume(){auto& r=ready_.front();r.mask^=Mask{1}<<(std::bit_width(r.mask)-1);if(!r.mask)ready_.pop();}
    const SurfaceTile* preview(Key key)const noexcept{
        const auto* e=find(key);
        return e&&e->hint.preview?&*e->hint.preview:nullptr;
    }
    std::optional<Mask> priority_mask(Key key)const noexcept{
        const auto* e=find(key);
        if(!e||!e->priorityReady)return {};
        return e->hint.priority;
    }
    size_t scanned_columns()const noexcept{return cursor_;}
};
}
