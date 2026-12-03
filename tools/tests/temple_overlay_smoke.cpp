#include "world/structures/Temple_Layout.h"
#include "world/structures/Temple_Regions.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <tuple>
#include <vector>

namespace {
using Key=std::tuple<int,int,int>;
struct Overlay_Probe {
    mutable std::vector<int> order;
    bool may_decorate_chunk(int,int,int) const {return false;}
    void decorate_column(Generation_Overlay&,int,int) const {}
    void place_villages_in_chunk(Generation_Overlay&) const {order.push_back(1);}
    void place_dungeons_in_chunk(Generation_Overlay&) const {order.push_back(2);}
    void place_mines_in_chunk(Generation_Overlay&) const {order.push_back(3);}
    void place_temples_in_chunk(Generation_Overlay&) const {order.push_back(4);}
    void place_oceans_in_chunk(Generation_Overlay&) const {order.push_back(5);}
    void place_fortresses_in_chunk(Generation_Overlay&) const {order.push_back(6);}
};
void validate(uint32_t seed,bool ruin){
    const auto temple=make_temple_layout(seed,ruin);
    const int ox=-99+int(seed%17),oy=72+int(seed%15),oz=-104+int(seed%19);
    const int cx0=Temple_Regions::floor_div(ox,32),cx1=Temple_Regions::floor_div(ox+temple.size_x-1,32);
    const int cy0=Temple_Regions::floor_div(oy,32),cy1=Temple_Regions::floor_div(oy+temple.size_y-1,32);
    const int cz0=Temple_Regions::floor_div(oz,32),cz1=Temple_Regions::floor_div(oz+temple.size_z-1,32);
    std::map<Key,Block_Types> merged;
    for(int cy=cy0;cy<=cy1;++cy)for(int cz=cz0;cz<=cz1;++cz)for(int cx=cx0;cx<=cx1;++cx){
        std::vector<uint32_t> native_words;
        Generation_Overlay native(cx,cy,cz,native_words,nullptr,nullptr,true);
        assert(native.capture_native_scene());
        const int wx=cx*32,wy=cy*32,wz=cz*32;
        const int lx0=std::max(0,wx-ox),lx1=std::min(temple.size_x-1,wx+31-ox);
        const int lz0=std::max(0,wz-oz),lz1=std::min(temple.size_z-1,wz+31-oz);
        std::vector<const Temple_Block*> clipped;
        for(int tz=lz0/Temple_Layout::tile_size;tz<=lz1/Temple_Layout::tile_size;++tz)
          for(int tx=lx0/Temple_Layout::tile_size;tx<=lx1/Temple_Layout::tile_size;++tx){
            const int tile=tz*Temple_Layout::tile_count+tx;
            for(uint32_t i=temple.tile_offsets[size_t(tile)];i<temple.tile_offsets[size_t(tile+1)];++i){
                const auto& b=temple.blocks[i];
                const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
                if(x>=wx&&x<wx+32&&y>=wy&&y<wy+32&&z>=wz&&z<wz+32)clipped.push_back(&b);
            }
          }
        size_t naive=0;
        for(const auto& b:temple.blocks){
            const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
            naive+=x>=wx&&x<wx+32&&y>=wy&&y<wy+32&&z>=wz&&z<wz+32;
        }
        assert(naive==clipped.size());
        for(const auto* b:clipped){
            const int x=ox+b->x,y=oy+b->y,z=oz+b->z;
            native.set_block(x-wx,y-wy,z-wz,b->type);
            assert(merged.emplace(Key{x,y,z},b->type).second);
        }
        assert(native_words.size()<=Gpu_Overlay_Work::max_commands);
        Gpu_Overlay_Work certified;
        assert(certified.prepare_certified_snapshot(0,native_words));
        assert(certified.valid_certified_snapshot_input());
        std::vector<uint32_t> cpu_words;
        Generation_Overlay cpu(cx,cy,cz,cpu_words);
        for(const auto* b:clipped){
            const int x=ox+b->x,y=oy+b->y,z=oz+b->z;
            cpu.set_block(x-wx,y-wy,z-wz,b->type);
        }
        assert(cpu_words.size()==native_words.size()-8192);
        assert(std::equal(cpu_words.begin(),cpu_words.end(),native_words.end()-cpu_words.size()));
    }
    assert(merged.size()==temple.blocks.size());
}
}
int main(){
    Overlay_Probe probe;
    std::vector<uint32_t> commands;
    {
        Generation_Overlay cpu(0,3,0,commands);
        collect_generation_overlay(probe,cpu);
        assert((probe.order==std::vector<int>{1,2,3,4,5,6}));
    }
    probe.order.clear();
    {
        Generation_Overlay gpu(0,3,0,commands,nullptr,nullptr,true);
        collect_generation_overlay(probe,gpu);
        assert((probe.order==std::vector<int>{2,3,4,5,6}));
    }
    for(uint32_t seed=1;seed<=16;++seed){validate(seed*0x85ebca6bu,false);validate(seed*0x85ebca6bu,true);}
    std::cout<<"temples: 32 CPU/native ordered overlay parity runs with 3D clipping PASS\n";
}
