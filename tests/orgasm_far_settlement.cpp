#include "world/chunks/Orgasm_Far_Settlement.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
    Structure_Template t;t.width=4;t.height=8;t.depth=4;t.entrance_x=1;t.entrance_z=0;
    for(int z=0;z<4;++z)for(int x=0;x<4;++x){
        t.voxels.push_back({int16_t(x),0,int16_t(z),Block_Types::Stone});
        t.voxels.push_back({int16_t(x),1,int16_t(z),Block_Types::Spruce_Planks});
        t.voxels.push_back({int16_t(x),int16_t(2+std::min(x,3-x)),int16_t(z),Block_Types::Cobblestone});
        t.voxels.push_back({int16_t(x),6,int16_t(z),Block_Types::Air});
        t.voxels.push_back({int16_t(x),-1,int16_t(z),Block_Types::Stone});
    }
    size_t checks=0;
    auto solid=[](Block_Types t){return t!=Block_Types::Air&&t!=Block_Types::Water;};
    for(int rotation=0;rotation<4;++rotation)for(int x:{-33,-1,0,31,32}){
        Structure_Instance inst;inst.entrance_world_x=x;inst.entrance_world_z=-32;inst.base_world_y=70;inst.rotation=rotation;
        Far_Settlement_Builder b;
        assert(!b.can_admit(600000,1)&&!b.can_admit(1,9000));
        assert(b.add(t,inst,-256,-256,256,256,solid));
        auto f=b.finish(1);assert(f&&f->sites==1&&f->buildings==1&&!f->patches.empty());
        for(const auto& p:f->patches){
            assert(p.X-p.x<=2&&p.Z-p.z<=2&&p.low==70&&p.high>=73&&p.high<=74);
            assert(p.wall==uint16_t(Block_Types::Spruce_Planks)&&p.roof==uint16_t(Block_Types::Cobblestone));
            assert(f->covers(far_settlement_floor(p.x,32),far_settlement_floor(p.z,32)));
            ++checks;
        }
        for(const auto v:t.voxels)if(v.y>=0&&solid(v.type)){
            int wx,y,wz;Structure_Pack::world_position(t,inst,v,wx,y,wz);
            auto it=std::find_if(f->patches.begin(),f->patches.end(),[&](const auto& p){return wx>=p.x&&wx<p.X&&wz>=p.z&&wz<p.Z;});
            assert(it!=f->patches.end()&&y>=it->low&&y<it->high);
            ++checks;
        }
    }
    Structure_Instance inst;inst.entrance_world_x=-1;inst.entrance_world_z=0;inst.base_world_y=70;
    Far_Settlement_Builder b;std::stop_source stop;stop.request_stop();
    assert(!b.add(t,inst,-100,-100,100,100,solid,stop.get_token()));
    assert(b.finish(0)->patches.empty());
    assert(b.add(t,inst,0,0,2,2,solid));
    auto clipped=b.finish(1);for(const auto& p:clipped->patches){assert(p.x>=0&&p.z>=0&&p.X<=2&&p.Z<=2);++checks;}
    std::cout<<"validated "<<checks<<" rotated/negative/edge patch and exact-source bounds\n";
}
