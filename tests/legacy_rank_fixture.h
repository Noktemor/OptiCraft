#pragma once
#include "world/storage/Inventory_Codec.h"

// Explicit Stage112 wire constructor for the no-payload gear/enchanted books
// in these fixtures, deliberately independent of the new writer.
namespace Legacy_Rank_Fixture {
inline std::string bytes(const Item_Stack& s){
    using World_Transaction::detail::put;
    std::string out;
    if(s.enchant_sweep){put(out,uint8_t{102});put(out,uint8_t(s.enchant_sweep));}
    if(s.enchant_water_call){put(out,uint8_t{101});put(out,uint8_t(s.enchant_water_call));}
    if(s.enchant_bow_force){put(out,uint8_t{100});put(out,uint8_t(s.enchant_bow_force));}
    const int bits=s.enchant_frost_step*8+s.enchant_deep_breath*2+s.enchant_silk_touch;
    const int tag=s.enchant_depth_grip?52+s.enchant_mending*24+bits:
        s.enchant_mending?28+bits:s.enchant_frost_step?4+bits:
        s.enchant_deep_breath?(s.enchant_silk_touch?7:4)+s.enchant_deep_breath:s.enchant_silk_touch?4:1;
    put(out,uint8_t(tag));put(out,uint16_t(s.type));put(out,uint8_t(s.count));put(out,uint32_t(s.damage));
    for(int rank:{s.enchant_durability,s.enchant_efficiency,s.enchant_fortune,s.enchant_sharpness,s.enchant_protection,
                  s.enchant_looting,s.enchant_feather_falling})put(out,uint8_t(rank));
    put(out,uint8_t(s.custom_name.size()));out+=s.custom_name;
    return out;
}
inline bool has_pair(const std::string& packed,uint8_t id,uint8_t rank){
    if(packed.size()<5||uint8_t(packed[0])!=103)return false;
    const auto rows=uint8_t(packed[1]);
    if(!rows||packed.size()<std::size_t(3+2*rows))return false;
    for(unsigned i=0;i<rows;++i)
        if(uint8_t(packed[2+2*i])==id&&uint8_t(packed[3+2*i])==rank)return true;
    return false;
}
}
