#include "rendering/vulkan/lighting/PreviewLightInvalidation.h"
#include <cassert>
#include <cstdint>
#include <iostream>
using OptiCraft::Vulkan::previewLightAffected;
using OptiCraft::Vulkan::previewSkyAffected;
struct Key {int32_t dimension,x,y,z;};
int main(){
    uint32_t affected=0,checked=0;
    for(int d=-1;d<=1;++d)for(int x=-3;x<=3;++x)for(int y=-3;y<=3;++y)for(int z=-3;z<=3;++z){
        const bool want=d==0&&x>=-1&&x<=1&&y>=-1&&y<=1&&z>=-1&&z<=1;
        const Key core{3,-50,7,-100},other{3+d,-50+x,7+y,-100+z};
        assert(previewLightAffected(core,other)==want);
        assert(previewLightAffected(other,core)==want);affected+=want;++checked;
    }
    assert(affected==27);
    assert(!previewLightAffected(Key{0,INT32_MIN,0,0},Key{0,INT32_MAX,0,0}));
    assert(previewLightAffected(Key{0,INT32_MIN,0,0},Key{0,INT32_MIN+1,0,0}));
    uint32_t skyChecked=0,skyAffected=0;
    for(int d=-1;d<=1;++d)for(int x=-3;x<=3;++x)for(int y=-42;y<=42;++y)for(int z=-3;z<=3;++z){
        const bool want=d==0&&x>=-1&&x<=1&&y>=-1&&z>=-1&&z<=1;
        assert(previewSkyAffected(Key{3,-50,7,-100},Key{3+d,-50+x,7+y,-100+z})==want);
        ++skyChecked;skyAffected+=want;
    }
    assert(skyAffected==396);
    assert(previewSkyAffected(Key{0,0,INT32_MIN,0},Key{0,0,INT32_MAX,0}));
    assert(!previewSkyAffected(Key{0,0,INT32_MAX,0},Key{0,0,INT32_MIN,0}));
    std::cout<<"Stage141 vertical sky invalidation: "<<skyChecked<<" offsets, "<<skyAffected<<" affected PASS\n";
    std::cout<<"Stage140 preview invalidation: "<<checked<<" offsets, 27 affected, dimension and overflow guards PASS\n";
}
