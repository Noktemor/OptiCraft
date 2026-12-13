#ifndef OPTICRAFT_DROPPED_ITEM_RESIDENCY_H
#define OPTICRAFT_DROPPED_ITEM_RESIDENCY_H

#include "utils/configs/Config_World.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <span>
#include <thread>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <iterator>
#include <map>
#include <list>
#include <memory>
#include <optional>
#include <sstream>
#include <type_traits>
#include <vector>
#include <glm/glm.hpp>

// Simulation-owner only. Scratch extents are not a second durable save: the
// regular world checkpoint streams their contents into the canonical snapshot.
namespace Dropped_Item_Residency {
using Key = std::array<int,3>;
inline std::optional<Key> key(glm::vec3 p) noexcept {
    Key result{};
    for(int i=0;i<3;++i){
        const double v=std::floor(double(p[i])/(i==1?Config::chunk_height:Config::chunk_size));
        if(!std::isfinite(v)||v<std::numeric_limits<int>::min()||v>std::numeric_limits<int>::max())return std::nullopt;
        result[i]=static_cast<int>(v);
    }
    return result;
}

// Codec uses the canonical per-item snapshot representation, not object bytes.
template<class Item,class Codec> class Store {
    static_assert(std::is_nothrow_move_constructible_v<Item> && std::is_nothrow_move_assignable_v<Item>);
    struct Extent { long offset; size_t bytes,count; uint64_t checksum; unsigned file=0; bool operator==(const Extent&) const = default; };
    struct Bucket { std::list<Item> ram; std::vector<Extent> disk; size_t disk_count=0; std::optional<uint64_t> edit_hold; };
    using Map=std::map<Key,Bucket>;
    Map buckets;
    struct Close { void operator()(std::FILE* f) const noexcept {if(f)std::fclose(f);} };
    std::array<std::unique_ptr<std::FILE,Close>,2> scratch;
    // Only the simulation owner changes live accounting and file roles.
    // The worker publishes physical high-water estimates independently.
    std::array<size_t,2> live_bytes{};
    std::array<std::atomic<size_t>,2> file_bytes{};
    unsigned write_file=0;
    std::optional<unsigned> retiring_file;
    std::optional<Key> compact_cursor;
    size_t compact_index=0;
    const size_t compact_threshold;
    std::FILE* (*open_scratch)();
    mutable std::mutex scratch_mutex;
    // One bounded copy in flight. RAM remains authoritative until the owner
    // accepts a completed extent; the worker never touches the bucket map.
    enum class Phase { Idle, Requested, Done, Stop };
    std::atomic<Phase> phase{Phase::Idle};
    std::thread worker;
    Key pending_key{};
    bool pending_valid=false;
    bool reset_before_write=false;
    enum class Operation { Write, Read, Relocate, Reclaim };
    unsigned job_file=0;
    size_t relocation_index=0;
    Operation operation=Operation::Write;
    Extent read_extent{};
    std::vector<Item> read_items;
    bool read_ok=false;
    std::vector<Item> job;
    std::optional<Extent> result;
    size_t on_disk=0;
    std::optional<Key> spill_cursor,prefetch_cursor,read_cursor,wake_cursor;
    uint64_t spill_epoch=0;
    static constexpr uint64_t edit_hold_ticks=20;
    static constexpr size_t batch_limit=256, byte_limit=3*1024*1024;
    static uint64_t hash(const std::string& data) noexcept {
        uint64_t h=14695981039346656037ull;
        for(unsigned char c:data){h^=c;h*=1099511628211ull;}return h;
    }
    static void reserve(std::vector<Item>& v,size_t n){
        if(n>v.max_size()-v.size())throw std::bad_alloc{};
        const auto needed=v.size()+n;
        if(needed<=v.capacity())return;
        const auto cap=v.capacity();
        v.reserve(std::max(needed,cap<=v.max_size()/2?std::max(size_t(4),cap*2):v.max_size()));
    }
    bool read_raw(const Extent& e,std::string& bytes,bool wait) const {
        if(e.bytes>byte_limit||e.count>batch_limit||e.file>=scratch.size())return false;
        bytes.resize(e.bytes);
        {
            std::unique_lock lock(scratch_mutex,std::defer_lock);
            if(wait)lock.lock();else if(!lock.try_lock())return false;
            if(!scratch[e.file])return false;
            auto* f=scratch[e.file].get();std::clearerr(f);
            if(std::fseek(f,e.offset,SEEK_SET)!=0||std::fread(bytes.data(),1,e.bytes,f)!=e.bytes)return false;
        }
        return hash(bytes)==e.checksum;
    }
    bool decode(const Extent& e,const Key& k,std::vector<Item>& out,bool wait=false) const {
        std::string bytes;
        if(!read_raw(e,bytes,wait))return false;
        std::istringstream in(std::move(bytes));
        reserve(out,e.count);
        for(size_t i=0;i<e.count;++i){Item item;if(!Codec::read(in,item)||key(item.position)!=k)return false;out.push_back(std::move(item));}
        in>>std::ws;return !in.bad()&&in.eof();
    }
    void release_disk(Bucket& b) noexcept {
        for(const auto& e:b.disk)live_bytes[e.file]-=e.bytes;
        on_disk-=b.disk_count;b.disk_count=0;
        std::vector<Extent>().swap(b.disk);
    }
    void invalidate(const Key& k) noexcept {if(pending_valid&&pending_key==k)pending_valid=false;}
    bool materialize(typename Map::iterator it){
        invalidate(it->first);
        auto& b=it->second;if(b.disk.empty())return true;
        try{
            std::list<Item> staged;
            for(const auto& e:b.disk){
                std::vector<Item> batch;
                if(!decode(e,it->first,batch))return false;
                for(auto& item:batch)staged.push_back(std::move(item));
            }
            staged.splice(staged.end(),b.ram);
            b.ram.swap(staged);release_disk(b);return true;
        }catch(const std::exception&){return false;}
    }
    bool wake_one(std::vector<Item>& active,typename Map::iterator it){
        auto& b=it->second;
        try { reserve(active,b.disk_count+b.ram.size()); }
        catch(const std::bad_alloc&){return false;}
        if(!materialize(it))return false;
        for(auto& item:b.ram)active.push_back(std::move(item));
        buckets.erase(it);return true;
    }
    std::optional<Extent> append_raw(const std::string& bytes,size_t count,uint64_t checksum,unsigned file,bool reset_file){
        std::lock_guard lock(scratch_mutex);
        auto& slot=scratch[file];
        if(reset_file){slot.reset();file_bytes[file].store(0,std::memory_order_relaxed);}
        if(!slot){slot.reset(open_scratch());if(!slot)return std::nullopt;}
        auto* f=slot.get();std::clearerr(f);
        if(std::fseek(f,0,SEEK_END)!=0)return std::nullopt;
        const long offset=std::ftell(f);
        if(offset<0||bytes.size()>static_cast<unsigned long>(std::numeric_limits<long>::max()-offset))return std::nullopt;
        // On partial failure the attempted end is an upper estimate. It can
        // trigger early maintenance but is never used to address live data.
        const size_t end=static_cast<size_t>(offset)+bytes.size();
        file_bytes[file].store(std::max(file_bytes[file].load(std::memory_order_relaxed),end),std::memory_order_relaxed);
        if(std::fwrite(bytes.data(),1,bytes.size(),f)!=bytes.size()||std::fflush(f)!=0)return std::nullopt;
        return Extent{offset,bytes.size(),count,checksum,file};
    }
    std::optional<Extent> write_batch(std::span<const Item> items,unsigned file,bool reset_file=false){
        try{
            std::ostringstream out;
            for(const auto& item:items)if(!Codec::write(out,item))return std::nullopt;
            auto bytes=std::move(out).str();if(bytes.empty()||bytes.size()>byte_limit)return std::nullopt;
            std::istringstream verify(bytes);
            for(const auto& item:items){Item decoded;if(!Codec::read(verify,decoded)||!Codec::equal(decoded,item))return std::nullopt;}
            verify>>std::ws;if(verify.bad()||!verify.eof())return std::nullopt;
            return append_raw(bytes,items.size(),hash(bytes),file,reset_file);
        }catch(const std::exception&){return std::nullopt;}
    }
    std::optional<Extent> relocate_batch(const Extent& source,unsigned file){
        try{
            std::string bytes;
            if(!read_raw(source,bytes,true))return std::nullopt;
            return append_raw(bytes,source.count,source.checksum,file,false);
        }catch(const std::exception&){return std::nullopt;}
    }
    void publish(Bucket& b,const Extent& e) noexcept {
        // Capacity reserved on the owner before enqueue; only this owner can publish.
        b.disk.push_back(e);b.disk_count+=e.count;on_disk+=e.count;live_bytes[e.file]+=e.bytes;
        for(size_t i=0;i<e.count;++i)b.ram.pop_front();
    }
    typename Map::iterator next_bucket(){
        auto it=spill_cursor?buckets.upper_bound(*spill_cursor):buckets.begin();
        if(it==buckets.end())it=buckets.begin();
        if(it!=buckets.end())spill_cursor=it->first;
        return it;
    }
    void run_worker() noexcept {
        for(;;){
            auto p=phase.load(std::memory_order_acquire);
            if(p==Phase::Stop)return;
            if(p!=Phase::Requested){phase.wait(p,std::memory_order_acquire);continue;}
            if(operation==Operation::Write)result=write_batch(job,job_file,reset_before_write);
            else if(operation==Operation::Relocate)result=relocate_batch(read_extent,job_file);
            else if(operation==Operation::Reclaim){
                std::lock_guard lock(scratch_mutex);
                scratch[job_file].reset();file_bytes[job_file].store(0,std::memory_order_relaxed);
            }else {
                try { read_ok=decode(read_extent,pending_key,read_items,true); }
                catch(const std::exception&) { read_ok=false; }
            }
            phase.store(Phase::Done,std::memory_order_release);phase.notify_all();
        }
    }
    void stop_worker() noexcept {
        if(worker.joinable()){
            // Only lifecycle operations wait (world close/load/destruction).
            while(phase.load(std::memory_order_acquire)==Phase::Requested)phase.wait(Phase::Requested,std::memory_order_acquire);
            phase.store(Phase::Stop,std::memory_order_release);phase.notify_all();worker.join();
        }
        pending_valid=false;std::vector<Item>().swap(job);std::vector<Item>().swap(read_items);result.reset();read_ok=false;
        phase.store(Phase::Idle,std::memory_order_relaxed);
    }
    bool request_read(typename Map::iterator it){
        if(it==buckets.end()||it->second.disk.empty()||phase.load(std::memory_order_acquire)!=Phase::Idle)return false;
        try {
            if(!worker.joinable())worker=std::thread([this]{run_worker();});
            operation=Operation::Read;pending_key=it->first;pending_valid=true;
            read_extent=it->second.disk.back();read_items.clear();read_ok=false;
            read_cursor=it->first;
            phase.store(Phase::Requested,std::memory_order_release);phase.notify_all();return true;
        }catch(const std::exception&){return false;}
    }
    // Read from the last extent first, so the canonical order (disk prefix,
    // RAM tail) remains identical even during a partially completed wake.
    bool publish_read(Bucket& b){
        if(!read_ok||b.disk.empty()||read_items.size()!=read_extent.count)return false;
        const auto& e=b.disk.back();
        if(e!=read_extent)return false;
        // Stage only this extent; do not shift the already decoded tail.
        // On allocation failure the disk extent remains authoritative.
        std::list<Item> staged;
        try{for(auto& item:read_items)staged.push_back(std::move(item));}
        catch(const std::exception&){return false;}
        b.ram.splice(b.ram.begin(),staged);
        b.disk_count-=e.count;on_disk-=e.count;live_bytes[e.file]-=e.bytes;b.disk.pop_back();
        if(b.disk.empty())std::vector<Extent>().swap(b.disk);
        return true;
    }
    // Select the next key in a circular order, independent of loaded-set order.
    void consider_key(typename Map::iterator it,typename Map::iterator& candidate,const std::optional<Key>& cursor){
        if(candidate==buckets.end()){candidate=it;return;}
        const bool after= !cursor||it->first>*cursor;
        const bool best_after= !cursor||candidate->first>*cursor;
        if((after&&!best_after)||(after==best_after&&it->first<candidate->first))candidate=it;
    }
    // One key and at most 32 extent descriptors inspected per service call.
    // Rotation never copies or enumerates the world in a single tick.
    bool request_compaction(){
        if(phase.load(std::memory_order_acquire)!=Phase::Idle)return false;
        try{
            if(!retiring_file){
                const auto bytes=file_bytes[write_file].load(std::memory_order_relaxed);
                if(bytes<compact_threshold||!bytes||live_bytes[write_file]>bytes/2)return false;
                retiring_file=write_file;write_file=1-write_file;
                compact_cursor.reset();compact_index=0;
            }
            const auto old=*retiring_file;
            if(!worker.joinable())worker=std::thread([this]{run_worker();});
            if(!live_bytes[old]){
                operation=Operation::Reclaim;job_file=old;pending_valid=false;
            }else{
                auto it=compact_cursor?buckets.lower_bound(*compact_cursor):buckets.begin();
                if(it==buckets.end()){compact_cursor.reset();compact_index=0;return false;}
                if(!compact_cursor||it->first!=*compact_cursor){compact_cursor=it->first;compact_index=0;}
                const auto& disk=it->second.disk;
                size_t inspected=0;
                while(compact_index<disk.size()&&inspected++<32){
                    const auto index=compact_index++;
                    if(disk[index].file!=old)continue;
                    operation=Operation::Relocate;job_file=write_file;pending_key=it->first;pending_valid=true;
                    relocation_index=index;read_extent=disk[index];
                    phase.store(Phase::Requested,std::memory_order_release);phase.notify_all();return true;
                }
                if(compact_index>=disk.size()){
                    ++it;compact_cursor=it==buckets.end()?std::optional<Key>{}:std::optional<Key>{it->first};compact_index=0;
                }
                return false;
            }
            phase.store(Phase::Requested,std::memory_order_release);phase.notify_all();return true;
        }catch(const std::exception&){return false;}
    }
public:
    explicit Store(std::FILE* (*factory)()=std::tmpfile,size_t threshold=4*1024*1024):compact_threshold(threshold),open_scratch(factory){}
    ~Store(){stop_worker();}
    Store(const Store&)=delete;
    Store& operator=(const Store&)=delete;
    size_t bucket_count() const noexcept{return buckets.size();}
    size_t disk_size() const noexcept{return on_disk;}
    size_t scratch_bytes() const noexcept{return file_bytes[0].load(std::memory_order_relaxed)+file_bytes[1].load(std::memory_order_relaxed);}
    size_t live_disk_bytes() const noexcept{return live_bytes[0]+live_bytes[1];}
    bool compacting() const noexcept{return retiring_file.has_value();}
    size_t ram_size() const noexcept{size_t n=0;for(const auto& [k,b]:buckets)n+=b.ram.size();return n;}
    size_t size() const noexcept{return on_disk+ram_size();}
    void clear() noexcept{stop_worker();buckets.clear();for(auto& f:scratch)f.reset();for(auto& n:file_bytes)n.store(0,std::memory_order_relaxed);live_bytes={};write_file=0;retiring_file.reset();compact_cursor.reset();compact_index=0;on_disk=0;spill_cursor.reset();prefetch_cursor.reset();read_cursor.reset();wake_cursor.reset();spill_epoch=0;}
    // Lifecycle import only: the caller owns an unpublished, worker-free Store.
    // Append one bounded, same-chunk batch directly to scratch, without a RAM bucket.
    bool import_batch(const Key& k,std::span<const Item> items){
        if(worker.joinable()||items.empty()||items.size()>batch_limit)return false;
        try {
            for(const auto& item:items)if(key(item.position)!=k)return false;
            auto [it,created]=buckets.try_emplace(k);
            auto& b=it->second;
            if(!b.ram.empty()||items.size()>std::numeric_limits<size_t>::max()-on_disk)return false;
            // Keep the old owner until successful publication. On failure the
            // caller discards the entire unpublished import, including scratch.
            auto e=write_batch(items,write_file,live_bytes[write_file]==0);
            if(!e){if(created)buckets.erase(it);return false;}
            b.disk.push_back(*e);b.disk_count+=e->count;on_disk+=e->count;
            live_bytes[e->file]+=e->bytes;return true;
        }catch(const std::exception&){return false;}
    }
    // Only after complete snapshot validation. No allocations or file reads
    // after the previous live owner is discarded; lifecycle may join its worker.
    void replace_with_import(Store& staged) noexcept {
        clear();
        buckets.swap(staged.buckets);scratch.swap(staged.scratch);
        live_bytes=staged.live_bytes;staged.live_bytes={};
        for(size_t i=0;i<scratch.size();++i)
            file_bytes[i].store(staged.file_bytes[i].exchange(0,std::memory_order_relaxed),std::memory_order_relaxed);
        write_file=staged.write_file;on_disk=staged.on_disk;staged.on_disk=0;
    }
    enum class Spill_Status { Idle, Pending, Published, Discarded, Failed };
    Spill_Status poll_spill() noexcept {
        const auto p=phase.load(std::memory_order_acquire);
        if(p==Phase::Idle)return Spill_Status::Idle;
        if(p!=Phase::Done)return Spill_Status::Pending;
        auto status=Spill_Status::Discarded;
        if(operation==Operation::Reclaim){retiring_file.reset();compact_cursor.reset();compact_index=0;status=Spill_Status::Published;}
        else if(pending_valid){
            auto it=buckets.find(pending_key);
            if(it!=buckets.end()) {
                if(operation==Operation::Read)status=publish_read(it->second)?Spill_Status::Published:Spill_Status::Failed;
                else if(operation==Operation::Relocate){
                    auto& disk=it->second.disk;
                    if(result&&relocation_index<disk.size()&&disk[relocation_index]==read_extent){
                        live_bytes[read_extent.file]-=read_extent.bytes;live_bytes[result->file]+=result->bytes;
                        disk[relocation_index]=*result;status=Spill_Status::Published;
                    }else status=result?Spill_Status::Discarded:Spill_Status::Failed;
                }else if(result){publish(it->second,*result);status=Spill_Status::Published;}
                else status=Spill_Status::Failed;
            }
        }
        pending_valid=false;job.clear();read_items.clear();read_ok=false;result.reset();
        phase.store(Phase::Idle,std::memory_order_release);phase.notify_all();
        return status;
    }
    // Tick path: bounded preparation and a non-blocking completion poll.
    // Encoding, verification, fopen, fwrite and fflush execute on the worker.
    template<class Protected> Spill_Status service_spill(Protected&& protected_key){
        ++spill_epoch;
        const auto status=poll_spill();
        if(status==Spill_Status::Pending||status==Spill_Status::Failed)return status;
        if((spill_epoch%2==0||buckets.empty())&&request_compaction())return Spill_Status::Pending;
        auto it=next_bucket();if(it==buckets.end()||it->second.ram.empty())return status;
        auto& b=it->second;
        if(protected_key(it->first)||(b.edit_hold&&spill_epoch-*b.edit_hold<=edit_hold_ticks))return status;
        try{
            const auto n=std::min(batch_limit,b.ram.size());
            b.disk.reserve(b.disk.size()+1);
            job.assign(b.ram.begin(),std::next(b.ram.begin(),n));
            if(!worker.joinable())worker=std::thread([this]{run_worker();});
            operation=Operation::Write;pending_key=it->first;pending_valid=true;job_file=write_file;reset_before_write=(live_bytes[write_file]==0);
            phase.store(Phase::Requested,std::memory_order_release);phase.notify_all();
            return Spill_Status::Pending;
        }catch(const std::exception&){job.clear();return Spill_Status::Failed;}
    }
    Spill_Status service_spill(){return service_spill([](const Key&){return false;});}
    // Synchronous maintenance/test route; never interleave with an async job.
    bool spill_one(){
        if(phase.load(std::memory_order_acquire)!=Phase::Idle)return false;
        auto it=next_bucket();if(it==buckets.end()||it->second.ram.empty())return true;
        auto& b=it->second;
        try{
            const auto n=std::min(batch_limit,b.ram.size());
            b.disk.reserve(b.disk.size()+1);
            const std::vector<Item> batch(b.ram.begin(),std::next(b.ram.begin(),n));
            auto e=write_batch(batch,write_file,live_bytes[write_file]==0);if(!e)return false;
            publish(b,*e);return true;
        }catch(const std::exception&){return false;}
    }
    template<class Visitor> bool for_each(Visitor&& f) const{
        try{
            for(const auto& [k,b]:buckets){
                for(const auto& e:b.disk){std::vector<Item> batch;if(!decode(e,k,batch,true))return false;for(const auto& item:batch)f(item);}
                for(const auto& item:b.ram)f(item);
            }return true;
        }catch(const std::exception&){return false;}
    }
    // Preflight only potentially affected buckets before a destructive edit.
    // No scratch reads or allocations are permitted in the later commit.
    template<class Match> bool prepare_edit(Match&& match){
        for(auto it=buckets.begin();it!=buckets.end();++it)if(match(it->first)&&!materialize(it))return false;
        return true;
    }
    // Non-blocking destructive preflight: a pending or failed read cannot
    // authorize destruction. Hold prepared RAM for a short retry window.
    template<class Match> bool prepare_edit_async(Match&& match){
        poll_spill();auto candidate=buckets.end();bool ready=true;
        for(auto it=buckets.begin();it!=buckets.end();++it)if(match(it->first)){
            it->second.edit_hold=spill_epoch;
            if(pending_valid&&operation==Operation::Write&&pending_key==it->first)invalidate(it->first);
            if(!it->second.disk.empty()){ready=false;consider_key(it,candidate,read_cursor);}
        }
        if(!ready)request_read(candidate);
        return ready;
    }
    template<class Match,class Predicate> void erase_prepared(Match&& match,Predicate&& p){
        for(auto it=buckets.begin();it!=buckets.end();){
            if(!match(it->first)){++it;continue;}
            // Only prepared buckets can be modified. Caller owns the simulation.
            if(!it->second.disk.empty()){++it;continue;}
            invalidate(it->first);
            std::erase_if(it->second.ram,p);
            if(it->second.ram.empty())it=buckets.erase(it);else ++it;
        }
    }
    template<class Loaded,class Enumerate> bool wake(std::vector<Item>& active,size_t loaded_count,Loaded&& loaded,Enumerate&& enumerate){
        bool ok=true;
        if(buckets.size()<=loaded_count){
            for(auto it=buckets.begin();it!=buckets.end();){auto current=it++;if(loaded(current->first)&&!wake_one(active,current))ok=false;}
        }else{
            enumerate([&](const Key& k){auto it=buckets.find(k);if(it!=buckets.end()&&!wake_one(active,it))ok=false;});
        }return ok;
    }
    // Tick route: one disk read and a shared active publication budget.
    // Keep only the first budget-sized set of ready keys in circular order.
    // This avoids starving small buckets and does not allocate a work list.
    // The scan still visits the smaller of the dormant and loaded key sets.
    static constexpr size_t wake_batch_limit=batch_limit;
    template<class Loaded,class Enumerate> bool wake_async(std::vector<Item>& active,size_t loaded_count,Loaded&& loaded,Enumerate&& enumerate){
        poll_spill();auto candidate=buckets.end();
        std::array<typename Map::iterator,wake_batch_limit> ready_keys;
        size_t selected=0,remaining_keys=0;
        const auto before=[&](auto a,auto b){
            const bool a_after=!wake_cursor||a->first>*wake_cursor;
            const bool b_after=!wake_cursor||b->first>*wake_cursor;
            return a_after!=b_after?a_after:a->first<b->first;
        };
        auto visit=[&](typename Map::iterator it){
            if(!it->second.disk.empty()){consider_key(it,candidate,read_cursor);return;}
            ++remaining_keys;
            if(selected<ready_keys.size()){
                ready_keys[selected++]=it;
                std::push_heap(ready_keys.begin(),ready_keys.begin()+selected,before);
            }else if(before(it,ready_keys.front())){
                std::pop_heap(ready_keys.begin(),ready_keys.end(),before);
                ready_keys.back()=it;
                std::push_heap(ready_keys.begin(),ready_keys.end(),before);
            }
        };
        if(buckets.size()<=loaded_count){
            for(auto it=buckets.begin();it!=buckets.end();++it)if(loaded(it->first))visit(it);
        }else enumerate([&](const Key& k){auto it=buckets.find(k);if(it!=buckets.end())visit(it);});
        std::sort_heap(ready_keys.begin(),ready_keys.begin()+selected,before);
        size_t budget=wake_batch_limit;
        for(size_t i=0;i<selected&&budget>0;++i){
            auto it=ready_keys[i];auto& b=it->second;
            const auto n=std::min(budget,b.ram.size());
            wake_cursor=it->first;
            try{
                reserve(active,n);
                invalidate(it->first);
                for(size_t j=0;j<n;++j){active.push_back(std::move(b.ram.front()));b.ram.pop_front();}
                budget-=n;
                if(b.ram.empty()){buckets.erase(it);--remaining_keys;}
            }catch(const std::exception&){break;}
        }
        if(candidate!=buckets.end())request_read(candidate);
        return candidate==buckets.end()&&remaining_keys==0;
    }
    // Bounded lookahead: inspect at most one dormant key per call, and only
    // prefetch a chunk already requested by the CPU streaming owner.
    template<class Wanted> bool prefetch_one(Wanted&& wanted){
        if(phase.load(std::memory_order_acquire)!=Phase::Idle)return false;
        auto it=prefetch_cursor?buckets.upper_bound(*prefetch_cursor):buckets.begin();
        if(it==buckets.end())it=buckets.begin();
        if(it==buckets.end())return false;
        prefetch_cursor=it->first;
        return wanted(it->first)&&request_read(it);
    }
    template<class Loaded,class Eligible> void park(std::vector<Item>& active,Loaded&& loaded,Eligible&& eligible){
        size_t write=0;
        for(size_t read=0;read<active.size();++read){
            auto& item=active[read];bool moved=false;
            if(eligible(item))if(auto k=key(item.position);k&&!loaded(*k)){
                try{
                    auto [it,created]=buckets.try_emplace(*k);
                    try{it->second.ram.push_back(std::move(item));moved=true;}
                    catch(const std::bad_alloc&){if(created)buckets.erase(it);throw;}
                }catch(const std::bad_alloc&){}
            }
            if(!moved){if(write!=read)active[write]=std::move(item);++write;}
        }
        active.resize(write);
        // Release capacity left by a large previous loaded set, without risking
        // any item on allocation failure or repeatedly shrinking small vectors.
        if(active.capacity()>1024&&active.size()<active.capacity()/4){
            try{std::vector<Item> compact;compact.reserve(active.size());for(auto& item:active)compact.push_back(std::move(item));active.swap(compact);}
            catch(const std::bad_alloc&){}
        }
    }
};
}
#endif
