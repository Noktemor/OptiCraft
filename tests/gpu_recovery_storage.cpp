#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include <filesystem>
#include <iostream>
#include <chrono>
#include <fstream>
using namespace OptiCraft::Vulkan;
int main(){
 namespace fs=std::filesystem;int n=0,fail=0;
 auto check=[&](bool ok,const char* msg){++n;fail+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 const auto root=fs::temp_directory_path()/("oc-recovery-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);
 const auto path=root/"world.region";OwnedRecoveryJob job;job.key={-13,4,17};job.region=std::make_shared<Region_File>(path);
 job.words.blocks.fill(0);job.words.metadata.fill(0);
 for(unsigned i=0;i<32768;++i){job.words.blocks[i/2]|=uint32_t(i%6)<<((i%2)*16);job.words.metadata[i/4]|=uint32_t((i*17)%256)<<((i%4)*8);}
 check(OwnedRecoveryJob::write(job),"commit exact GPU payload");job.region.reset();
 {Region_File r(path);Chunk_Block_Grid grid;check(r.read(job.key,grid),"reopen after simulated VRAM destruction");unsigned mismatch=0;for(unsigned i=0;i<32768;++i){const int x=i%32,z=(i/32)%32,y=i/1024;mismatch+=uint32_t(grid.get(x,y,z))!=i%6;mismatch+=grid.get_meta(x,y,z)!=(i*17)%256;}check(mismatch==0,"65536 block/metadata comparisons");}
 job.region=std::make_shared<Region_File>(path);job.words.blocks[0]=0x0000ffff;check(!OwnedRecoveryJob::write(job),"unknown block rejects backup");job.region.reset();
 {Region_File r(path);Chunk_Block_Grid grid;check(r.read(job.key,grid)&&grid.get(0,0,0)==Block_Types::Air&&grid.get_meta(1,0,0)==17,"previous disk image preserved");}
 const auto blocked=root/"blocked";{std::ofstream f(blocked);f<<"not a directory";}job.region=std::make_shared<Region_File>(blocked/"world.region");job.words.blocks[0]=0x00010000;check(!OwnedRecoveryJob::write(job),"disk error denies publication receipt");job.region.reset();fs::remove_all(root);std::cout<<n-fail<<'/'<<n<<'\n';return fail!=0;
}
