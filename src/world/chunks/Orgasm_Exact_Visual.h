#pragma once
#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"
#include <unordered_map>
#include <memory>
#include <new>
#include <cstddef>
namespace Chunk_Residency {
// Separate render-only lifetime. A prepared image is never a gameplay Chunk,
// never used by collision, never a save record. Owner-thread mutation only.
class Exact_Visual_Cache {
    using Key=OptiCraft::Vulkan::ChunkKey;
    using Image=OptiCraft::Vulkan::PreparedChunk;
    using Ptr=std::shared_ptr<const Image>;
    struct Entry{Ptr image;size_t bytes;bool authorityRequested=false;};
    std::unordered_map<Key,Entry,OptiCraft::Vulkan::ChunkKeyHash> entries_;
    size_t bytes_=0;
public:
    static constexpr size_t max_entries=256,max_bytes=16u<<20;
    size_t size()const noexcept{return entries_.size();}
    size_t bytes()const noexcept{return bytes_;}
    const Ptr* image(const Key& key)const noexcept{
        auto it=entries_.find(key);return it==entries_.end()?nullptr:&it->second.image;
    }
    bool suppress_background(const Key& key)const noexcept{
        auto it=entries_.find(key);return it!=entries_.end()&&!it->second.authorityRequested;
    }
    bool insert(Ptr image)noexcept{
        if(!image||entries_.size()>=max_entries)return false;
        const auto n=image->payloadBytes();
        const auto bytes=sizeof(Image)+sizeof(Entry)+n[0]+n[1]+n[2];
        if(bytes>max_bytes-bytes_)return false;
        try{
            const auto key=image->key;
            const auto [it,ok]=entries_.try_emplace(key,Entry{std::move(image),bytes,false});
            if(ok)bytes_+=bytes;return ok;
        }catch(const std::bad_alloc&){return false;}
    }
    bool erase(const Key& key)noexcept{
        auto it=entries_.find(key);if(it==entries_.end())return false;
        bytes_-=it->second.bytes;entries_.erase(it);return true;
    }
    size_t erase_column(int x,int z)noexcept{
        size_t count=0;
        for(auto i=entries_.begin();i!=entries_.end();){
            if(i->first.x==x&&i->first.z==z){bytes_-=i->second.bytes;i=entries_.erase(i);++count;}
            else ++i;
        }
        return count;
    }
    void clear()noexcept{entries_.clear();bytes_=0;}
    struct Refresh{size_t retired=0,newAuthority=0;};
    template<class InWindow,class NeedAuthority,class Notify>
    Refresh refresh(InWindow inWindow,NeedAuthority needAuthority,Notify notify)noexcept{
        Refresh out;
        for(auto i=entries_.begin();i!=entries_.end();){
            if(!inWindow(i->first)){bytes_-=i->second.bytes;i=entries_.erase(i);++out.retired;continue;}
            if(!i->second.authorityRequested&&needAuthority(i->first)){
                i->second.authorityRequested=true;++out.newAuthority;notify(i->first);
            }
            ++i;
        }
        return out;
    }
    template<class InWindow,class NeedAuthority>
    Refresh refresh(InWindow inWindow,NeedAuthority needAuthority)noexcept{
        return refresh(inWindow,needAuthority,[](const Key&)noexcept{});
    }
    template<class Visitor>void for_each(Visitor visit)const{
        for(const auto& [key,entry]:entries_)visit(key,entry.image);
    }
};
}
