#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <span>

namespace World_Material_Palette {
enum class Kind : uint8_t { Unchanged, Vegetation, Stone, MossyStone, Water };
// Rectangles are obtained from named sprites in the active atlas manifest.
// The source bitmap and its UVs are unchanged; both uploaders use this list.
struct Tile { int x,y,w,h;Kind kind; };
inline constexpr Kind classify(std::string_view name) noexcept {
    using K=Kind;
    constexpr std::array vegetation{
        std::string_view("grass_top"),std::string_view("grass_side"),std::string_view("oak_leaves"),
        std::string_view("birch_leaves"),std::string_view("spruce_leaves"),std::string_view("jungle_leaves"),
        std::string_view("acacia_leaves"),std::string_view("beech_leaves"),std::string_view("redwood_leaves"),
        std::string_view("mangrove_leaves"),std::string_view("willow_leaves"),std::string_view("baobab_leaves"),
        std::string_view("palm_leaves"),std::string_view("aspen_leaves"),std::string_view("tall_grass"),
        std::string_view("tall_grass_dense"),std::string_view("fern"),std::string_view("moss"),
        std::string_view("bog_grass"),std::string_view("oc_long_grass_upper"),std::string_view("oc_long_grass_lower"),
        std::string_view("oc_large_fern_upper"),std::string_view("oc_large_fern_lower"),std::string_view("oc_wall_vine")};
    if(std::ranges::find(vegetation,name)!=vegetation.end())return K::Vegetation;
    if(name=="stone"||name=="cobblestone"||name=="deep_stone"||name=="gravel")return K::Stone;
    if(name=="mossy_stone"||name=="oc_masonry_moss")return K::MossyStone;
    if(name=="water")return K::Water;
    return K::Unchanged;
}
inline uint8_t channel(int v)noexcept{return static_cast<uint8_t>(std::clamp(v,0,255));}
// Work in the source display-space byte palette exactly once, before each
// backend uploads it. Preserve alpha, hue distinctions between foliage,
// the dirt pixels on grass-side and all non-selected sprites.
inline void shade(uint8_t* p,Kind kind) noexcept {
    if(!p[3]||kind==Kind::Unchanged)return;
    const int r=p[0],g=p[1],b=p[2];
    const bool green=g>r+8&&g>b+8;
    if(kind==Kind::Vegetation||kind==Kind::MossyStone){
        if(green){
            p[0]=channel(r+(g-r)*24/100);
            p[1]=channel(g-(g-r)*22/100);
            p[2]=channel(b+(g-b)*7/100);
            return;
        }
        if(kind==Kind::Vegetation)return;
    }
    if(kind==Kind::Stone||kind==Kind::MossyStone){
        // Subtle mineral patina; keep the darkest details and exact pattern.
        const int energy=std::min(4,(r+g+b)/78);
        p[0]=channel(r+energy);
        p[1]=channel(g);
        p[2]=channel(b-energy);
        return;
    }
    if(kind==Kind::Water&&b>g+6&&b>r+6){
        // Slate-teal water without changing transparency or animation.
        p[0]=channel(r+(b-r)*5/100);
        p[1]=channel(g+(b-g)*17/100);
        p[2]=channel(b-(b-g)*25/100);
    }
}
inline void apply(std::span<uint8_t> rgba,int width,int height,bool verticallyFlipped,
                  std::span<const Tile> tiles)noexcept{
    if(width<=0||height<=0||uint64_t(width)*uint64_t(height)>rgba.size()/4)return;
    for(size_t i=0;i<tiles.size();++i){
        const auto& tile=tiles[i];
        if(tile.x<0||tile.y<0||tile.w<=0||tile.h<=0||tile.x>width-tile.w||tile.y>height-tile.h)continue;
        // A manifest alias of the same rectangle must not recolor it twice.
        bool overlaps=false;
        for(size_t j=0;j<i;++j){
            const auto& other=tiles[j];
            if(other.x<0||other.y<0||other.w<=0||other.h<=0||other.x>width-other.w||other.y>height-other.h)continue;
            if(tile.x<other.x+other.w&&other.x<tile.x+tile.w&&tile.y<other.y+other.h&&other.y<tile.y+tile.h){overlaps=true;break;}
        }
        if(overlaps)continue;
        for(int row=0;row<tile.h;++row){
            const int y=verticallyFlipped?height-1-(tile.y+row):tile.y+row;
            auto* dst=rgba.data()+(size_t(y)*width+tile.x)*4;
            for(int col=0;col<tile.w;++col)shade(dst+size_t(col)*4,tile.kind);
        }
    }
}
}
