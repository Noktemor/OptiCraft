#pragma once
#include "world/storage/Inventory_Codec.h"
#include <span>
#include <iomanip>
#include <istream>
#include <ostream>
#include <string_view>

namespace Coffer_Payload {
using namespace World_Transaction::item_codec_detail;
inline constexpr auto type=Block_Types::Rift_Coffer;
inline constexpr size_t slots=coffer_slots;
inline constexpr size_t hex_limit=2*max_coffer_bytes;
inline bool pack(std::span<const Item_Stack> items,Item_Stack& out) {
    if(items.size()!=slots)return false;
    Item_Stack result{type,1};
    bool occupied=false;
    for(const auto& s:items){
        if(s.type==type||s.coffer)return false;
        occupied|=!s.is_empty();
    }
    if(occupied){
        std::string bytes(1,'\1');
        for(const auto& s:items)if(!put_stack(bytes,s))return false;
        result.coffer=std::make_shared<const std::string>(std::move(bytes));
    }
    out=std::move(result);return true;
}
inline bool unpack(const Item_Stack& item,std::span<Item_Stack> dst) {
    if(item.type!=type||item.count!=1||dst.size()!=slots)return false;
    if(!item.coffer){for(auto& s:dst)s={};return true;}
    World_Transaction::detail::Reader r{*item.coffer};uint8_t version=0;
    if(r.remaining.size()>max_coffer_bytes||!r.get(version)||version!=1)return false;
    std::array<Item_Stack,slots> staged;
    for(auto& s:staged)if(!get_stack(r,s,false))return false;
    if(!r.remaining.empty())return false;
    for(size_t i=0;i<slots;++i)dst[i]=std::move(staged[i]);
    return true;
}
inline bool equal(const Item_Stack& a,const Item_Stack& b) noexcept {
    return a.coffer==b.coffer||(a.coffer&&b.coffer&&*a.coffer==*b.coffer);
}
inline void write_hex(std::ostream& out,const Item_Stack& item) {
    static constexpr char hex[]="0123456789abcdef";
    if(!item.coffer){out.put('-');return;}
    for(unsigned char c:*item.coffer){out.put(hex[c>>4]);out.put(hex[c&15]);}
}
inline bool read_hex(std::string_view hex,Item_Stack& item) {
    if(item.type!=type||item.count!=1)return false;
    if(hex=="-"){item.coffer.reset();return true;}
    if(hex.empty()||hex.size()>hex_limit||hex.size()%2)return false;
    const auto nibble=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
    std::string bytes;bytes.reserve(hex.size()/2);
    for(size_t i=0;i<hex.size();i+=2){
        const int a=nibble(hex[i]),b=nibble(hex[i+1]);if(a<0||b<0)return false;
        bytes.push_back(static_cast<char>(a*16+b));
    }
    if(!coffer_bytes_valid(bytes))return false;
    item.coffer=std::make_shared<const std::string>(std::move(bytes));
    return true;
}
inline bool read_token(std::istream& in,Item_Stack& item) {
    std::string token;
    return bool(in>>std::setw(hex_limit+1)>>token)&&read_hex(token,item);
}
}
