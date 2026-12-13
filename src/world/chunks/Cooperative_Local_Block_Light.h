#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

// Destructive block-light rebuild computed off to the side and published in bounded
// batches. All calls are on Chunk_Manager's owner thread. No Chunk* survives a frame.
// A request is grouped by the chunk that contained its edited voxel. Multiple edits
// in that chunk merge into one (at most 62^3 for radius 15) calculation.
class Cooperative_Local_Block_Light {
public:
    struct Key {
        int x=0,y=0,z=0;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        size_t operator()(Key k) const noexcept {
            auto mix=[](uint32_t v){v ^=v>>16;v*=0x7feb352dU;v ^=v>>15;v*=0x846ca68bU;v ^=v>>16;return v;};
            return static_cast<size_t>(mix(static_cast<uint32_t>(k.x)) ^
                (uint64_t(mix(static_cast<uint32_t>(k.y)))<<1) ^
                (uint64_t(mix(static_cast<uint32_t>(k.z)))<<2));
        }
    };
    struct Box {
        int x0=0,y0=0,z0=0,x1=0,y1=0,z1=0;
        [[nodiscard]] bool intersects(Box b) const noexcept {
            return x0<=b.x1 && b.x0<=x1 && y0<=b.y1 && b.y0<=y1 && z0<=b.z1 && b.z0<=z1;
        }
        void unite(Box b) noexcept {
            x0=std::min(x0,b.x0);y0=std::min(y0,b.y0);z0=std::min(z0,b.z0);
            x1=std::max(x1,b.x1);y1=std::max(y1,b.y1);z1=std::max(z1,b.z1);
        }
    };
    struct Sample {
        bool loaded=false;
        bool transparent=false;
        uint8_t emission=0;
        uint8_t light=0;
    };

    void clear() { m_pending.clear();m_order.clear();m_work.reset(); }
    [[nodiscard]] bool empty() const {return m_pending.empty()&&!m_work;}
    [[nodiscard]] size_t pending() const {return m_pending.size()+(m_work?1u:0u);}

    void enqueue(Key key, Box box) {
        if (box.x0>box.x1 || box.y0>box.y1 || box.z0>box.z1) return;
        // Invalidation is required even if a calculation has already started:
        // its snapshot may have read old blocks or stale shell lighting.
        if (m_work && m_work->box.intersects(box)) {
            const Key old_key=m_work->key;
            const Box old_box=m_work->box;
            merge_pending(old_key,old_box);
            m_work.reset();
        }
        merge_pending(key,box);
    }

    // If the chunk table changes, the pending scratch calculation must not use
    // an outdated set of resident sections. Restart from world coordinates.
    void residency_changed() {
        if (m_work) {
            const auto key=m_work->key;const auto box=m_work->box;
            merge_pending(key,box);m_work.reset();
        }
    }

    // A distant chunk arrival/eviction must not restart an unrelated local job.
    // Caller supplies world-space bounds of exactly the changing chunk.
    void residency_changed(Box changed) {
        if(m_work && m_work->box.intersects(changed))residency_changed();
    }

    // probe(wx,wy,wz) -> Sample; publish(wx,wy,wz,new_level) -> void.
    // The caller marks dirty meshes and compacts lights after the final phase.
    // The time budget is SOFT: one probe/publish cannot be interrupted.
    template<class Probe,class Publish>
    size_t advance(size_t max_operations, std::chrono::steady_clock::time_point deadline,
                   Probe&& probe, Publish&& publish) {
        if (!max_operations) return 0;
        size_t operations=0;
        while (operations<max_operations) {
            if (!m_work) {
                if (m_order.empty()) break;
                const Key key=m_order.front();
                auto it=m_pending.find(key);
                if (it==m_pending.end()) {m_order.pop_front();continue;}
                const Box bounds=it->second;
                m_work.emplace(key,bounds);
                m_pending.erase(it);m_order.pop_front();
            }
            Work& w=*m_work;
            if (w.phase==Stage::Scan) {
                if(w.cursor==w.values.size()){w.phase=Stage::Shell;w.cursor=0;continue;}
                const size_t i=w.cursor++;
                const Sample s=probe(w.scan_x,w.scan_y,w.scan_z);
                w.step_scan();
                if(s.loaded){
                    w.flags[i]=uint8_t(1u|(s.transparent?2u:0u));
                    w.values[i]=std::min<uint8_t>(15,s.emission);
                    w.enqueue(i,w.values[i]);
                }
                ++operations;
            } else if(w.phase==Stage::Shell) {
                if(w.cursor==w.shell_count()) {w.phase=Stage::Flood;w.cursor=0;continue;}
                const auto [outside_x,outside_y,outside_z,inner_index]=w.shell(w.cursor++);
                const Sample outside=probe(outside_x,outside_y,outside_z);
                if(outside.loaded && outside.light>1 && (w.flags[inner_index]&2u)) {
                    const uint8_t candidate=static_cast<uint8_t>(std::min<uint8_t>(15,outside.light)-1);
                    if(candidate>w.values[inner_index]){
                        w.values[inner_index]=candidate;
                        w.enqueue(inner_index,candidate);
                    }
                }
                ++operations;
            } else if(w.phase==Stage::Flood) {
                // All incoming seeds were collected before flooding. Each
                // step decreases the level, so the strongest entry wins and
                // weaker duplicates never scan their six neighbours.
                while(w.level>1 && w.frontier[w.level].empty())--w.level;
                if(w.level<=1) {
                    w.phase=Stage::Publish;w.cursor=0;
                    w.scan_x=w.box.x0;w.scan_y=w.box.y0;w.scan_z=w.box.z0;
                    continue;
                }
                auto& bucket=w.frontier[w.level];
                const size_t i=bucket.back();
                bucket.pop_back();
                if(w.values[i]==w.level){
                    const size_t x=i%w.nx, row=i/w.nx, z=row%w.nz, y=row/w.nz;
                    const uint8_t next=uint8_t(w.level-1);
                    auto visit=[&](size_t j){
                        if((w.flags[j]&2u) && next>w.values[j]){
                            w.values[j]=next;
                            w.enqueue(j,next);
                        }
                    };
                    if(x>0)visit(i-1);
                    if(x+1<w.nx)visit(i+1);
                    if(z>0)visit(i-w.nx);
                    if(z+1<w.nz)visit(i+w.nx);
                    const size_t plane=w.nx*w.nz;
                    if(y>0)visit(i-plane);
                    if(y+1<w.ny)visit(i+plane);
                }
                ++operations;
            } else {
                if(w.cursor==w.values.size()) {m_work.reset();continue;}
                const size_t i=w.cursor++;
                if(w.flags[i]&1u)publish(w.scan_x,w.scan_y,w.scan_z,w.values[i]);
                w.step_scan();
                ++operations;
            }
            if((operations&63u)==0u && std::chrono::steady_clock::now()>=deadline)break;
        }
        return operations;
    }
private:
    enum class Stage:uint8_t {Scan,Shell,Flood,Publish};
    struct Work {
        Key key;Box box;
        size_t nx,ny,nz,cursor=0;
        int scan_x,scan_y,scan_z;
        uint8_t level=15;
        Stage phase=Stage::Scan;
        std::vector<uint8_t> values,flags;
        std::array<std::vector<uint32_t>,16> frontier;
        Work(Key k,Box b):key(k),box(b),nx(size_t(int64_t(b.x1)-b.x0+1)),
            ny(size_t(int64_t(b.y1)-b.y0+1)),nz(size_t(int64_t(b.z1)-b.z0+1)),
            scan_x(b.x0),scan_y(b.y0),scan_z(b.z0),
            values(nx*ny*nz),flags(nx*ny*nz){}
        void enqueue(size_t i,uint8_t strength) {
            if(strength>1)frontier[strength].push_back(static_cast<uint32_t>(i));
        }
        void step_scan() noexcept {
            if(scan_x<box.x1){++scan_x;return;}
            scan_x=box.x0;
            if(scan_z<box.z1){++scan_z;return;}
            scan_z=box.z0;
            if(scan_y<box.y1)++scan_y;
        }
        size_t index(int x,int y,int z)const {
            return (size_t(y-box.y0)*nz+size_t(z-box.z0))*nx+size_t(x-box.x0);
        }
        size_t shell_count() const {return 2*(nx*ny+ny*nz+nx*nz);}
        struct Shell {int x,y,z;size_t inside;};
        Shell shell(size_t p)const {
            // Each face has a corresponding, immediately adjacent interior cell.
            if(p<2*ny*nz){
                const bool positive=(p&1u)!=0;p/=2;
                const int yy=box.y0+int(p/nz),zz=box.z0+int(p%nz);
                const int xx=positive?box.x1:box.x0;
                return {xx+(positive?1:-1),yy,zz,index(xx,yy,zz)};
            }
            p-=2*ny*nz;
            if(p<2*nx*ny){
                const bool positive=(p&1u)!=0;p/=2;
                const int yy=box.y0+int(p/nx),xx=box.x0+int(p%nx);
                const int zz=positive?box.z1:box.z0;
                return {xx,yy,zz+(positive?1:-1),index(xx,yy,zz)};
            }
            p-=2*nx*ny;
            const bool positive=(p&1u)!=0;p/=2;
            const int zz=box.z0+int(p/nx),xx=box.x0+int(p%nx);
            const int yy=positive?box.y1:box.y0;
            return {xx,yy+(positive?1:-1),zz,index(xx,yy,zz)};
        }
    };
    void merge_pending(Key key,Box box) {
        auto [it,inserted]=m_pending.try_emplace(key,box);
        if(inserted) {
            try {m_order.push_back(key);}
            catch (...) {m_pending.erase(it);throw;}
        }
        else it->second.unite(box);
    }
    std::unordered_map<Key,Box,KeyHash> m_pending;
    std::deque<Key> m_order;
    std::optional<Work> m_work;
};
