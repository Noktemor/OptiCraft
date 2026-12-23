#pragma once
#include "world/storage/Inventory_Codec.h"
#include <array>
#include <cstdint>
#include <istream>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace Anchor_Vault_Save {
inline constexpr size_t slots=27;
inline constexpr std::string_view magic="OCAVLT01";
// Worst case: all slots hold a coffer, each with a maximum valid payload
// and the canonical item header/name. No recursively nested coffers.
inline constexpr size_t max_payload=slots*(114+World_Transaction::item_codec_detail::max_coffer_bytes);
inline bool write(std::ostream& out,std::span<const Item_Stack> cells) noexcept{
    if(cells.size()!=slots)return false;
    try{
        std::string payload;
        for(const auto& item:cells)
            if(!World_Transaction::item_codec_detail::put_stack(payload,item))return false;
        if(payload.size()<slots||payload.size()>max_payload)return false;
        std::string record(magic);
        World_Transaction::detail::put(record,static_cast<uint32_t>(payload.size()));
        record+=payload;
        out.write(record.data(),static_cast<std::streamsize>(record.size()));
        return bool(out);
    }catch(...){return false;}
}
inline bool read(std::istream& in,std::span<Item_Stack> cells) noexcept{
    if(cells.size()!=slots)return false;
    try{
        std::array<char,magic.size()+sizeof(uint32_t)> header;
        if(!in.read(header.data(),static_cast<std::streamsize>(header.size())))return false;
        const std::string_view raw(header.data(),header.size());
        if(!raw.starts_with(magic))return false;
        World_Transaction::detail::Reader size_header{raw.substr(magic.size())};
        uint32_t len=0;
        if(!size_header.get(len)||len<slots||len>max_payload)return false;
        std::string payload(len,'\0');
        if(!in.read(payload.data(),static_cast<std::streamsize>(len))||
           in.rdbuf()->sgetc()!=std::char_traits<char>::eof())return false;
        World_Transaction::detail::Reader r{payload};
        std::array<Item_Stack,slots> staged;
        for(auto& item:staged)
            if(!World_Transaction::item_codec_detail::get_stack(r,item))return false;
        if(!r.remaining.empty())return false;
        static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
        for(size_t i=0;i<slots;++i)cells[i]=std::move(staged[i]);
        return true;
    }catch(...){return false;}
}
}
