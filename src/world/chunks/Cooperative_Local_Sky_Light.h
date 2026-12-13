#pragma once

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
    struct Node {int x=0,y=0,z=0;uint8_t level=0;};

    void clear() {m_pending.clear();m_order.clear();m_work.reset();}
    bool empty() const noexcept {return m_pending.empty()&&!m_work;}
    size_t pending() const noexcept {return m_pending.size()+(m_work?1u:0u);}
    void enqueue(Key key,Box box) {
        if(box.x0>box.x1||box.y0>box.y1||box.z0>box.z1)return;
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
                if(w.cursor==w.values.size()){w.stage=Stage::Seed;w.cursor=0;continue;}
                const size_t i=w.cursor++;
                const int x=w.x(i),y=w.y(i),z=w.z(i);
                const auto s=probe(x,y,z);
                if(s.loaded){
                    w.flags[i]=uint8_t(1u|(s.transparent?2u:0u));
                    w.original[i]=s.light;
                    const auto col=size_t(z-w.box.z0)*w.nx+size_t(x-w.box.x0);
                    w.values[i]=uint8_t(y>w.top[col]?15:0);
                }
                break;
            }
            case Stage::Seed: {
                if(w.cursor==w.values.size()){w.stage=Stage::Shell;w.cursor=0;continue;}
                const size_t i=w.cursor++;
                const uint8_t level=w.values[i];
                if((w.flags[i]&1u)&&level>1){
                    const size_t xIndex=i%w.nx,row=i/w.nx,zIndex=row%w.nz;
                    const auto accepts=[&](size_t j){
                        return (w.flags[j]&2u) && level-1>w.values[j];
                    };
                    // Most direct-sky cells have four neighbours already
                    // lit. Test the dense field by index; only the rim may
                    // sample beyond our snapshot through the world owner.
                    bool found=(xIndex+1<w.nx && accepts(i+1)) ||
                               (xIndex!=0 && accepts(i-1)) ||
                               (zIndex+1<w.nz && accepts(i+w.nx)) ||
                               (zIndex!=0 && accepts(i-w.nx));
                    const bool rim=xIndex==0 || xIndex+1==w.nx || zIndex==0 || zIndex+1==w.nz;
                    if(found || rim){
                        const int x=w.box.x0+int(xIndex),y=w.box.y0+int(row/w.nz),z=w.box.z0+int(zIndex);
                        found=found ||
                            (xIndex+1==w.nx && w.can_propagate(x+1,y,z,level-1,probe)) ||
                            (xIndex==0 && w.can_propagate(x-1,y,z,level-1,probe)) ||
                            (zIndex+1==w.nz && w.can_propagate(x,y,z+1,level-1,probe)) ||
                            (zIndex==0 && w.can_propagate(x,y,z-1,level-1,probe));
                        if(found)w.frontier.push_back({x,y,z,level});
                    }
                }
                break;
            }
            case Stage::Shell: {
                if(w.cursor==w.shell_count()){w.stage=Stage::Flood;w.cursor=0;continue;}
                const auto sh=w.shell(w.cursor++);
                const auto source=w.get(sh.out_x,sh.out_y,sh.out_z,probe);
                if(source.loaded&&source.light>1){
                    const uint8_t next=Sky_Light_Rules::propagate(source.light,sh.dy<0,true);
                    if(w.can_propagate(sh.in_x,sh.in_y,sh.in_z,next,probe))
                        w.frontier.push_back({sh.out_x,sh.out_y,sh.out_z,source.light});
                }
                break;
            }
            case Stage::Flood: {
                if(w.head==w.frontier.size()){
                    w.stage=Stage::PublishInside;w.cursor=0;
                    w.frontier.clear();w.head=0;continue;
                }
                const Node node=w.frontier[w.head++];
                if(node.level>1){
                    static constexpr int dx[]={1,-1,0,0,0,0};
                    static constexpr int dy[]={0,0,1,-1,0,0};
                    static constexpr int dz[]={0,0,0,0,1,-1};
                    for(int d=0;d<6;++d){
                        const int64_t nx=int64_t(node.x)+dx[d],ny=int64_t(node.y)+dy[d],nz=int64_t(node.z)+dz[d];
                        if(nx<std::numeric_limits<int>::min()||nx>std::numeric_limits<int>::max()||
                           ny<std::numeric_limits<int>::min()||ny>std::numeric_limits<int>::max()||
                           nz<std::numeric_limits<int>::min()||nz>std::numeric_limits<int>::max())continue;
                        const uint8_t next=Sky_Light_Rules::propagate(node.level,dy[d]<0,true);
                        if(next==0||!w.can_propagate(int(nx),int(ny),int(nz),next,probe))continue;
                        w.put(int(nx),int(ny),int(nz),next);
                        w.frontier.push_back({int(nx),int(ny),int(nz),next});
                    }
                }
                // Compact processed queue prefix periodically, without breaking any pointers.
                if(w.head>=16384&&w.head*2>=w.frontier.size()){
                    w.frontier.erase(w.frontier.begin(),w.frontier.begin()+std::ptrdiff_t(w.head));w.head=0;
                }
                break;
            }
            case Stage::PublishInside: {
                if(w.cursor==w.values.size()){
                    w.stage=Stage::PublishOutside;w.cursor=0;
                    w.external_iter=w.external.begin();continue;
                }
                const size_t i=w.cursor++;
                if((w.flags[i]&1u)&&w.values[i]!=w.original[i])
                    publish(w.x(i),w.y(i),w.z(i),w.values[i]);
                break;
            }
            case Stage::PublishOutside: {
                if(w.external_iter==w.external.end()){m_work.reset();continue;}
                const auto entry=*w.external_iter++;
                // Out-of-box values are captured from the source world only when
                // first changed.  Publishing doesn't depend on stored Chunk*.
                if(entry.second!=probe(entry.first.x,entry.first.y,entry.first.z).light)
                    publish(entry.first.x,entry.first.y,entry.first.z,entry.second);
                break;
            }
            }
            ++operations;
            if((operations&63u)==0u&&std::chrono::steady_clock::now()>=deadline)break;
        }
        return operations;
    }
private:
    enum class Stage:uint8_t{Heights,Scan,Seed,Shell,Flood,PublishInside,PublishOutside};
    struct Work{
        Key key;Box box;size_t nx,ny,nz,cursor=0,head=0;
        Stage stage=Stage::Heights;
        std::vector<int> top;
        std::vector<uint8_t> values,original,flags;
        std::vector<Node> frontier;
        std::unordered_map<Key,uint8_t,KeyHash> external;
        std::unordered_map<Key,uint8_t,KeyHash>::iterator external_iter;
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
                return {bool(flags[i]&1u),bool(flags[i]&2u),values[i]};
            }
            const auto sample=probe(x,y,z);
            if(!sample.loaded)return sample;
            auto it=external.find({x,y,z});
            return {true,sample.transparent,it==external.end()?sample.light:it->second};
        }
        template<class Probe>bool can_propagate(int x,int y,int z,uint8_t next,Probe& probe)const{
            if(!next)return false;
            const auto s=get(x,y,z,probe);
            return s.loaded&&s.transparent&&next>s.light;
        }
        void put(int x,int y,int z,uint8_t light){
            if(contains(x,y,z))values[index(x,y,z)]=light;
            else external[{x,y,z}]=light;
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
