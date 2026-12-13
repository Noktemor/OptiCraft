#include "entities/player/Milk_Use.h"
#include "entities/player/Inventory.h"
#include "entities/player/Absorption_Buffer.h"
#include <cassert>

Block_Registry::Block_Registry() = default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types) const {static const Block_Properties p{};return p;}

using B=Block_Types;
struct Test_Inventory {
    enum class Exchange_Result { Success, Full, Insufficient };
    B selected=B::Iron_Bucket;
    bool full=false;
    int exchanges=0;
    bool has_selected_resource(B type)const{return selected==type;}
    Exchange_Result exchange_resources(B in,int n,B out,int count,std::nullptr_t,std::nullptr_t,bool selected_only){
        ++exchanges;assert(n==1&&count==1&&selected_only);
        if(selected!=in)return Exchange_Result::Insufficient;
        if(full)return Exchange_Result::Full;
        selected=out;return Exchange_Result::Success;
    }
};

int main(){
    static_assert(Milk_Use::can_milk(true,true,true));
    static_assert(!Milk_Use::can_milk(true,false,true));
    static_assert(!Milk_Use::can_milk(false,true,true));
    static_assert(!Milk_Use::can_milk(true,true,false));
    assert(max_stack_for(B::Iron_Bucket)==16&&max_stack_for(B::Milk_Bucket)==1);
    Test_Inventory i;int cleared=0;Absorption_Buffer a;a.grant(true);
    auto clear=[&]()noexcept{++cleared;a={};};
    assert(!Milk_Use::drink_bucket(i,true,clear)&&i.exchanges==0&&a.points==16);
    i.full=true;
    assert(!Milk_Use::fill_bucket(i)&&i.selected==B::Iron_Bucket);
    i.full=false;
    assert(Milk_Use::fill_bucket(i)&&i.selected==B::Milk_Bucket);
    assert(!Milk_Use::fill_bucket(i)&&i.selected==B::Milk_Bucket);
    i.full=true;
    assert(!Milk_Use::drink_bucket(i,true,clear)&&a.points==16&&cleared==0&&i.selected==B::Milk_Bucket);
    i.full=false;
    assert(Milk_Use::drink_bucket(i,true,clear)&&cleared==1&&a.encode()==0&&i.selected==B::Iron_Bucket);
    assert(!Milk_Use::drink_bucket(i,true,clear)&&cleared==1);
    assert(Milk_Use::fill_bucket(i));int changes=i.exchanges;
    assert(Milk_Use::drink_bucket(i,false,clear)&&cleared==2&&i.selected==B::Milk_Bucket&&i.exchanges==changes);
}
