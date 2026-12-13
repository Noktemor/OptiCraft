#pragma once
#include "world/storage/World_Wal.h"
#include <bit>
#include <tuple>
#include <string_view>
#include <type_traits>

// Logical redo envelope, not a live gameplay adapter. The owner must capture
// every participant, using a single canonical state codec per logical key.
// Stable entity/drop IDs must be assigned and persisted by future adapters.
namespace World_Transaction {
enum class Domain : uint8_t {
    Block=1, Player_Inventory=2, Player_State=3, Entity=4,
    Physical_Item=5, Block_Entity=6, Dimension_State=7, Global_State=8
};
struct Key {
    Domain domain{};
    std::string dimension; // stable registered name, never a filesystem path
    int32_t x=0,y=0,z=0;
    uint64_t id=0;
    bool operator==(const Key&) const = default;
    bool operator<(const Key& b) const noexcept {
        return std::tie(domain,dimension,x,y,z,id)<std::tie(b.domain,b.dimension,b.x,b.y,b.z,b.id);
    }
};
struct Change {
    Key key;
    uint16_t schema=1;
    // nullopt = absent object, distinct from a present empty state.
    std::optional<std::string> before, after;
    bool operator==(const Change&) const = default;
};
using Batch=std::vector<Change>;
struct Block_State {
    uint16_t type=0;
    uint8_t metadata=0;
    bool operator==(const Block_State&) const = default;
};
constexpr size_t max_changes=16384, max_dimension=128;
constexpr size_t header_size=16, change_header_size=36;
constexpr uint64_t magic=0x3158544c4157434full; // OCWALTX1

namespace detail {
template<class T> inline void put(std::string& out,T n) {
    static_assert(std::is_unsigned_v<T>);
    for(size_t i=0;i<sizeof(T);++i) out.push_back(static_cast<char>(static_cast<uint8_t>(n>>(i*8))));
}
struct Reader {
    std::string_view remaining;
    template<class T> bool get(T& n) noexcept {
        static_assert(std::is_unsigned_v<T>);
        if(remaining.size()<sizeof(T)) return false;
        n=0;
        for(size_t i=0;i<sizeof(T);++i) n|=static_cast<T>(static_cast<uint64_t>(static_cast<unsigned char>(remaining[i]))<<(i*8));
        remaining.remove_prefix(sizeof(T)); return true;
    }
    bool take(size_t n,std::string_view& s) noexcept {
        if(n>remaining.size()) return false;
        s=remaining.substr(0,n); remaining.remove_prefix(n); return true;
    }
};
inline bool dimension_valid(std::string_view d) noexcept {
    if(d.empty()||d.size()>max_dimension||d=="."||d=="..") return false;
    for(unsigned char c:d) if(c<0x21||c==0x7f||c=='/'||c=='\\') return false;
    return true;
}
inline bool global(Domain d) noexcept {
    return d==Domain::Player_Inventory||d==Domain::Player_State||d==Domain::Global_State;
}
inline bool required(Domain d) noexcept {
    return global(d)||d==Domain::Block||d==Domain::Dimension_State;
}
inline bool key_valid(const Key& k) noexcept {
    const bool zero=k.x==0&&k.y==0&&k.z==0;
    if(global(k.domain)) return k.dimension.empty()&&zero&&k.id==0;
    if(!dimension_valid(k.dimension)) return false;
    switch(k.domain) {
        case Domain::Block: case Domain::Block_Entity: return k.id==0;
        case Domain::Entity: case Domain::Physical_Item: return zero&&k.id!=0;
        case Domain::Dimension_State: return zero&&k.id==0;
        default: return false;
    }
}
inline bool shape_valid(const Key& k,uint16_t schema,bool has_before,bool has_after,
                        std::string_view before,std::string_view after) noexcept {
    if(!key_valid(k)||schema!=1||(!has_before&&!has_after)) return false;
    if(required(k.domain)&&(!has_before||!has_after)) return false;
    if(k.domain==Domain::Block&&(before.size()!=3||after.size()!=3)) return false;
    return has_before!=has_after||before!=after; // reject no-op including absent -> absent
}
inline std::string_view view(const std::optional<std::string>& s) noexcept { return s?std::string_view(*s):std::string_view{}; }
} // namespace detail

inline std::string block_bytes(Block_State b) {
    std::string result; result.reserve(3); detail::put(result,b.type); detail::put(result,b.metadata); return result;
}
inline std::optional<Block_State> block_state(std::string_view bytes) noexcept {
    detail::Reader r{bytes}; Block_State b;
    if(!r.get(b.type)||!r.get(b.metadata)||!r.remaining.empty()) return {};
    return b;
}

// Canonical order is independent of capture order. Duplicate keys, including
// conflicting schema variants, are rejected rather than silently coalesced.
inline std::optional<std::string> encode(const Batch& batch) noexcept {
    try {
        if(batch.empty()||batch.size()>max_changes) return {};
        size_t total=header_size;
        std::vector<const Change*> sorted; sorted.reserve(batch.size());
        for(const auto& c:batch) {
            const auto b=detail::view(c.before),a=detail::view(c.after);
            if(!detail::shape_valid(c.key,c.schema,c.before.has_value(),c.after.has_value(),b,a)) return {};
            for(size_t n:{change_header_size,c.key.dimension.size(),b.size(),a.size()}) {
                if(n>World_Wal::max_payload-total) return {};
                total+=n;
            }
            sorted.push_back(&c);
        }
        std::sort(sorted.begin(),sorted.end(),[](auto a,auto b){return a->key<b->key;});
        for(size_t i=1;i<sorted.size();++i) if(sorted[i-1]->key==sorted[i]->key) return {};
        std::string out; out.reserve(total);
        detail::put(out,magic); detail::put(out,static_cast<uint32_t>(batch.size())); detail::put(out,uint32_t{0});
        for(const auto* c:sorted) {
            const auto& k=c->key;
            detail::put(out,static_cast<uint8_t>(k.domain)); detail::put(out,uint8_t{0});
            detail::put(out,static_cast<uint16_t>(k.dimension.size()));
            for(int32_t v:{k.x,k.y,k.z}) detail::put(out,std::bit_cast<uint32_t>(v));
            detail::put(out,k.id); detail::put(out,c->schema);
            detail::put(out,static_cast<uint16_t>((c->before?1:0)|(c->after?2:0)));
            const auto b=detail::view(c->before),a=detail::view(c->after);
            detail::put(out,static_cast<uint32_t>(b.size())); detail::put(out,static_cast<uint32_t>(a.size()));
            out.append(k.dimension); if(c->before) out.append(*c->before); if(c->after) out.append(*c->after);
        }
        return out;
    } catch(...) { return {}; }
}

// Untrusted lengths are checked against the input before allocation. Return
// nothing for the entire batch if any entry is invalid, duplicated or trailing.
inline std::optional<Batch> decode(std::string_view bytes) noexcept {
    try {
        if(bytes.size()>World_Wal::max_payload) return {};
        detail::Reader r{bytes}; uint64_t m; uint32_t n,reserved;
        if(!r.get(m)||m!=magic||!r.get(n)||!r.get(reserved)||reserved||!n||n>max_changes||n>r.remaining.size()/change_header_size) return {};
        Batch result; result.reserve(n);
        for(uint32_t i=0;i<n;++i) {
            Change c; uint8_t domain,pad; uint16_t dim,flags; uint32_t x,y,z,nb,na;
            if(!r.get(domain)||!r.get(pad)||pad||!r.get(dim)||dim>max_dimension||
               !r.get(x)||!r.get(y)||!r.get(z)||!r.get(c.key.id)||!r.get(c.schema)||!r.get(flags)||flags>3||
               !r.get(nb)||!r.get(na)||(!(flags&1)&&nb)||(!(flags&2)&&na)) return {};
            std::string_view d,b,a;
            if(!r.take(dim,d)||!r.take(nb,b)||!r.take(na,a)) return {};
            c.key.domain=static_cast<Domain>(domain); c.key.dimension=d;
            c.key.x=std::bit_cast<int32_t>(x); c.key.y=std::bit_cast<int32_t>(y); c.key.z=std::bit_cast<int32_t>(z);
            if(!detail::shape_valid(c.key,c.schema,flags&1,flags&2,b,a)||(!result.empty()&&!(result.back().key<c.key))) return {};
            if(flags&1) c.before.emplace(b);
            if(flags&2) c.after.emplace(a);
            result.push_back(std::move(c));
        }
        if(!r.remaining.empty()) return {};
        return result;
    } catch(...) { return {}; }
}
inline World_Wal::Result append(World_Wal& wal,const Batch& batch) noexcept {
    const auto bytes=encode(batch);
    return bytes?wal.append(*bytes):World_Wal::Result::Rejected;
}
// Validate every envelope before exposing any logical transaction. Do not use
// as a streaming apply callback: replay must be staged in an isolated world.
inline std::optional<std::vector<Batch>> read_all(const World_Wal& wal) noexcept {
    try {
        auto raw=wal.read_all(); if(!raw) return {};
        std::vector<Batch> batches; batches.reserve(raw->size());
        for(auto& bytes:*raw) {
            auto batch=decode(bytes); if(!batch) return {};
            batches.push_back(std::move(*batch));
            std::string{}.swap(bytes);
        }
        return batches;
    } catch(...) { return {}; }
}
} // namespace World_Transaction
