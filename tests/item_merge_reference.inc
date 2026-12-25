#pragma once
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <algorithm>
#include <cmath>

namespace Dropped_Item_Merge_Reference {
template<class IsResident>
void merge(std::vector<Dropped_Item>& items, IsResident&& is_resident) {
    constexpr float radius_sq = Config::dropped_item_merge_radius * Config::dropped_item_merge_radius;
    static_assert(Config::dropped_item_merge_radius<=1.f);
    using Cell = std::array<int,3>;
    // Сначала строим индекс; при нехватке памяти пропускаем необязательное слияние.
    std::map<Cell,std::vector<size_t>> cells;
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
                cells[cell_of(item.position)].push_back(i);active.push_back(i);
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
        for(int dx=-1;dx<=1 && a.stack.count<limit;++dx)
        for(int dy=-1;dy<=1 && a.stack.count<limit;++dy)
        for(int dz=-1;dz<=1 && a.stack.count<limit;++dz){
            auto it=cells.find({cell[0]+dx,cell[1]+dy,cell[2]+dz});
            if(it==cells.end())continue;
            for(size_t j:it->second){
                if(j<=i)continue;
                auto& b=items[j];
                if(!eligible(b)||!Item_Stack_Transfer::same(a.stack,b.stack))continue;
                const auto d=a.position-b.position;
                if(glm::dot(d,d)>radius_sq)continue;
                const int moved=std::min(limit-a.stack.count,b.stack.count);
                a.stack.count+=moved;b.stack.count-=moved;
                a.age=std::min(a.age,b.age);
                // A fresh stack cannot bypass its own pickup delay by merging.
                a.pickup_delay=std::max(a.pickup_delay,b.pickup_delay);
                if(a.stack.count>=limit)break;
            }
        }
    }
    std::erase_if(items,[](const Dropped_Item& item){return item.stack.is_empty();});
}
}
