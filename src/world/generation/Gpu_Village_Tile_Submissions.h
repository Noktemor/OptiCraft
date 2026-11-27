#pragma once
#include "world/generation/Gpu_Village_Tile_Residency.h"
#include <cstdint>
#include <map>
#include <limits>
#include <optional>
#include <utility>

// Stage166: single-queue, single-in-flight Vulkan fence epoch bridge.
// The owning renderer is the ONLY authority for submission/completion:
// begin() reserves a slot before commands are recorded; submitted() MUST be
// called only after a successful vkQueueSubmit; completed() MUST be called only
// after vkGetFenceStatus/VkWaitForFences confirms that exact submission.
// This class does not infer completion from frame number or command recording.
// No snapshots/reader leases are created until the village-sampling command
// recorder (later stage) can register its own real GPU completion epochs.
namespace Gpu_Village_Tile_Submissions {
class Coordinator final {
public:
    explicit Coordinator(uint32_t capacity):atlas_(capacity){}
    uint32_t capacity()const noexcept{return atlas_.capacity();}
    size_t resident_count()const noexcept{return atlas_.resident_count();}
    uint64_t completed_epoch()const noexcept{return atlas_.completed();}
    bool ready(int32_t x,int32_t z)const noexcept{return atlas_.ready(x,z);}
    bool has_recording()const noexcept{return recording_.has_value();}
    bool has_submitted()const noexcept{return submitted_.has_value();}
    bool has_reader()const noexcept{return reader_.has_value();}
    bool reader_submitted()const noexcept{return readerSubmitted_;}
    uint64_t latest_epoch()const noexcept{return last_epoch_;}
    // Stage167: reader snapshots are immutable and pin their atlas slots until
    // a matching GPU fence has completed. Single-reader mode deliberately
    // serialises writes with sampling; this is conservative but race-free.
    std::optional<Gpu_Village_Tile_Residency::Snapshot> begin_reader(uint64_t epoch){
        if(recording_||submitted_||reader_||!atlas_.resident_count()||
           epoch<=last_epoch_||epoch<=atlas_.completed())return std::nullopt;
        auto snap=atlas_.snapshot(epoch);
        if(!snap || snap->tiles.empty() ||
           !Gpu_Village_Terrain_Bridge::valid_tiles(snap->tiles,snap->atlas_capacity))return std::nullopt;
        reader_=*snap;readerSubmitted_=false;return snap;
    }
    // Must be called ONLY after a successful submission of commands that
    // read BOTH the immutable Tile[] buffer and the same packed atlas.
    bool submit_reader(uint64_t epoch)noexcept{
        if(!reader_||readerSubmitted_||reader_->reader_signal!=epoch||epoch<=last_epoch_)return false;
        readerSubmitted_=true;last_epoch_=epoch;return true;
    }
    // Owner has positively confirmed the exact reader submission's fence.
    bool complete_reader(uint64_t epoch)noexcept{
        if(!reader_||!readerSubmitted_||reader_->reader_signal!=epoch)return false;
        if(!atlas_.advance(epoch))return false;
        reader_.reset();readerSubmitted_=false;return true;
    }
    // Only before queue submission. No Vulkan work references the metadata;
    // consuming the reserved epoch is safe because no writer is in flight.
    bool cancel_reader()noexcept{
        if(!reader_||readerSubmitted_)return false;
        const uint64_t epoch=reader_->reader_signal;
        if(!atlas_.advance(epoch))return false;
        last_epoch_=epoch;reader_.reset();return true;
    }
    std::optional<Gpu_Village_Tile_Residency::Ticket> recording()const noexcept{return recording_;}

    // One recorder/queue at a time. Already-published tiles need no repacking.
    // LRU evictions are safe only because all published reader leases are owned
    // by Atlas; a still-pinned slot won't be recycled after eviction.
    bool begin(int32_t x,int32_t z){
        if(recording_||submitted_||reader_)return false;
        const Key key{x,z};
        if(int64_t(x)*Gpu_Village_Terrain_Bridge::tile_side<-100000000 || int64_t(x)*Gpu_Village_Terrain_Bridge::tile_side+Gpu_Village_Terrain_Bridge::tile_side>100000000 ||
           int64_t(z)*Gpu_Village_Terrain_Bridge::tile_side<-100000000 || int64_t(z)*Gpu_Village_Terrain_Bridge::tile_side+Gpu_Village_Terrain_Bridge::tile_side>100000000)return false;
        if(atlas_.ready(x,z)){touch(key);return false;}
        auto ticket=atlas_.request(x,z);
        if(!ticket){
            // Only evict a published entry. Never evict a queued writer just
            // to bypass backpressure, nor evict when coordinates are invalid.
            if(lru_.empty())return false;
            auto oldest=lru_.begin();
            for(auto i=lru_.begin();i!=lru_.end();++i)
                if(i->second<oldest->second)oldest=i;
            atlas_.evict(oldest->first.first,oldest->first.second);
            lru_.erase(oldest);
            atlas_.advance(atlas_.completed());
            ticket=atlas_.request(x,z);
        }
        if(!ticket)return false;
        recording_=*ticket;return true;
    }
    void cancel()noexcept{
        if(!recording_)return;
        atlas_.evict(recording_->chunk_x,recording_->chunk_z);
        recording_.reset();
    }
    // Signal is a monotonically increasing token representing THIS Vulkan
    // submission fence, not a raw fence handle or a CPU frame counter.
    bool submitted(uint64_t epoch)noexcept{
        if(!recording_||submitted_||epoch<=atlas_.completed()||epoch<=last_epoch_)return false;
        if(!atlas_.submit_upload(*recording_,epoch))return false;
        submitted_=recording_;recording_.reset();last_epoch_=epoch;return true;
    }
    bool completed(uint64_t epoch,bool status_ok,bool sources_match)noexcept{
        if(!submitted_||epoch!=last_epoch_||!atlas_.advance(epoch))return false;
        const auto ticket=*submitted_;
        const bool accepted=atlas_.certify(ticket,status_ok&&sources_match);
        if(accepted && status_ok && sources_match)
            touch({ticket.chunk_x,ticket.chunk_z});
        submitted_.reset();return accepted;
    }
    // Atlas never exports a snapshot here: consumers do not yet have
    // per-submission immutable metadata buffers or reader completion fences.
private:
    using Key=Gpu_Village_Tile_Residency::Coordinate;
    void touch(Key key){lru_[key]=++clock_;}
    Gpu_Village_Tile_Residency::Atlas atlas_;
    std::optional<Gpu_Village_Tile_Residency::Ticket> recording_,submitted_;
    std::optional<Gpu_Village_Tile_Residency::Snapshot> reader_;
    bool readerSubmitted_=false;
    std::map<Key,uint64_t> lru_;
    uint64_t last_epoch_=0,clock_=0;
};
}
