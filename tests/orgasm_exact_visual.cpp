#include "world/chunks/Orgasm_Exact_Visual.h"
#include <cassert>
#include <iostream>
using namespace OptiCraft::Vulkan;
int main(){
    Chunk_Residency::Exact_Visual_Cache cache;
    auto image=[](ChunkKey k,size_t bytes=0){
        auto p=std::make_shared<PreparedChunk>();p->key=k;p->instance=123;p->containsBlocks=true;
        p->blockWords.resize(bytes/4);return p;};
    const ChunkKey a{0,-10,2,9},b{0,-10,3,9},c{0,12,1,7};
    auto p=image(a,8192);assert(cache.insert(p)&&cache.suppress_background(a)&&cache.image(a));
    assert(!cache.insert(image(a))&&cache.size()==1);
    auto r=cache.refresh([](auto){return true;},[&](auto k){return k==a;});
    assert(r.newAuthority==1&&!cache.suppress_background(a)&&cache.image(a));
    r=cache.refresh([](auto){return true;},[](auto){return false;});
    assert(r.newAuthority==0&&!cache.suppress_background(a)); // preserve picture until real commit
    assert(cache.insert(image(b))&&cache.insert(image(c)));
    assert(cache.erase_column(-10,9)==2&&cache.size()==1);
    r=cache.refresh([](auto){return false;},[](auto){return true;});
    assert(r.retired==1&&cache.bytes()==0&&!cache.size());
    for(int i=0;i<256;++i)assert(cache.insert(image({0,i,0,0})));
    assert(!cache.insert(image({0,257,0,0})));cache.clear();
    assert(!cache.insert(image(a,16u<<20))&&cache.bytes()==0);
    std::cout<<"exact visual bounded ownership, signed coords, authority latch, invalidation PASS\n";
}
