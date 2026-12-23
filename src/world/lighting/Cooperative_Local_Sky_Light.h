#pragma once
#include "world/lighting/Light_Local_Readiness.h"
#include "world/lighting/Light_Optical_Mask.h"
#include "world/lighting/Light_DOD_Kernels.h"
#include "world/lighting/Light_Block_Wave.h"
#include "world/lighting/Light_Row_Frontier.h"
#include <bit>
#include <array>
#include <cstring>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "world/generation/Sky_Light_Rules.h"

// Main-thread, resumable local skylight relight.  Calculates new light against
// a private snapshot and never publishes an incompletely propagated field.
// Unlike block light, full-strength skylight propagates downward without loss,
// so the flood may extend beyond the requested box.  Such changes are retained
// in a sparse coordinate overlay until the publish phase.
class Cooperative_Local_Sky_Light {
public:
    struct Key { int x=0,y=0,z=0; bool operator==(const Key&) const = default; };
    struct KeyHash {
        size_t operator()(Key k) const noexcept {
            auto mix=[](uint32_t v){v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;return v;};
            return size_t(uint64_t(mix(uint32_t(k.x))) ^ (uint64_t(mix(uint32_t(k.y)))<<1) ^
                          (uint64_t(mix(uint32_t(k.z)))<<2));
        }
    };
    struct Box {
        int x0=0,y0=0,z0=0,x1=0,y1=0,z1=0;
        bool intersects(Box b) const noexcept {return x0<=b.x1&&b.x0<=x1&&y0<=b.y1&&b.y0<=y1&&z0<=b.z1&&b.z0<=z1;}
        void unite(Box b) noexcept {
            x0=std::min(x0,b.x0);y0=std::min(y0,b.y0);z0=std::min(z0,b.z0);
            x1=std::max(x1,b.x1);y1=std::max(y1,b.y1);z1=std::max(z1,b.z1);
        }
    };
    struct Sample {bool loaded=false,transparent=false;uint8_t light=0;};

    void clear() {m_pending.clear();m_order.clear();m_work.reset();}
    bool empty() const noexcept {return m_pending.empty()&&!m_work;}
    size_t pending() const noexcept {return m_pending.size()+(m_work?1u:0u);}
    Light_Local_Readiness::State readiness(Box target,size_t& budget)const noexcept{
        using namespace Light_Local_Readiness;
        // Unlike block light, a direct sky ray may extend down all layers.
        const auto hits=[&](Box b){constexpr int64_t halo=16;
            return int64_t(target.x0)<=int64_t(b.x1)+halo&&int64_t(target.x1)>=int64_t(b.x0)-halo&&
                   int64_t(target.z0)<=int64_t(b.z1)+halo&&int64_t(target.z1)>=int64_t(b.z0)-halo;};
        if(m_work){
            if(!budget)return State::Unknown;
            --budget;if(hits(m_work->box))return State::Pending;
        }
        return bounded(m_pending,budget,[&](const auto& item){return hits(item.second);});
    }
    void enqueue(Key key,Box box) {
        if(box.x0>box.x1||box.y0>box.y1||box.z0>box.z1)return;
        if(box.x0==std::numeric_limits<int>::min()||box.y0==std::numeric_limits<int>::min()||box.z0==std::numeric_limits<int>::min()||
           box.x1==std::numeric_limits<int>::max()||box.y1==std::numeric_limits<int>::max()||box.z1==std::numeric_limits<int>::max())return;
        // Nearby changes may affect the halo supplying the scratch box.
        if(m_work&&affects_active(box))restart();
        merge(key,box);
    }
    void residency_changed(Box box) {
        if(m_work&&affects_active(box))restart();
    }
    void residency_changed() {if(m_work)restart();}

    // probe(x,y,z) -> Sample, height(x,z) -> top opaque Y,
    // publish(x,y,z,new level) -> void.  One publication is the indivisible
    // operation; both operation count and time limits are otherwise respected.
    template<class Probe,class Height,class Publish>
    size_t advance(size_t max_operations,std::chrono::steady_clock::time_point deadline,
                   Probe&& probe,Height&& height,Publish&& publish) {
        if(!max_operations)return 0;
        size_t operations=0;
        while(operations<max_operations){
            if(!m_work){
                if(m_order.empty())break;
                auto key=m_order.front();
                auto it=m_pending.find(key);
                if(it==m_pending.end()){m_order.pop_front();continue;}
                const Box box=it->second;
                m_work.emplace(key,box);
                m_pending.erase(it);m_order.pop_front();
            }
            auto& w=*m_work;
            switch(w.stage){
            case Stage::Heights: {
                if(w.cursor==w.top.size()){w.stage=Stage::Scan;w.cursor=0;continue;}
                const size_t i=w.cursor++;
                w.top[i]=height(w.box.x0+int(i%w.nx),w.box.z0+int(i/w.nx));
                break;
            }
            case Stage::Scan: {
                if(w.cursor==w.values.size()){w.stage=Stage::Direct;w.cursor=0;continue;}
                const size_t i=w.cursor++;
                const int x=w.x(i),y=w.y(i),z=w.z(i);
                const auto s=probe(x,y,z);
                if(s.loaded){
                    w.flags.set(i,s.transparent);
                    w.original[i]=s.light;
                    w.values[i]=1; // loaded bit, transformed in the dense Direct pass
                    w.has_dark |= s.transparent && y<=w.top[i%(w.nx*w.nz)];
                }
                break;
            }
            case Stage::Direct: {
                if(w.cursor==w.values.size()){w.stage=Stage::Prepare;w.cursor=0;continue;}
                const size_t i=w.cursor;
                const size_t batch=std::min({w.nx-i%w.nx,max_operations-operations,size_t(64)-(operations&63u)});
                Light_DOD::seed_sky_row(w.values.data()+i,w.top.data()+i%(w.nx*w.nz),w.y(i),batch);
                w.cursor+=batch;operations+=batch;
                if((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline)return operations;
                continue;
            }
            case Stage::Prepare: {
                // Fully saturated (or entirely opaque) interior needs no
                // wave. Otherwise seed the shared bit solver one word at a time.
                if(!w.has_dark||w.cursor==w.values.size()){
                    w.stage=Stage::Shell;w.cursor=0;continue;
                }
                if(!w.wave)w.wave.emplace(w.nx,w.ny,w.nz,true);
                const size_t i=w.cursor,x=i%w.nx,y=i/(w.nx*w.nz),z=i/w.nx%w.nz;
                const unsigned n=unsigned(std::min(size_t(64),w.nx-x));
                uint64_t direct=0;
                for(unsigned j=0;j<n;++j)direct|=uint64_t(w.values[i+j]==15)<<j;
                w.wave->set_transparent_word(x,y,z,w.flags.transparent_word(i,n));
                w.wave->seed_full_word(x,y,z,direct);
                w.cursor+=n;
                break;
            }
            case Stage::Shell: {
                if(w.cursor==w.shell_count()){w.stage=Stage::Wave;w.cursor=0;continue;}
                const size_t face=w.cursor++;
                const auto sh=w.shell(face);
                const auto source=w.get(sh.out_x,sh.out_y,sh.out_z,probe);
                const size_t inside=w.index(sh.in_x,sh.in_y,sh.in_z);
                // Missing, opaque or already saturated exterior lanes cannot
                // receive more light. Avoid scanning the entire shell again.
                if(source.loaded&&source.transparent){
                    const uint8_t maximum=sh.dy>0?15:14;
                    if(source.light<maximum){
                        if(w.wave)w.boundary.push_back(face);
                        else if(Sky_Light_Rules::propagate(w.values[inside],sh.dy>0,true)>source.light)
                            w.frontier.push_world(sh.in_x,sh.in_y,sh.in_z,w.values[inside]);
                    }
                }
                if(source.loaded&&source.light>1){
                    const uint8_t next=Sky_Light_Rules::propagate(source.light,sh.dy<0,true);
                    if(w.can_propagate(sh.in_x,sh.in_y,sh.in_z,next,probe)){
                        if(w.wave)w.wave->seed_index(inside,next);
                        // Preserve the old exterior semantics: a shell source
                        // may also improve another exterior cell.
                        w.frontier.push_world(sh.out_x,sh.out_y,sh.out_z,source.light);
                    }
                }
                break;
            }
            case Stage::Wave: {
                if(!w.wave||w.wave->done()){
                    w.wave.reset();w.stage=Stage::Boundary;w.cursor=0;continue;
                }
                const size_t n=w.wave->advance(std::min({max_operations-operations,size_t(64),
                    size_t(64)-(operations&63u)}),w.values.data());
                operations+=n;
                if((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline)return operations;
                continue;
            }
            case Stage::Boundary: {
                // Only paths that leave the dense box need the sparse overlay.
                // The interior is already a fixed point for the initial shell.
                if(w.cursor==w.boundary.size()){w.stage=Stage::Flood;w.cursor=0;continue;}
                const auto sh=w.shell(w.boundary[w.cursor++]);
                const uint8_t source=w.values[w.index(sh.in_x,sh.in_y,sh.in_z)];
                if(source>1){
                    const uint8_t next=Sky_Light_Rules::propagate(source,sh.dy>0,true);
                    if(w.can_propagate(sh.out_x,sh.out_y,sh.out_z,next,probe))
                        w.frontier.push_world(sh.in_x,sh.in_y,sh.in_z,source);
                }
                break;
            }
            case Stage::Flood: {
                if(w.frontier.empty()){
                    w.stage=Stage::PublishInside;w.cursor=0;continue;
                }
                const size_t budget=std::min({max_operations-operations,size_t(64),size_t(64)-(operations&63u)});
                const size_t used=w.frontier.drain(budget,deadline,[&](const auto& row,uint32_t bits,auto&& enqueue){
                    Light_Row_Frontier::spread<true>(row,bits,[&](const auto& target,uint32_t candidates){
                        const int64_t x=int64_t(target.cx)*32,y=int64_t(target.cy)*32+target.row/32,
                                      z=int64_t(target.cz)*32+target.row%32;
                        constexpr auto lo=std::numeric_limits<int>::min(),hi=std::numeric_limits<int>::max();
                        if(x<lo||x+31>hi||y<lo||y>hi||z<lo||z>hi)return;
                        const uint32_t changed=w.raise_row(int(x),int(y),int(z),candidates,target.level,probe);
                        enqueue(target,changed);
                    });
                });
                operations+=used;
                if(!used||((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline))return operations;
                continue;
            }
            case Stage::PublishInside: {
                if(w.cursor==w.values.size()){
                    w.stage=Stage::PublishOutside;w.cursor=0;
                    w.external_iter=w.external.begin();w.external_bits=0;continue;
                }
                const size_t batch=std::min({w.values.size()-w.cursor,max_operations-operations,size_t(64)-(operations&63u)});
                if(batch>=16&&std::memcmp(w.values.data()+w.cursor,w.original.data()+w.cursor,batch)==0){
                    w.cursor+=batch;operations+=batch;
                    if((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline)return operations;
                    continue;
                }
                const size_t i=w.cursor++;
                if(w.flags.loaded(i)&&w.values[i]!=w.original[i])
                    publish(w.x(i),w.y(i),w.z(i),w.values[i]);
                break;
            }
            case Stage::PublishOutside: {
                if(w.external_iter==w.external.end()){m_work.reset();continue;}
                const auto& entry=*w.external_iter;
                if(!w.external_bits)w.external_bits=entry.second.present;
                const unsigned lane=std::countr_zero(w.external_bits);
                w.external_bits&=w.external_bits-1;
                const int x=int(int64_t(entry.first.x)*32+lane),y=entry.first.y,z=entry.first.z;
                const uint8_t value=entry.second.levels[lane];
                if(value!=probe(x,y,z).light)publish(x,y,z,value);
                if(!w.external_bits)++w.external_iter;
                break;
            }
            }
            ++operations;
            if((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline)break;
        }
        return operations;
    }
private:
    enum class Stage:uint8_t{Heights,Scan,Direct,Prepare,Shell,Wave,Boundary,Flood,PublishInside,PublishOutside};
    struct Work{
        Key key;Box box;size_t nx,ny,nz,cursor=0;
        Stage stage=Stage::Heights;
        std::vector<int> top;
        std::vector<uint8_t> values,original;
        Light_Optical_Mask flags;
        std::optional<Light_Block_Wave> wave;
        bool has_dark=false;
        Light_Row_Frontier frontier;
        std::vector<size_t> boundary;
        struct External_Row {uint32_t present=0;std::array<uint8_t,32> levels{};};
        std::unordered_map<Key,External_Row,KeyHash> external;
        decltype(external)::iterator external_iter;
        uint32_t external_bits=0;
        Work(Key k,Box b):key(k),box(b),nx(size_t(int64_t(b.x1)-b.x0+1)),
            ny(size_t(int64_t(b.y1)-b.y0+1)),nz(size_t(int64_t(b.z1)-b.z0+1)),
            top(nx*nz),values(nx*ny*nz),original(nx*ny*nz),flags(nx*ny*nz){}
        bool contains(int x,int y,int z)const noexcept {
            return x>=box.x0&&x<=box.x1&&y>=box.y0&&y<=box.y1&&z>=box.z0&&z<=box.z1;
        }
        size_t index(int x,int y,int z)const{
            return (size_t(y-box.y0)*nz+size_t(z-box.z0))*nx+size_t(x-box.x0);
        }
        int x(size_t i)const{return box.x0+int(i%nx);}
        int z(size_t i)const{return box.z0+int((i/nx)%nz);}
        int y(size_t i)const{return box.y0+int(i/(nx*nz));}
        template<class Probe>Sample get(int x,int y,int z,Probe& probe)const{
            if(contains(x,y,z)){
                const size_t i=index(x,y,z);
                return {flags.loaded(i),flags.transparent(i),values[i]};
            }
            const auto sample=probe(x,y,z);
            if(!sample.loaded)return sample;
            auto it=external.find({Light_Row_Frontier::chunk_of(x),y,z});
            const unsigned lane=uint32_t(x)&31u;
            return {true,sample.transparent,it==external.end()||!(it->second.present&(1u<<lane))
                ?sample.light:it->second.levels[lane]};
        }
        template<class Probe>bool can_propagate(int x,int y,int z,uint8_t next,Probe& probe)const{
            if(!next)return false;
            const auto s=get(x,y,z,probe);
            return s.loaded&&s.transparent&&next>s.light;
        }
        template<class Probe>uint32_t raise_row(int base,int y,int z,uint32_t bits,uint8_t level,Probe& probe){
            uint32_t changed=0;
            // Intersect the candidate word with the dense snapshot's extent
            // before touching the exterior. Use the packed optical mask to
            // reject opaque/unloaded cells as a group.
            if(y>=box.y0&&y<=box.y1&&z>=box.z0&&z<=box.z1){
                const int64_t start=std::max<int64_t>(base,box.x0),end=std::min<int64_t>(int64_t(base)+31,box.x1);
                if(start<=end){
                    const unsigned offset=unsigned(start-base),count=unsigned(end-start+1);
                    const uint32_t inside=uint32_t(((uint64_t{1}<<count)-1)<<offset);
                    const size_t i=index(int(start),y,z);
                    uint32_t candidates=(bits&inside)>>offset;
                    bits&=~inside;
                    candidates&=uint32_t(flags.transparent_word(i,count));
                    if(std::popcount(candidates)>=12)
                        changed|=Light_DOD::raise_masked_row(values.data()+i,candidates,level,count)<<offset;
                    else while(candidates){
                        const unsigned lane=std::countr_zero(candidates);candidates&=candidates-1;
                        if(values[i+lane]>=level)continue;
                        values[i+lane]=level;changed|=1u<<(lane+offset);
                    }
                }
            }
            if(!bits)return changed;
            const Key k{Light_Row_Frontier::chunk_of(base),y,z};
            auto it=external.find(k);
            // One hash lookup per row, not per voxel; no row is allocated
            // until an actual improvement is found.
            while(bits){
                const unsigned lane=std::countr_zero(bits);const uint32_t bit=1u<<lane;bits^=bit;
                if(it!=external.end()&&(it->second.present&bit)&&it->second.levels[lane]>=level)continue;
                const auto sample=probe(base+int(lane),y,z);
                if(!sample.loaded||!sample.transparent||sample.light>=level)continue;
                if(it==external.end())it=external.try_emplace(k).first;
                it->second.present|=bit;it->second.levels[lane]=level;changed|=bit;
            }
            return changed;
        }
        struct Shell{int out_x,out_y,out_z,in_x,in_y,in_z,dy;};
        size_t shell_count()const{return 2*(nx*ny+ny*nz+nx*nz);}
        Shell shell(size_t p)const{
            if(p<2*ny*nz){
                const bool positive=(p&1u)!=0;p/=2;
                const int y=box.y0+int(p/nz),z=box.z0+int(p%nz),x=positive?box.x1:box.x0;
                return {x+(positive?1:-1),y,z,x,y,z,0};
            }
            p-=2*ny*nz;
            if(p<2*nx*ny){
                const bool positive=(p&1u)!=0;p/=2;
                const int y=box.y0+int(p/nx),x=box.x0+int(p%nx),z=positive?box.z1:box.z0;
                return {x,y,z+(positive?1:-1),x,y,z,0};
            }
            p-=2*nx*ny;
            const bool positive=(p&1u)!=0;p/=2;
            const int z=box.z0+int(p/nx),x=box.x0+int(p%nx),y=positive?box.y1:box.y0;
            return {x,y+(positive?1:-1),z,x,y,z,positive?-1:1};
        }
    };
    void merge(Key key,Box box){
        auto [it,inserted]=m_pending.try_emplace(key,box);
        if(inserted) {
            try {m_order.push_back(key);}
            catch (...) {m_pending.erase(it);throw;}
        }
        else it->second.unite(box);
    }
    bool affects_active(Box changed) const noexcept {
        if(!m_work)return false;
        const Box b=m_work->box;
        // A full-strength sky ray may travel downward without attenuation.
        // Conservative vertical invalidation is needed even if the changed
        // chunk is below the scratch box; horizontal influence fades by 15.
        constexpr int64_t halo=16;
        return int64_t(changed.x0)<=int64_t(b.x1)+halo &&
               int64_t(changed.x1)>=int64_t(b.x0)-halo &&
               int64_t(changed.z0)<=int64_t(b.z1)+halo &&
               int64_t(changed.z1)>=int64_t(b.z0)-halo;
    }
    void restart(){
        const Key key=m_work->key;const Box box=m_work->box;merge(key,box);m_work.reset();
    }
    std::unordered_map<Key,Box,KeyHash> m_pending;
    std::deque<Key> m_order;
    std::optional<Work> m_work;
};
