#include "world/structures/Mine_Layout.h"
#include "world/structures/Mine_Regions.h"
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
void validate(uint32_t seed){
    const auto mine=make_mine_layout(seed);
    // Deliberately unaligned negative world anchor, stressing all XYZ borders.
    const int ox=-251+int(seed%27),oy=11+int(seed%9),oz=-165+int(seed%21);
    const int cx0=Mine_Regions::floor_div(ox,32),cx1=Mine_Regions::floor_div(ox+mine.size_x-1,32);
    const int cy0=Mine_Regions::floor_div(oy,32),cy1=Mine_Regions::floor_div(oy+mine.size_y-1,32);
    const int cz0=Mine_Regions::floor_div(oz,32),cz1=Mine_Regions::floor_div(oz+mine.size_z-1,32);
    std::map<Key,Block_Types> merged;
    for(int cy=cy0;cy<=cy1;++cy)for(int cz=cz0;cz<=cz1;++cz)for(int cx=cx0;cx<=cx1;++cx){
        std::vector<uint32_t> words;
        Generation_Overlay gpu(cx,cy,cz,words,nullptr,nullptr,true);
        assert(gpu.capture_native_scene());
        const int wx=cx*32,wy=cy*32,wz=cz*32;
        const int lx0=std::max(0,wx-ox),lx1=std::min(mine.size_x-1,wx+31-ox);
        const int lz0=std::max(0,wz-oz),lz1=std::min(mine.size_z-1,wz+31-oz);
        std::vector<const Mine_Block*> clipped;
        for(int tz=lz0/Mine_Layout::tile_size;tz<=lz1/Mine_Layout::tile_size;++tz)
          for(int tx=lx0/Mine_Layout::tile_size;tx<=lx1/Mine_Layout::tile_size;++tx){
            const int tile=tz*Mine_Layout::tile_count+tx;
            for(uint32_t i=mine.tile_offsets[size_t(tile)];i<mine.tile_offsets[size_t(tile+1)];++i){
                const auto& b=mine.blocks[i];
                const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
                if(x>=wx&&x<wx+32&&y>=wy&&y<wy+32&&z>=wz&&z<wz+32)
                    clipped.push_back(&b);
            }
          }
        size_t naive=0;
        for(const auto& b:mine.blocks){
            const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
            naive+=x>=wx&&x<wx+32&&y>=wy&&y<wy+32&&z>=wz&&z<wz+32;
        }
        assert(clipped.size()==naive);
        for(const auto* p:clipped){
            const auto& b=*p;
            const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
            gpu.set_block(x-wx,y-wy,z-wz,b.type);
            assert(merged.emplace(Key{x,y,z},b.type).second);
        }
        assert(words.size()<=Gpu_Overlay_Work::max_commands);
        Gpu_Overlay_Work certified;
        assert(certified.prepare_certified_snapshot(0,words));
        assert(certified.valid_certified_snapshot_input());
        std::vector<uint32_t> plain;
        Generation_Overlay cpu(cx,cy,cz,plain);
        for(const auto* p:clipped){
            const auto& b=*p;
            const int x=ox+b.x,y=oy+b.y,z=oz+b.z;
            cpu.set_block(x-wx,y-wy,z-wz,b.type);
        }
        assert(plain.size()==words.size()-8192);
        assert(std::equal(plain.begin(),plain.end(),words.end()-plain.size()));
    }
    assert(merged.size()==mine.blocks.size());
}
}
int main(){
    for(uint32_t seed=1;seed<=24;++seed)validate(seed*0x85ebca6bu);
    std::cout<<"mines: 24 full CPU/native overlays certified; 3D clips and ordering PASS\n";
}
