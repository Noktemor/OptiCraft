#pragma once
#include "entities/player/Inventory.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <istream>
#include <ostream>
namespace Village_Seeds {
inline constexpr unsigned capacity=4;
inline constexpr std::array types{Block_Types::Wheat_Seeds,Block_Types::Carrot,Block_Types::Potato,Block_Types::Beetroot_Seeds};
inline std::optional<size_t> index(Block_Types b) noexcept{
    for(size_t i=0;i<types.size();++i)if(types[i]==b)return i;return {};
}
struct Stock {
    std::array<uint8_t,4> count{};
    bool can_take(Block_Types type)const noexcept{
        const auto i=index(type);return i&&count[*i]<capacity;
    }
    bool can_take_any()const noexcept{for(auto n:count)if(n<capacity)return true;return false;}
    bool take(Item_Stack& stack) noexcept{
        const auto i=index(stack.type);if(stack.is_empty()||!i||count[*i]>=capacity)return false;
        const int n=std::min(stack.count,int(capacity-count[*i]));
        count[*i]+=n;stack.count-=n;if(!stack.count)stack={};return n>0;
    }
    std::optional<size_t> choose(size_t preferred)const noexcept{
        if(preferred<count.size()&&count[preferred])return preferred;
        for(size_t i=0;i<count.size();++i)if(count[i])return i;return {};
    }
    void spend(size_t i) noexcept{if(i<count.size()&&count[i])--count[i];}
    void write(std::ostream& out,uint64_t id)const{
        bool any=false;
        for(auto n:count){if(n>capacity)return;any|=n!=0;}
        if(any){out<<"P "<<id;for(auto n:count)out<<' '<<unsigned(n);out<<'\n';}
    }
    static bool read(std::istream& in,uint64_t& id,Stock& result){
        Stock s; if(!(in>>id)||!id)return false;bool any=false;
        for(auto& n:s.count){unsigned x;if(!(in>>x)||x>capacity)return false;n=uint8_t(x);any|=n!=0;}
        if(!in.eof())in>>std::ws;
        if(!any||!in.eof()||in.bad())return false;result=s;return true;
    }
};
}
