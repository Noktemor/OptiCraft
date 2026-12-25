#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
#include <glm/vec3.hpp>
// Sparse tint ranges belong only to the dynamic item triangle list. Terrain
// Chunk_Vertex and all distant packed geometry keep their existing layouts.
struct Item_Tint_Range {size_t first=0,count=0;uint32_t pigment=0;};
namespace Item_Tint {
inline bool explicit_rgb(uint32_t v) noexcept {return (v&0xff000000u)==0x01000000u;}
inline glm::vec3 rgb(uint32_t p) noexcept {
    if(!explicit_rgb(p))return glm::vec3(1.f);
    return {(16.f+float((p>>16)&255u))/271.f,(16.f+float((p>>8)&255u))/271.f,(16.f+float(p&255u))/271.f};
}
inline void mark(std::vector<Item_Tint_Range>* ranges,size_t first,size_t end,uint32_t p){
    if(!ranges||end<=first||!explicit_rgb(p))return;
    if(!ranges->empty()){
        auto& back=ranges->back();
        if(back.pigment==p&&back.first+back.count==first){back.count+=end-first;return;}
    }
    ranges->push_back({first,end-first,p});
}
inline bool valid(std::span<const Item_Tint_Range> ranges,size_t size) noexcept {
    size_t end=0;
    for(auto r:ranges){
        if(!explicit_rgb(r.pigment)||!r.count||r.first%3||r.count%3||r.first<end||r.first>size||r.count>size-r.first)return false;
        end=r.first+r.count;
    }
    return true;
}
// Monotonic cursor used while copying the already-built dynamic geometry.
inline uint32_t at(std::span<const Item_Tint_Range> ranges,size_t& cursor,size_t index) noexcept {
    while(cursor<ranges.size()&&index>=ranges[cursor].first+ranges[cursor].count)++cursor;
    return cursor<ranges.size()&&index>=ranges[cursor].first?ranges[cursor].pigment:0u;
}
}
