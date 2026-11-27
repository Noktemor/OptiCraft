#pragma once
#include "world/generation/Gpu_Village_Terrain_Bridge.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

// Stage165 — bounded, sparse physical atlas allocator for the GPU village
// terrain/hydrology bridge. This is a HOST SUBMISSION CONTRACT; Vulkan memory
// allocation, barriers and queue submission are intentionally left to the
// renderer that owns the device. No terrain pixels cross back to the CPU.
//
// All timeline values below refer to ONE monotonically increasing Vulkan
// timeline semaphore (or a serialised equivalent fence epoch). The caller
// MUST only submit a signal after successfully queuing its GPU work and must
// call advance() only with a value confirmed complete by the device. Do not
// share this instance between worlds, dimensions, or worldgen seeds.
//
// request -> GPU pack(slot) -> submit_upload(ticket, signal) -> advance(signal)
// -> certify(ticket, source_valid) -> snapshot(reader_signal) -> queue GPU sampling with copied metadata.
// The caller owns immutable per-submission metadata storage until that reader
// signal completes. The snapshot pins every referenced physical slot until
// then, including slots later retired/replaced. Never mutate atlas bytes by
// any other path while a referenced reader may be executing.
namespace Gpu_Village_Tile_Residency {
using Bridge = Gpu_Village_Terrain_Bridge::Tile;
using Coordinate = std::pair<int32_t,int32_t>; // chunk_x,chunk_z

struct Ticket {
    int32_t chunk_x=0,chunk_z=0;
    uint32_t slot=std::numeric_limits<uint32_t>::max();
    uint64_t generation=0;
    explicit operator bool() const noexcept {return generation!=0;}
};
struct Snapshot {
    std::vector<Bridge> tiles; // strictly sorted (z,x); slots may have holes
    uint32_t atlas_capacity=0; // physical slot count, NOT tiles.size()
    uint64_t reader_signal=0;
};
class Atlas final {
public:
    explicit Atlas(uint32_t capacity):slots_(capacity){
        if(capacity==0 || capacity>Gpu_Village_Terrain_Bridge::max_tiles)
            throw std::invalid_argument("Gpu Village Tile Atlas: capacity out of range");
    }
    uint32_t capacity() const noexcept {return static_cast<uint32_t>(slots_.size());}
    uint64_t completed() const noexcept {return completed_;}
    size_t resident_count() const noexcept {return published_.size();}
    size_t pending_count() const noexcept {return pending_.size();}

    // Keeps an old ready tile visible while replacement data are written to a
    // different physical slot. Returns nullopt when no safe slot is free.
    std::optional<Ticket> request(int32_t chunk_x,int32_t chunk_z){
        if(!valid_coordinate(chunk_x,chunk_z))return std::nullopt;
        Coordinate key{chunk_x,chunk_z};
        if(pending_.contains(key))return std::nullopt;
        for(uint32_t slot=0;slot<capacity();++slot){
            auto& r=slots_[slot];
            if(r.state!=State::Free)continue;
            if(++r.generation==0)++r.generation;
            r.key=key;r.state=State::Reserved;r.write_done=0;r.last_reader=0;
            pending_.emplace(key,slot);
            return Ticket{chunk_x,chunk_z,slot,r.generation};
        }
        return std::nullopt;
    }

    bool submit_upload(const Ticket& ticket,uint64_t write_signal) noexcept {
        auto* r=lookup(ticket);
        if(!r || r->state!=State::Reserved || write_signal<=completed_)return false;
        r->write_done=write_signal;r->state=State::Uploading;
        return true;
    }

    // IMPORTANT: a completed GPU pack is NOT by itself proof that the terrain
    // or river source was valid. The caller must explicitly certify a clean
    // Stage164 Status.flags and compatible source world/seed/origin. In
    // particular, no bad or unverified data can silently displace a previous
    // valid version. A false certificate retires only the replacement.
    bool certify(const Ticket& ticket,bool valid) noexcept {
        auto* r=lookup(ticket);
        if(!r || r->state!=State::AwaitingCertificate || r->write_done>completed_)return false;
        auto p=pending_.find(r->key);
        if(p==pending_.end() || p->second!=ticket.slot)return false;
        if(valid){
            auto old=published_.find(r->key);
            if(old!=published_.end()){
                slots_[old->second].state=State::Retired;
                published_.erase(old);
            }
            published_.emplace(r->key,ticket.slot);
            r->state=State::Ready;
        }else{
            r->state=State::Retired;
        }
        pending_.erase(p);
        if(!valid && r->last_reader<=completed_ && r->write_done<=completed_)
            free(*r);
        return true;
    }

    // Evict both published and queued version, if present. An in-flight write
    // is still retained until its completion signal; no cancel-as-free race.
    bool evict(int32_t chunk_x,int32_t chunk_z) noexcept {
        const Coordinate key{chunk_x,chunk_z};bool changed=false;
        if(auto p=pending_.find(key);p!=pending_.end()){
            auto& r=slots_[p->second];
            if(r.state==State::Reserved)free(r);
            else if(r.state==State::Uploading || r.state==State::AwaitingCertificate)r.state=State::Retired;
            pending_.erase(p);changed=true;
        }
        if(auto v=published_.find(key);v!=published_.end()){
            auto& r=slots_[v->second];r.state=State::Retired;
            published_.erase(v);changed=true;
        }
        return changed;
    }

    // Completed writes are held until explicit certification; only the old
    // published tile is visible in the meantime. Recycle retired slots after
    // their last writer/reader signal has actually completed.
    bool advance(uint64_t completed_value) noexcept {
        if(completed_value<completed_)return false;
        completed_=completed_value;
        for(auto& r:slots_){
            if(r.state==State::Uploading && r.write_done<=completed_)
                r.state=State::AwaitingCertificate;
            if(r.state==State::Retired && r.write_done<=completed_ && r.last_reader<=completed_)
                free(r);
        }
        return true;
    }

    // Read signal is registered BEFORE queue submission. If queue submission
    // fails, the slot remains conservatively pinned until an external reset;
    // the signal must eventually complete or the device must become idle.
    std::optional<Snapshot> snapshot(uint64_t reader_signal){
        if(reader_signal<=completed_)return std::nullopt;
        Snapshot result{{},capacity(),reader_signal};
        result.tiles.reserve(published_.size());
        for(const auto& [key,slot]:published_){
            auto& r=slots_[slot];
            if(r.state!=State::Ready)return std::nullopt;
            r.last_reader=std::max(r.last_reader,reader_signal);
            result.tiles.push_back(Bridge{key.first,key.second,slot,0});
        }
        std::sort(result.tiles.begin(),result.tiles.end(),[](const Bridge& a,const Bridge& b){
            return a.chunk_z<b.chunk_z || (a.chunk_z==b.chunk_z && a.chunk_x<b.chunk_x);
        });
        return result;
    }

    bool ready(int32_t x,int32_t z) const noexcept {return published_.contains({x,z});}
    bool matches(const Ticket& t) const noexcept {return lookup(t)!=nullptr;}

private:
    enum class State : uint8_t {Free,Reserved,Uploading,AwaitingCertificate,Ready,Retired};
    struct Record {
        Coordinate key{0,0};
        uint64_t generation=0,write_done=0,last_reader=0;
        State state=State::Free;
    };
    std::vector<Record> slots_;
    std::map<Coordinate,uint32_t> pending_,published_;
    uint64_t completed_=0;
    static bool valid_coordinate(int32_t x,int32_t z) noexcept {
        using namespace Gpu_Village_Terrain_Bridge;
        return int64_t(x)*tile_side>=-100000000 && int64_t(x)*tile_side+tile_side<=100000000 &&
               int64_t(z)*tile_side>=-100000000 && int64_t(z)*tile_side+tile_side<=100000000;
    }
    Record* lookup(const Ticket& t) noexcept {
        if(t.slot>=capacity() || !t.generation)return nullptr;
        auto& r=slots_[t.slot];
        return r.generation==t.generation && r.state!=State::Free &&
            r.key==Coordinate{t.chunk_x,t.chunk_z}?&r:nullptr;
    }
    const Record* lookup(const Ticket& t) const noexcept {
        return const_cast<Atlas*>(this)->lookup(t);
    }
    static void free(Record& r) noexcept {
        // Generation is intentionally not cleared (ABA protection).
        r.key={0,0};r.write_done=0;r.last_reader=0;r.state=State::Free;
    }
};
}
