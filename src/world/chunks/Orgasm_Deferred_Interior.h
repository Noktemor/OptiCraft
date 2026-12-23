#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include <unordered_map>
#include <bit>
#include <optional>
namespace Chunk_Residency {
// Delay only, never a proof of emptiness or a completed generation request.
// One height mask per column; entry persists across overlapping view windows.
class Deferred_Interior {
    struct Key{int x,z;bool operator==(const Key&)const=default;};
    struct Hash{size_t operator()(Key k)const noexcept{
        uint64_t h=(uint64_t(uint32_t(k.x))<<32)|uint32_t(k.z);
        h=(h^(h>>30))*0xbf58476d1ce4e5b9ULL;h=(h^(h>>27))*0x94d049bb133111ebULL;return size_t(h^(h>>31));
    }};
    std::unordered_map<Key,Mask,Hash> columns_;
    size_t count_=0;
public:
    static constexpr size_t max_columns=4096,max_sections=32768;
    struct Position{int x,y,z;};
    size_t size()const noexcept{return count_;}
    size_t columns()const noexcept{return columns_.size();}
    bool contains(int x,int y,int z)const noexcept{
        auto i=columns_.find({x,z});return i!=columns_.end()&&bool(i->second&layer(y));
    }
    bool add(int x,int y,int z)noexcept{
        const auto bit=layer(y);if(!bit)return false;
        if(contains(x,y,z))return true;
        if(count_>=max_sections)return false;
        try{
            auto i=columns_.find({x,z});
            if(i==columns_.end()){
                if(columns_.size()>=max_columns)return false;
                i=columns_.try_emplace(Key{x,z},0).first;
            }
            i->second|=bit;++count_;return true;
        }catch(const std::bad_alloc&){return false;}
    }
    bool erase(int x,int y,int z)noexcept{
        auto i=columns_.find({x,z});if(i==columns_.end()||!(i->second&layer(y)))return false;
        i->second&=~layer(y);--count_;if(!i->second)columns_.erase(i);return true;
    }
    size_t erase_column(int x,int z)noexcept{
        auto i=columns_.find({x,z});if(i==columns_.end())return 0;
        const auto n=std::popcount(i->second);count_-=n;columns_.erase(i);return n;
    }
    std::optional<Position> first_pending()const noexcept{
        if(columns_.empty())return {};
        const auto& [k,bits]=*columns_.begin();return Position{k.x,first(bits),k.z};
    }
    void clear()noexcept{columns_.clear();count_=0;}
    struct Refresh{size_t canceled=0,urgent=0;};
    template<class VisibleMask,class UrgentMask,class Notify>
    Refresh refresh_masks(VisibleMask visible,UrgentMask urgent,Notify notify){
        Refresh out;
        for(auto i=columns_.begin();i!=columns_.end();){
            const auto& k=i->first;const Mask old=i->second;
            const Mask intact=old&visible(k.x,k.z);
            const Mask nowUrgent=intact&urgent(k.x,k.z,intact);
            const Mask keep=intact&~nowUrgent;
            if(nowUrgent)notify(k.x,k.z,nowUrgent);
            out.canceled+=std::popcount(old&~intact);out.urgent+=std::popcount(nowUrgent);
            count_-=std::popcount(old^keep);
            if(!keep)i=columns_.erase(i);else{i->second=keep;++i;}
        }
        return out;
    }
    template<class VisibleMask,class UrgentMask>
    Refresh refresh_masks(VisibleMask visible,UrgentMask urgent){
        return refresh_masks(visible,urgent,[](int,int,Mask){});
    }
    template<class Visible,class Urgent>
    Refresh refresh(Visible visible,Urgent urgent){
        Refresh out;
        for(auto i=columns_.begin();i!=columns_.end();){
            const auto& k=i->first;Mask keep=i->second;
            for(Mask bits=keep;bits;bits&=bits-1){
                const int y=first(bits);
                if(!visible(k.x,y,k.z)){keep&=~layer(y);++out.canceled;}
                else if(urgent(k.x,y,k.z)){keep&=~layer(y);++out.urgent;}
            }
            count_-=std::popcount(i->second^keep);
            if(!keep)i=columns_.erase(i);else{i->second=keep;++i;}
        }
        return out;
    }
};
}
