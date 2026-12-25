#include "rendering/atlas/World_Material_Palette.h"
#include <array>
#include <cassert>
#include <iostream>
using namespace World_Material_Palette;
int main(){
    assert(classify("grass_top")==Kind::Vegetation&&classify("oak_leaves")==Kind::Vegetation);
    assert(classify("water")==Kind::Water&&classify("stone")==Kind::Stone&&classify("mossy_stone")==Kind::MossyStone);
    for(auto name:{"lava","cherry_leaves","glowwood_leaves","slime_grass","sky_vine","oc_water_bucket","dirt","sand","oc_trophy_zombie_front"})
        assert(classify(name)==Kind::Unchanged);
    // Representative bytes from four material classes, an unchanged item,
    // the brown part of a grass side, and a fully transparent sprite pixel.
    std::array<uint8_t,32> src{70,125,35,255,100,80,45,255,45,100,165,177,90,90,90,255,
      90,120,60,0,24,43,99,255,80,116,44,200,127,35,20,255};
    const std::array<Tile,5> tiles{{{0,0,2,1,Kind::Vegetation},{2,0,1,1,Kind::Water},{3,0,1,1,Kind::Stone},
                                   {0,1,1,1,Kind::Vegetation},{2,1,1,1,Kind::MossyStone}}};
    auto a=src;apply(a,4,2,false,tiles);
    assert(a[0]>src[0]&&a[1]<src[1]&&a[2]>src[2]);
    assert(std::equal(a.begin()+4,a.begin()+8,src.begin()+4)); // grass-side dirt left intact
    assert(a[8]>src[8]&&a[9]>src[9]&&a[10]<src[10]);
    assert(a[12]>90&&a[13]==90&&a[14]<90);
    assert(std::equal(a.begin()+16,a.begin()+24,src.begin()+16)); // transparent and unlisted unchanged
    assert(a[24]>src[24]&&a[25]<src[25]);
    assert(std::equal(a.begin()+28,a.end(),src.begin()+28));
    for(size_t i=3;i<a.size();i+=4)assert(a[i]==src[i]);
    auto gl=src;std::swap_ranges(gl.begin(),gl.begin()+16,gl.begin()+16);
    apply(gl,4,2,true,tiles);std::swap_ranges(gl.begin(),gl.begin()+16,gl.begin()+16);
    assert(gl==a); // GL row reversal and Vulkan source rows yield identical texels.
    auto duplicate=src;std::array<Tile,6> aliased{tiles[0],tiles[1],tiles[2],tiles[3],tiles[4],tiles[0]};
    apply(duplicate,4,2,false,aliased);assert(duplicate==a);
    auto invalid=src;const std::array<Tile,3> bad{{{-1,0,1,1,Kind::Water},{4,0,1,1,Kind::Stone},{0,0,9,9,Kind::Vegetation}}};
    apply(invalid,4,2,false,bad);assert(invalid==src);
    auto tiny=src;apply(std::span(tiny).first(8),4,2,false,tiles);assert(tiny==src);
    std::cout<<"PASS natural material selection, pixel/alpha invariants, GL/Vulkan row parity, bounds and alias protection.\n";
}
