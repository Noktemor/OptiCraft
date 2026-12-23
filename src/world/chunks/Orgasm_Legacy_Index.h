#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string_view>
#include <thread>
#include <vector>

namespace Chunk_Residency {
class Legacy_Index {
public:
    using Key=std::array<int,3>;
    enum class Presence:uint8_t {Pending,Unknown,Absent,Present};
    static constexpr size_t key_limit=4u*1024u*1024u/sizeof(Key);
    struct Snapshot { std::vector<Key> keys; };
private:
    std::atomic<std::shared_ptr<const Snapshot>> snapshot_;
    std::atomic<bool> failed_{false};
    std::jthread worker_;

    // Canonical old saves are c_X_Y_Z.bin. Unrelated entries are not saves.
    // Overinclusive classification is safe: it routes the section to CPU.
    static bool parse(std::string_view name,Key& key) noexcept {
        if(!name.starts_with("c_")||!name.ends_with(".bin"))return false;
        name.remove_prefix(2);name.remove_suffix(4);
        for(unsigned i=0;i<3;++i) {
            const auto pos=i==2?name.size():name.find('_');
            if(pos==std::string_view::npos||pos==0)return false;
            auto part=name.substr(0,pos);
            auto [end,ec]=std::from_chars(part.data(),part.data()+part.size(),key[i]);
            if(ec!=std::errc()||end!=part.data()+part.size())return false;
            if(i!=2)name.remove_prefix(pos+1);
        }
        return true;
    }
    struct Scan_Result {std::shared_ptr<const Snapshot> value;bool retry=false;};
    static Scan_Result scan(const std::filesystem::path& folder,std::stop_token stop,size_t limit) {
        namespace fs=std::filesystem;
        std::error_code ec;
        const auto status=fs::symlink_status(folder,ec);
        if(ec==std::errc::no_such_file_or_directory || (!ec&&status.type()==fs::file_type::not_found))
            return {std::make_shared<Snapshot>(),false};
        if(ec)return {{},true};
        if(!fs::is_directory(status))return {};
        auto next=std::make_shared<Snapshot>();
        for(fs::directory_iterator it(folder,ec),end; !ec&&it!=end;it.increment(ec)){
            if(stop.stop_requested())return {};
            Key key;
            if(!parse(it->path().filename().string(),key))continue;
            if(next->keys.size()==limit)return {}; // never publish partial absence proof
            if(next->keys.size()==next->keys.capacity())
                next->keys.reserve(std::min(limit,std::max<size_t>(64,next->keys.capacity()*2)));
            next->keys.push_back(key);
        }
        if(ec)return {{},true};
        if(stop.stop_requested())return {};
        std::sort(next->keys.begin(),next->keys.end());
        next->keys.erase(std::unique(next->keys.begin(),next->keys.end()),next->keys.end());
        return {std::move(next),false};
    }
public:
    // The engine never creates legacy per-section files. Migration only
    // removes them. Binding to a new working-world path invalidates all
    // previous absence proofs. Live out-of-band file imports are unsupported.
    void bind(std::filesystem::path folder,size_t max_keys=key_limit) {
        const size_t limit=std::min(max_keys,key_limit);
        snapshot_.store({},std::memory_order_release);
        if(worker_.joinable()){worker_.request_stop();worker_.join();}
        // Clear again after join: a completed old scan must not survive rebind.
        snapshot_.store({},std::memory_order_release);
        failed_.store(false,std::memory_order_release);
        try{
            worker_=std::jthread([this,folder=std::move(folder),limit](std::stop_token stop){
                try{
                    using namespace std::chrono_literals;
                    for(unsigned attempt=0;attempt<3&&!stop.stop_requested();++attempt){
                        auto next=scan(folder,stop,limit);
                        if(stop.stop_requested())return;
                        if(next.value){snapshot_.store(std::move(next.value),std::memory_order_release);return;}
                        if(!next.retry||attempt==2)break;
                        std::mutex mu;std::unique_lock lock(mu);std::condition_variable_any wait;
                        wait.wait_for(lock,stop,attempt==0?100ms:500ms,[]{return false;});
                    }
                }catch(...){/* unknown; ordinary CPU path remains available */}
                if(!stop.stop_requested())failed_.store(true,std::memory_order_release);
            });
        }catch(...){failed_.store(true,std::memory_order_release);}
    }
    Presence presence(Key key) const noexcept {
        const auto s=snapshot_.load(std::memory_order_acquire);
        if(!s)return failed_.load(std::memory_order_acquire)?Presence::Unknown:Presence::Pending;
        return std::binary_search(s->keys.begin(),s->keys.end(),key)?Presence::Present:Presence::Absent;
    }
    bool ready() const noexcept {return bool(snapshot_.load(std::memory_order_acquire));}
    bool settled() const noexcept {return ready()||failed_.load(std::memory_order_acquire);}
    size_t bytes() const noexcept {
        const auto s=snapshot_.load(std::memory_order_acquire);
        return s?s->keys.capacity()*sizeof(Key):0;
    }
};
}
