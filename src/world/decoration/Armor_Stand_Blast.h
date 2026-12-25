#pragma once
#include "world/decoration/Armor_Stands.h"
#include "entities/hostile/Hostile_Extras.h"
#include "entities/items/Entity_Recovery.h"

namespace Armor_Stand_Blast {
// Snapshot the exposed owners against the pre-edit world. An absent section
// is not transparent; an obstacle destroyed by this event still protects.
struct Selection {
    std::array<size_t,Armor_Stands::limit> indices{};
    size_t count=0;
};
template<class Clear>
Selection select(const Armor_Stands& owners,glm::vec3 source,float reach,Clear&& clear){
    Selection result;
    if(!owners.available()||reach<=0.f)return result;
    for(size_t i=0;i<owners.stands().size();++i){
        const auto feet=owners.stands()[i].base();
        const auto middle=feet+glm::vec3(0,Armor_Stands::height*.5f,0);
        const auto delta=middle-source;
        if(glm::dot(delta,delta)>=reach*reach)continue;
        for(float t:{.2f,.5f,.8f}){
            if(Hostile_Extras::clear_segment(source,feet+glm::vec3(0,Armor_Stands::height*t,0),clear)){
                result.indices[result.count++]=i;break;
            }
        }
    }
    return result;
}
// Commit only after the world accepts the event. A broken body is consumed;
// equipped objects are existing owners, not generated entity loot.
inline size_t commit(Armor_Stands& owners,const Selection& selection,Dropped_Item_Manager& drops){
    size_t destroyed=0;
    for(size_t k=selection.count;k>0;--k){
        const auto i=selection.indices[k-1];
        if(i>=owners.stands().size())continue;
        const auto& stand=owners.stands()[i];
        std::function<void()> publish;
        if(!Entity_Recovery::prepare(drops,stand.base()+glm::vec3(0,.5f,0),Block_Types::Armor_Display,
                                    stand.gear,false,publish))continue;
        if(owners.erase(i)){publish();++destroyed;}
    }
    return destroyed;
}
}
