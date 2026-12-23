#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/blocks/Record_Player.h"
#include "world/logic/Book_Shelf.h"
#include "world/crafting/Infusion.h"
#include "world/crafting/Smelting.h"
#include <algorithm>
#include "entities/player/Item_Stack_Transfer.h"

namespace Hopper {
// Metadata 0 is down, also the legacy default. 1..4 are horizontal outputs.
inline uint8_t direction(glm::ivec3 d) {
    if(d.x==1)return 1;
    if(d.x==-1)return 2;
    if(d.z==1)return 3;
    if(d.z==-1)return 4;
    return 0;
}
inline glm::ivec3 offset(uint8_t meta) {
    switch(meta&7u){case 1:return {1,0,0};case 2:return {-1,0,0};case 3:return {0,0,1};case 4:return {0,0,-1};default:return {0,-1,0};}
}
// У корректной двустворчатой пары первым идёт правый сектор (Java).
// У старых пар с несовпадающими фасадами оставляем прежний адресный порядок.
inline constexpr bool paired_partner_first(uint8_t face,uint8_t other_face,int dx,int dz){
    face&=Block_Meta::direction_mask;
    other_face&=Block_Meta::direction_mask;
    if(face!=other_face)return false;
    switch(face){
        case Block_Meta::facing_north:return dx==1&&dz==0;
        case Block_Meta::facing_east:return dx==0&&dz==1;
        case Block_Meta::facing_south:return dx==-1&&dz==0;
        case Block_Meta::facing_west:return dx==0&&dz==-1;
    }
    return false;
}
inline bool storage(Block_Entity_Type t) {return t==Block_Entity_Type::Rift_Coffer||t==Block_Entity_Type::Chest||t==Block_Entity_Type::Signal_Chest||t==Block_Entity_Type::Hopper||t==Block_Entity_Type::Copper_Dispenser||t==Block_Entity_Type::Copper_Dropper||t==Block_Entity_Type::Copper_Assembler;}
inline bool same(const Item_Stack& a,const Item_Stack& b) {
    return Item_Stack_Transfer::same(a,b);
}
inline bool insert_one(Item_Stack& source,Block_Entity& dst,size_t begin,size_t end) {
    if(source.is_empty()||!valid_survey_ref(source)||
       (dst.type==Block_Entity_Type::Rift_Coffer&&source.type==Block_Types::Rift_Coffer))return false;
    const int limit=max_stack_for(source.type);
    if(limit<=0)return false;
    end=std::min(end,dst.slots.size());
    // В автоматике важен индекс, а не наличие подходящего стака дальше.
    for(size_t i=begin;i<end;++i){
        auto& s=dst.slots[i];
        if(&s==&source)continue;
        if(s.is_empty()){
            auto prepared=source;prepared.count=1;
            s=std::move(prepared);
        }else{
            if(s.count>=limit||!same(s,source))continue;
            ++s.count;
        }
        if(--source.count<=0)source={};
        return true;
    }
    return false;
}
// Сборщик предпочитает пустую ячейку, потом самый маленький подходящий стак.
inline bool insert_assembler(Item_Stack& source,Block_Entity& dst){
    if(source.is_empty()||dst.type!=Block_Entity_Type::Copper_Assembler)return false;
    const int limit=max_stack_for(source.type);
    size_t best=dst.slots.size();int count=limit;
    for(size_t i=0;i<dst.slots.size();++i){
        const auto& s=dst.slots[i];
        if(&s==&source||dst.assembler_disabled(i))continue;
        const int n=s.is_empty()?0:s.count;
        if(n>=count||(!s.is_empty()&&!same(s,source)))continue;
        best=i;count=n;
        if(n==0)break;
    }
    return best<dst.slots.size()&&insert_one(source,dst,best,best+1);
}
// Подбор целого выброшенного стака использует тот же адресный порядок.
inline int insert_stack(Item_Stack& source,Block_Entity& dst) {
    if(source.is_empty()||!valid_survey_ref(source)||
       (dst.type==Block_Entity_Type::Rift_Coffer&&source.type==Block_Types::Rift_Coffer))return 0;
    const int limit=max_stack_for(source.type);
    if(limit<=0)return 0;
    const auto room=[&](const Item_Stack& slot){
        if(&slot==&source)return 0;
        if(slot.is_empty())return limit;
        return slot.count<limit&&same(slot,source)?limit-slot.count:0;
    };
    // Имя всех создаваемых стаков готовится до первой записи. После этого
    // фиксация не выделяет память даже при частичной вместимости воронки.
    size_t names_needed=0;
    int remaining=source.count;
    for(const auto& slot:dst.slots){
        const int n=std::min(remaining,room(slot));
        if(!n)continue;
        if(slot.is_empty())++names_needed;
        remaining-=n;
        if(!remaining)break;
    }
    const int accepted=source.count-remaining;
    if(!accepted)return 0;
    std::vector<std::string> names;
    if(names_needed&&!source.custom_name.empty())names.assign(names_needed,source.custom_name);
    size_t name=0;
    remaining=accepted;
    for(auto& slot:dst.slots){
        const int n=std::min(remaining,room(slot));
        if(!n)continue;
        if(slot.is_empty()){
            auto prepared=Item_Stack_Transfer::unnamed(source,n);
            if(!names.empty())prepared.custom_name=std::move(names[name++]);
            slot=std::move(prepared);
        }else slot.count+=n;
        remaining-=n;
        if(!remaining)break;
    }
    source.count-=accepted;
    if(source.count<=0)source={};
    return accepted;
}
// Верхний слот принимает любой предмет; рецепт проверяет сама печь.
template<class Is_Fuel>
bool insert_furnace(Item_Stack& source,Block_Entity& dst,bool from_above,Is_Fuel&& is_fuel) {
    using namespace Block_Entity_Slots;
    if(source.is_empty()||dst.type!=Block_Entity_Type::Furnace||dst.slots.size()!=furnace)return false;
    if(from_above)return insert_one(source,dst,furnace_input,furnace_input+1);
    if(source.type==Block_Types::Iron_Bucket){
        // Сбоку можно подать одно пустое ведро для воды из мокрой губки.
        if(!dst.slots[furnace_fuel].is_empty())return false;
    }else if(!is_fuel(source.type))return false;
    return insert_one(source,dst,furnace_fuel,furnace_fuel+1);
}
enum class Infusion_Face : uint8_t { Top,Side,Bottom };
inline bool insert_infusion(Item_Stack& source,Block_Entity& dst,Infusion_Face face){
    using namespace Block_Entity_Slots;
    if(source.is_empty()||dst.type!=Block_Entity_Type::Infusion_Station||!Infusion::batch_layout(dst))return false;
    const bool bottle=Infusion::vessel(source.type)||source.type==Block_Types::Empty_Flask;
    if(face==Infusion_Face::Top||(face==Infusion_Face::Bottom&&!bottle)){
        // Даже неподходящий материал занимает слот ингредиента, а не топлива.
        return !bottle&&insert_one(source,dst,infusion_reagent,infusion_reagent+1);
    }
    if(face==Infusion_Face::Side&&Infusion::fuel(source.type))return insert_one(source,dst,infusion_fuel,infusion_fuel+1);
    if(bottle)for(const auto i:infusion_vessels){
        if(dst.slots[i].is_empty()&&insert_one(source,dst,i,i+1))return true;
    }
    return false;
}
inline bool push_shelf(Block_Entity& src,Block_Entity& dst){
    if(src.type!=Block_Entity_Type::Hopper||dst.type!=Block_Entity_Type::Scribe_Shelf||dst.slots.size()!=6)return false;
    for(auto& item:src.slots)if(Book_Shelf::accepts(item)){
        for(size_t i=0;i<6;++i)if(dst.slots[i].is_empty())return insert_one(item,dst,i,i+1);
        return false;
    }
    return false;
}
inline bool push(Block_Entity& src,Block_Entity& dst,bool from_above,const Smelting_Registry& recipes) {
    if(&src==&dst||src.type!=Block_Entity_Type::Hopper)return false;
    if(dst.type==Block_Entity_Type::Scribe_Shelf)return push_shelf(src,dst);
    for(auto& s:src.slots){
        if(s.is_empty())continue;
        if(dst.type==Block_Entity_Type::Copper_Assembler){if(insert_assembler(s,dst))return true;}
        else if(storage(dst.type)){if(insert_one(s,dst,0,dst.slots.size()))return true;}
        else if(dst.type==Block_Entity_Type::Record_Player){if(Record_Player::insert_from_inventory(s,dst))return true;}
        else if(dst.type==Block_Entity_Type::Infusion_Station){
            if(insert_infusion(s,dst,from_above?Infusion_Face::Top:Infusion_Face::Side))return true;
        }
        else if(insert_furnace(s,dst,from_above,
            [&](Block_Types t){return recipes.get_fuel_time(t)>0.f;}))return true;
    }return false;
}
// Сначала перебираются слоты отправителя, а затем оба сектора назначения.
inline bool push_paired_chest(Block_Entity& src,Block_Entity& first,Block_Entity& second){
    if(src.type!=Block_Entity_Type::Hopper||!shared_chest_entity(first.type)||
       second.type!=first.type||&first==&second)return false;
    for(auto& slot:src.slots){
        if(slot.is_empty())continue;
        if(insert_one(slot,first,0,first.slots.size())||insert_one(slot,second,0,second.slots.size()))return true;
    }
    return false;
}
inline bool pull(Block_Entity& src,Block_Entity& dst) {
    if(&src==&dst||dst.type!=Block_Entity_Type::Hopper)return false;
    if(src.type==Block_Entity_Type::Scribe_Shelf){
        for(auto& book:src.slots)if(Book_Shelf::accepts(book)&&insert_one(book,dst,0,dst.slots.size()))return true;
        return false;
    }
    if(storage(src.type)){for(auto& s:src.slots)if(insert_one(s,dst,0,dst.slots.size()))return true;}
    else if(src.type==Block_Entity_Type::Record_Player){
        if(Record_Player::comparator_output(src)>0&&!Record_Player::playing(src))
            return insert_one(src.slots[0],dst,0,dst.slots.size());
    }
    else if(src.type==Block_Entity_Type::Infusion_Station&&Infusion::batch_layout(src)){
        for(const auto i:Block_Entity_Slots::infusion_vessels)
            if(insert_one(src.slots[i],dst,0,dst.slots.size()))return true;
        auto& ingredient=src.slots[Block_Entity_Slots::infusion_reagent];
        if(ingredient.type==Block_Types::Empty_Flask)return insert_one(ingredient,dst,0,dst.slots.size());
    }
    else if(src.type==Block_Entity_Type::Furnace&&src.slots.size()==Block_Entity_Slots::furnace){
        using namespace Block_Entity_Slots;
        if(insert_one(src.slots[furnace_output],dst,0,dst.slots.size()))return true;
        // Из топливного слота снизу доступны только возвратные вёдра.
        auto& bucket=src.slots[furnace_fuel];
        if(bucket.type==Block_Types::Iron_Bucket||bucket.type==Block_Types::Water_Bucket)
            return insert_one(bucket,dst,0,dst.slots.size());
    }
    return false;
}
}
