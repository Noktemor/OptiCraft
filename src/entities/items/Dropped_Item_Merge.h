#pragma once
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace Dropped_Item_Merge {
template<class IsResident>
void merge(std::vector<Dropped_Item>& items, IsResident&& is_resident) {
    constexpr float radius_sq = Config::dropped_item_merge_radius * Config::dropped_item_merge_radius;
    static_assert(Config::dropped_item_merge_radius<=1.f);
    using Cell = std::array<int,3>;
    // Сначала строим индекс; при нехватке памяти пропускаем необязательное слияние.
    // Names are borrowed from stable item slots; only counts change until erase_if.
    using Rank_Key=std::array<int,Enchanting::rank_capacity>;
    auto identity=[](const Item_Stack& s){
        Rank_Key ranks{};
        for(const auto& d:Enchanting::catalog)if(d.legacy)
            ranks[static_cast<size_t>(d.id)]=Enchanting::read_rank(s,d);
        std::copy(s.future_enchants.begin(),s.future_enchants.end(),ranks.begin()+Enchanting::legacy_rank_count);
        return std::make_tuple(s.type,s.damage,std::string_view(s.custom_name),s.anvil_work,s.leather_color,ranks);
    };
    using Identity=decltype(identity(std::declval<const Item_Stack&>()));
    struct Entry { size_t index, next; };
    struct Group {
        std::vector<Entry> entries;
        glm::vec3 low{},high{};
        void append(size_t i,const glm::vec3& position) {
            if(entries.empty()) low=high=position;
            else {low=glm::min(low,position);high=glm::max(high,position);}
            entries.push_back({i,entries.size()});
        }
        // Successor with path compression. The end position is a virtual sentinel.
        size_t live(size_t p) noexcept {
            size_t root=p;
            while(root<entries.size() && entries[root].next!=root) root=entries[root].next;
            while(p!=root){const size_t next=entries[p].next;entries[p].next=root;p=next;}
            return root;
        }
    };
    auto combine=[](size_t h,size_t v) noexcept {return h^(v+size_t(0x9e3779b9U)+(h<<6)+(h>>2));};
    auto identity_hash=[&](const Identity& key) noexcept {
        size_t h=0;
        const auto hash_one=[&](const auto& v){
            if constexpr(std::is_same_v<std::decay_t<decltype(v)>,Rank_Key>){
                for(std::size_t i=0;i<Enchanting::legacy_rank_count;++i)h=combine(h,std::hash<int>{}(v[i]));
                // Keep the old hash for every previously expressible item.
                const auto added=v.begin()+Enchanting::legacy_rank_count;
                if(std::any_of(added,v.end(),[](int rank){return rank!=0;}))
                    for(auto it=added;it!=v.end();++it)h=combine(h,std::hash<int>{}(*it));
            }else if constexpr(std::is_same_v<std::decay_t<decltype(v)>,uint32_t>){if(v)h=combine(h,std::hash<uint32_t>{}(v));}
            else h=combine(h,std::hash<std::decay_t<decltype(v)>>{}(v));
        };
        std::apply([&](const auto&... v){(hash_one(v),...);},key);
        return h;
    };
    struct Key {
        Cell cell; Identity identity; size_t hash;
        bool operator==(const Key& other) const noexcept {return cell==other.cell&&identity==other.identity;}
    };
    struct Hash {size_t operator()(const Key& k) const noexcept {return k.hash;}};
    auto make_key=[&](Cell cell,const Identity& id,size_t h) noexcept {
        for(int v:cell)h=combine(h,std::hash<int>{}(v));
        return Key{cell,id,h};
    };
    std::unordered_map<Key,Group,Hash> cells;
    std::vector<size_t> active;
    auto eligible=[](const Dropped_Item& item){
        return item.recovery==Arrow_Recovery::Normal&&!item.expired()&&!item.collecting && !item.thrown && !item.button_anchor && !item.shattered && item.experience==0 && !item.stack.is_empty();
    };
    auto cell_of=[](const glm::vec3& p)->Cell {
        return {int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
    };
    try {
        for(size_t i=0;i<items.size();++i){
            const auto& item=items[i];
            if(eligible(item)&&is_resident(item.position)){
                const auto id=identity(item.stack);
                cells[make_key(cell_of(item.position),id,identity_hash(id))].append(i,item.position);
                active.push_back(i);
            }
        }
    } catch(const std::bad_alloc&) { return; }
    // Не перебираем предметы из удалённых областей. Индексы стабильны до конца прохода.
    for(size_t i:active){
        auto& a=items[i];
        const auto cell=cell_of(a.position);
        if(!eligible(a))continue;
        const int limit=max_stack_for(a.stack.type);
        if(a.stack.count>=limit)continue;
        const auto key=identity(a.stack);
        const auto hash=identity_hash(key);
        for(int dx=-1;dx<=1 && a.stack.count<limit;++dx)
        for(int dy=-1;dy<=1 && a.stack.count<limit;++dy)
        for(int dz=-1;dz<=1 && a.stack.count<limit;++dz){
            auto it=cells.find(make_key({cell[0]+dx,cell[1]+dy,cell[2]+dz},key,hash));
            if(it==cells.end())continue;
            auto& group=it->second;
            // Conservative bounds of all original donors, including consumed ones.
            if(dx||dy||dz){
                const auto nearest=a.position-glm::clamp(a.position,group.low,group.high);
                if(glm::dot(nearest,nearest)>radius_sq)continue;
            }
            auto& entries=group.entries;
            const size_t first=std::upper_bound(entries.begin(),entries.end(),i,
                [](size_t value,const Entry& e){return value<e.index;})-entries.begin();
            for(size_t p=group.live(first);p<entries.size();p=group.live(p+1)){
                auto& b=items[entries[p].index];
                const auto d=a.position-b.position;
                if(glm::dot(d,d)>radius_sq)continue;
                const int moved=std::min(limit-a.stack.count,b.stack.count);
                a.stack.count+=moved;b.stack.count-=moved;
                a.age=std::min(a.age,b.age);
                // A fresh stack cannot bypass its own pickup delay by merging.
                a.pickup_delay=std::max(a.pickup_delay,b.pickup_delay);
                if(b.stack.is_empty()) entries[p].next=group.live(p+1);
                if(a.stack.count>=limit)break;
            }
        }
    }
    cells.clear();
    std::erase_if(items,[](const Dropped_Item& item){return item.stack.is_empty();});
}
}
