#include "world/generation/Gpu_Village_Source_Validity.h"
#include <cassert>
#include <cstdint>
#include <vector>
#include <limits>
using namespace Gpu_Village_Source_Validity;
struct Key {int32_t x,y,z,dimension;};
struct Upload {bool uploadVoxels=true;struct Packet {Key position;bool lightOnly=false;} packet;};
struct Release {Key key;};
struct Batch {uint64_t streamRecordSerial=1;std::vector<Upload> uploads;std::vector<Release> releases;};
int main(){
    const ChunkKey core{10,5,-20};
    Batch b;
    assert(observe(b,0,core,3,true)==Impact::None);
    b.uploads.push_back({true,{{10,5,-20,3},false}});
    assert(observe(b,0,core,3,true)==Impact::VoxelsInHalo);
    b.uploads.front().packet.lightOnly=true;
    assert(observe(b,0,core,3,true)==Impact::None);
    b.uploads.front().packet.lightOnly=false;
    b.uploads.front().uploadVoxels=false;
    assert(observe(b,0,core,3,true)==Impact::None);
    b.uploads.clear();
    b.releases.push_back({{10,6,-21,3}});
    assert(observe(b,0,core,3,true)==Impact::VoxelsInHalo);
    b.releases.front().key.y=9;
    assert(observe(b,0,core,3,true)==Impact::UpperSkyColumn);
    assert(observe(b,0,core,3,false)==Impact::None);
    b.releases.front().key.dimension=4;
    assert(observe(b,0,core,3,true)==Impact::None);
    b.releases.clear();
    b.streamRecordSerial=4;
    assert(observe(b,2,core,3,true)==Impact::MissedBatch);
    assert(observe(b,4,core,3,true)==Impact::None);
    assert(observe(b,3,core,3,true)==Impact::None);
    b.streamRecordSerial=0;
    assert(observe(b,3,core,3,true)==Impact::MissedBatch);
    // INT32 boundaries must be evaluated in int64, never wrapped.
    const ChunkKey edge{INT32_MAX,INT32_MIN,INT32_MIN};
    assert(changed(edge,3,Key{INT32_MIN,INT32_MIN,INT32_MIN,3},true)==Impact::None);
    assert(changed(edge,3,Key{INT32_MAX,INT32_MIN,INT32_MIN,3},true)==Impact::VoxelsInHalo);
    assert(changed(edge,3,Key{INT32_MAX,INT32_MAX,INT32_MIN,3},true)==Impact::UpperSkyColumn);
    // Exhaustive halo/sky plane conservativeness across numerous offsets.
    for(int dx=-5;dx<=5;++dx)for(int dy=-5;dy<=5;++dy)for(int dz=-5;dz<=5;++dz){
        const auto result=changed(core,3,Key{core.x+dx,core.y+dy,core.z+dz,3},true);
        const bool lateral=dx>=-1&&dx<=1&&dz>=-1&&dz<=1;
        const auto expected=lateral && dy>=-1 && dy<=1 ? Impact::VoxelsInHalo :
             lateral && dy>1?Impact::UpperSkyColumn:Impact::None;
        assert(result==expected);
    }
}
