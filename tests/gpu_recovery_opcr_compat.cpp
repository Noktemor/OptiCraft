// Cross-version fixture: use the same source with the old and new storage implementations.
#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include <cstdlib>
#include <iostream>
using namespace OptiCraft::Vulkan;
int main(){
 const char* path=std::getenv("OC_COMPAT_PATH");const char* mode=std::getenv("OC_COMPAT_MODE");if(!path||!mode)return 2;
 auto region=std::make_shared<Region_File>(path);OwnedRecoveryJob job;job.region=region;job.key={-1,2,3};job.words.blocks.fill(0);job.words.metadata.fill(0);
 for(unsigned i=0;i<32768;++i){job.words.blocks[i/2]|=uint32_t(i%6)<<((i%2)*16);job.words.metadata[i/4]|=uint32_t((i*17)%256)<<((i%4)*8);}
 Chunk_Block_Grid grid;if(!OwnedRecoveryJob::decode(job,grid))return 1;
 if(std::string(mode)=="write"){bool ok=OwnedRecoveryJob::write(job);std::cout<<(ok?"PASS":"FAIL")<<" write fixture\n";return !ok;}
 if(!region->read(job.key,grid))return 1;
 for(unsigned i=0;i<32768;++i){unsigned x=i%32,z=(i/32)%32,y=i/1024;if(uint32_t(grid.get(x,y,z))!=i%6||grid.get_meta(x,y,z)!=(i*17)%256)return 1;}
 std::cout<<"PASS 65536 exact comparisons using reader\n";return 0;
}
