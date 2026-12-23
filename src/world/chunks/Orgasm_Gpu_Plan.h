#pragma once
#include "world/chunks/Orgasm_Window.h"
#include "world/chunks/Gpu_World_Distances.h"
#include "world/chunks/GpuRegionStreamingOrder.h"
#include <cassert>
#include <limits>

namespace Chunk_Residency {
// Owner-only virtual array. One height mask per window, three independent scan
// caches (main, fair, surface-column hints). All storage is reserved before publishing the window to the pump.
template<class Position>
class GpuPlan {
    using Order=GpuRegionStreamingOrder;
    static constexpr int width=Order::outerBandWidth;
    static constexpr int nearEnd=Order::nearRadius;
    static constexpr std::size_t area(int r){return std::size_t(2*r+1)*(2*r+1);}
    struct Entry {int x,z,p;};
    struct Band {
        std::vector<Entry> cols;
        std::size_t start=0, last=std::numeric_limits<std::size_t>::max();
        std::array<int,Config::world_height_chunks> ys{};
        void clear(){cols.clear();start=0;last=std::numeric_limits<std::size_t>::max();}
    };
    Gpu_World_Streaming::Window w{};
    Forecast forecast{};
    bool uniform=false;
    Mask levels=0;
    int guard=0, closestY=0;
    std::size_t height=0, total=0;
    Band scans[3];

    int best(int x,int z) const {
        int dx=x-w.x,dz=z-w.z;
        // Outside the swept XZ extent all Y priorities are quadratic.
        if(uniform)return 0;
        if(forecast.outside(dx,dz))
            return forecast.priority(dx,closestY-w.y,dz);
        int p=std::numeric_limits<int>::max();
        for(Mask b=levels;b;b&=b-1)p=std::min(p,forecast.priority(dx,first(b)-w.y,dz));
        return p;
    }
    void fill(Band& band,int end){
        const int lo=end==nearEnd ? guard : std::max(guard,end-width);
        const int hi=std::min(end,w.render_radius);
        const auto start=area(lo)-area(guard);
        if(!band.cols.empty() && band.start==start)return;
        band.clear();band.start=start;
        Square{w.x,w.z,hi}.entering({w.x,w.z,lo},[&](int x,int z){
            band.cols.push_back({x,z,best(x,z)});
        });
        std::sort(band.cols.begin(),band.cols.end(),[&](Entry a,Entry b){
            if(end==nearEnd)return std::tie(a.p,a.x,a.z)<std::tie(b.p,b.x,b.z);
            return Order::key(a.x,a.z,a.p,w.x,w.z)<Order::key(b.x,b.z,b.p,w.x,w.z);
        });
    }
    static int bandEnd(int ring){
        return ring<=nearEnd ? nearEnd : nearEnd+((ring-nearEnd+width-1)/width)*width;
    }
    void heights(Band& band,std::size_t col){
        if(band.last==col)return;
        const auto c=band.cols[col-band.start];
        std::size_t n=0;
        Column{levels,c.x,c.z,c.p}.preview(height,
            [&](int y){return uniform ? 0 : forecast.priority(c.x-w.x,y-w.y,c.z-w.z);},
            [&](int y,int){band.ys[n++]=y;});
        band.last=col;
    }
public:
    void clear(){total=height=0;levels=0;for(auto& b:scans)b.clear();}
    void release(){clear();for(auto& b:scans)std::vector<Entry>{}.swap(b.cols);}
    std::size_t size()const{return total;}
    bool empty()const{return !total;}
    std::size_t column_count()const{return height?total/height:0;}
    Position column_at(std::size_t col){
        assert(col<column_count());auto& band=scans[2];
        if(col<band.start||col>=band.start+band.cols.size()){
            int end=bandEnd(guard+1);
            while(area(end)-area(guard)<=col)end+=width;
            fill(band,end);
        }
        const auto c=band.cols[col-band.start];return {c.x,closestY,c.z};
    }
    Mask height_mask()const{return levels;}
    // Keep the window and its compact height mask; only re-sort lazy bands.
    // The caller retains the independent fair coordinate through this change.
    void refocus(Forecast f){forecast=f;for(auto& b:scans)b.clear();}

    std::size_t reserved_bytes()const{return sizeof(*this)+(scans[0].cols.capacity()+scans[1].cols.capacity()+scans[2].cols.capacity())*sizeof(Entry);}
    void reset(Gpu_World_Streaming::Window window,Forecast f,Mask mask,bool capture=false){
        clear();uniform=capture;w=window;forecast=f;guard=w.cpu_radius+1;
        if(!mask || !Gpu_World_Streaming::requestedGpuSlots(w))return;
        const int r=w.render_radius;
        const auto count=area(r)-area(guard);
        // A clipped outer band never contains more columns than the last
        // four rings. The near group contains all rings through nearEnd.
        const auto bound=std::min(count,std::max(area(nearEnd),area(r)-area(std::max(0,r-width))));
        for(auto& b:scans)b.cols.reserve(bound);
        levels=mask;closestY=nearest(mask,w.y);
        height=std::popcount(mask);total=count*height;
    }
    Position at(std::size_t i,bool fair){
        assert(i<total);
        auto& band=scans[fair];
        const auto col=i/height;
        if(col<band.start || col>=band.start+band.cols.size()){
            int end=bandEnd(guard+1);
            while(area(end)-area(guard)<=col)end+=width;
            fill(band,end);
        }
        heights(band,col);
        const auto c=band.cols[col-band.start];
        return {c.x,band.ys[i%height],c.z};
    }
    std::size_t relocate(Position p,std::size_t fallback){
        if(empty() || !Gpu_World_Streaming::candidate(w,p.x,p.y,p.z) ||
           !(levels&layer(p.y)))return fallback;
        auto& band=scans[1];
        fill(band,bandEnd(Order::ring(p.x,p.z,w.x,w.z)));
        for(std::size_t j=0;j<band.cols.size();++j){
            const auto c=band.cols[j];
            if(c.x!=p.x||c.z!=p.z)continue;
            const auto col=band.start+j;
            heights(band,col);
            for(std::size_t k=0;k<height;++k)if(band.ys[k]==p.y)return col*height+k;
        }
        return fallback;
    }
};
}
