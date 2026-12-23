#pragma once
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <cstdlib>

namespace Minimap_Tile_Bytes {
inline constexpr uint32_t magic=0x334d434f;
inline constexpr size_t max_tiles=4096, header_size=12, record_size=648;
inline constexpr size_t max_bytes=header_size+max_tiles*record_size;
inline bool checkpoint_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_AUTOSAVE_MINIMAP_CAPTURE");return !v||v[0]!='0';}();
    return enabled;
}
// Only the visual tile cache, never the authored waypoint text or generic sidecars.
inline bool valid_relative(const std::filesystem::path& p){
    if(p.empty()||p.is_absolute()||p.has_parent_path())return false;
    const auto n=p.string();
    if(n=="waypoints.txt.tiles")return true;
    constexpr std::string_view prefix="waypoints_",suffix=".txt.tiles";
    if(!n.starts_with(prefix)||!n.ends_with(suffix)||n.size()<=prefix.size()+suffix.size())return false;
    const auto dim=std::string_view(n).substr(prefix.size(),n.size()-prefix.size()-suffix.size());
    if(dim.size()>64)return false;
    for(const char c:dim)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return false;
    return true;
}
inline bool valid(std::span<const char> bytes)noexcept{
    if(bytes.size()<header_size||bytes.size()>max_bytes)return false;
    uint32_t header=0,count=0;std::memcpy(&header,bytes.data(),4);std::memcpy(&count,bytes.data()+8,4);
    return header==magic&&count<=max_tiles&&bytes.size()==header_size+size_t(count)*record_size;
}
template<class Cache> std::vector<char> encode(uint32_t seed,const Cache& tiles){
    if(tiles.size()>max_tiles)throw std::length_error("Minimap tile count");
    std::vector<char> bytes(header_size+tiles.size()*record_size);char* dst=bytes.data();
    auto put=[&](const auto& v){std::memcpy(dst,&v,sizeof(v));dst+=sizeof(v);};
    put(magic);put(seed);put(uint32_t(tiles.size()));
    for(const auto& [key,t]:tiles){
        static_assert(sizeof(t.pixels)==256&&sizeof(t.accurate_pixels)==256&&sizeof(t.heights)==128);
        put(int32_t(key.first));put(int32_t(key.second));put(t.pixels);put(t.accurate_pixels);put(t.heights);
    }
    return bytes;
}
}
