#pragma once
#include "world/storage/Inventory_Codec.h"
#include <map>

namespace World_Transaction {
// Stage only; never mutate live world. Reader must read the immutable base
// checkpoint, with outer nullopt = unavailable and inner nullopt = absent.
// A whole batch must be all-before or all-after. Mixed is not a valid atomic
// checkpoint. Replaying an entire overlapping prefix requires the original base.
using Object_State=std::optional<std::string>;
using Read_State=std::optional<Object_State>;
using Replay_Overlay=std::map<Key,Object_State>;
enum class Replay_Status { Ready, Invalid, Unsupported, Unavailable, Conflict, Failed };
struct Replay_Result {
    Replay_Status status=Replay_Status::Failed;
    size_t applied=0,already_applied=0;
    Replay_Overlay overlay;
};
inline bool supported(Domain d) noexcept {return d==Domain::Block||d==Domain::Player_Inventory;}
inline bool valid_replay_state(Domain d,const Object_State& s) noexcept {
    if(!s)return false;
    if(d==Domain::Player_Inventory)return Inventory_Codec::decode(*s).has_value();
    if(d==Domain::Block)return block_state(*s).has_value(); // world-specific coordinates/IDs validated by future adapter
    return false;
}
template<class Reader>
Replay_Result stage_replay(const std::vector<Batch>& batches,Reader&& read) noexcept {
    try{
        Replay_Result out;
        if(batches.size()>World_Wal::max_batches)return {Replay_Status::Invalid};
        size_t total=0;
        for(const auto& b:batches){
            auto wire=encode(b);if(!wire||wire->size()>World_Wal::max_bytes-total)return {Replay_Status::Invalid};total+=wire->size();
            bool before=false,after=false;
            for(const auto& c:b){
                if(!supported(c.key.domain))return {Replay_Status::Unsupported};
                if(!valid_replay_state(c.key.domain,c.before)||!valid_replay_state(c.key.domain,c.after))return {Replay_Status::Invalid};
                const auto it=out.overlay.find(c.key);
                if(it!=out.overlay.end()){
                    if(it->second==c.before)before=true;else if(it->second==c.after)after=true;else return {Replay_Status::Conflict};
                }else{
                    Read_State s=read(c.key);if(!s)return {Replay_Status::Unavailable};
                    if(*s==c.before)before=true;else if(*s==c.after)after=true;else return {Replay_Status::Conflict};
                }
                if(before&&after)return {Replay_Status::Conflict};
            }
            // Retain even already-applied states to avoid reading base twice.
            for(const auto& c:b)out.overlay.insert_or_assign(c.key,c.after);
            if(before)++out.applied;else ++out.already_applied;
        }
        out.status=Replay_Status::Ready;return out;
    }catch(...){return {Replay_Status::Failed};}
}
template<class Reader>
Replay_Result stage_wal(const World_Wal& wal,Reader&& read) noexcept {
    auto batches=read_all(wal);if(!batches)return {Replay_Status::Invalid};
    return stage_replay(*batches,std::forward<Reader>(read));
}
} // namespace World_Transaction
