#pragma once
#include "entities/player/Inventory.h"
#include <algorithm>
#include <cstdint>
#include <istream>
#include <ostream>
namespace Village_Food {
inline constexpr unsigned ready=12,capacity=24;
inline constexpr unsigned value(Block_Types type) noexcept{
    switch(type){
        case Block_Types::Bread:return 4;
        case Block_Types::Carrot:case Block_Types::Potato:case Block_Types::Beetroot:return 1;
        default:return 0;
    }
}
inline bool can_take(uint8_t points,Block_Types type) noexcept{
    const auto v=value(type);return v&&points<=capacity&&v<=capacity-points;
}
inline bool take(uint8_t& points,Item_Stack& item) noexcept{
    if(item.is_empty()||!can_take(points,item.type))return false;
    const auto v=value(item.type);
    const int n=std::min(item.count,int((capacity-points)/v));
    if(n<=0)return false;
    points=uint8_t(points+unsigned(n)*v);
    item.count-=n;if(item.count<=0)item={};
    return true;
}
// Wheat is an ingredient, not a food point. Reserve at most two kernels
// between harvests. A full bread reserve cannot swallow excess wheat.
inline bool can_take_wheat(uint8_t points,uint8_t wheat) noexcept{
    return points<=capacity&&wheat<=2&&3*((capacity-points)/4)+2>wheat;
}
inline bool take_wheat(uint8_t& points,uint8_t& wheat,Item_Stack& stack) noexcept{
    if(stack.is_empty()||stack.type!=Block_Types::Wheat||!can_take_wheat(points,wheat))return false;
    const int bread_space=(capacity-points)/4;
    const int n=std::min(stack.count,3*bread_space+2-int(wheat));
    const int total=wheat+n,bread=std::min(total/3,bread_space);
    wheat=uint8_t(total-3*bread);points=uint8_t(points+4*bread);
    stack.count-=n;if(stack.count<=0)stack={};
    return n>0;
}
inline void write_wheat(std::ostream& out,uint64_t id,uint8_t wheat){
    if(wheat&&wheat<=2)out<<"W "<<id<<' '<<unsigned(wheat)<<'\n';
}
inline bool read_wheat(std::istream& in,uint64_t& id,uint8_t& wheat){
    unsigned n;if(!(in>>id>>n)||!id||!n||n>2)return false;
    if(!in.eof())in>>std::ws;
    if(!in.eof()||in.bad())return false;
    wheat=uint8_t(n);return true;
}
inline bool willing(uint8_t points) noexcept {return points>=ready&&points<=capacity;}
inline void spend(uint8_t& points) noexcept {if(willing(points))points=uint8_t(points-ready);}
// Points are already consumed food. Sharing moves the reserve, never
// fabricates a physical bread/carrot stack from a mixed reserve.
inline unsigned share(uint8_t& donor,uint8_t& receiver) noexcept{
    if(donor!=capacity||receiver>=ready)return 0;
    const unsigned n=ready-receiver;
    donor=uint8_t(donor-n);receiver=uint8_t(receiver+n);return n;
}
inline void write(std::ostream& out,uint64_t id,uint8_t points){
    if(points&&points<=capacity)out<<"F "<<id<<' '<<unsigned(points)<<'\n';
}
inline bool read(std::istream& in,uint64_t& id,uint8_t& points){
    unsigned n;if(!(in>>id>>n)||!id||!n||n>capacity)return false;
    if(!in.eof())in>>std::ws;
    if(!in.eof()||in.bad())return false;
    points=uint8_t(n);return true;
}
}
