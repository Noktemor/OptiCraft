#include "rendering/vulkan/streaming/GpuRecoveryRestore.h"
#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include "world/storage/Chunk_IO.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <cerrno>
#include <unistd.h>
using namespace OptiCraft::Vulkan;
static unsigned syncs=0,fail_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){++syncs;if(syncs==fail_at){errno=EIO;return -1;}return __real_fsync(fd);}
int main(){
 int n=0,bad=0;auto check=[&](bool ok,const char* name){++n;bad+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 auto dir=std::filesystem::temp_directory_path()/("oc-direct-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));std::filesystem::create_directories(dir);auto path=dir/"world.region";
 auto region=std::make_shared<Region_File>(path);check(region->prepare_index(),"index prepared");OwnedRecoveryJob job;job.region=region;job.key={-2,3,7};job.words.blocks.fill(0);job.words.metadata.fill(0);
 for(unsigned i=0;i<32768;++i){job.words.blocks[i/2]|=uint32_t(i%6)<<((i%2)*16);job.words.metadata[i/4]|=uint32_t((i*17)%256)<<((i%4)*8);}
 Chunk_Block_Grid grid;check(OwnedRecoveryJob::decode(job,grid),"grid decoded");
 check(!region->recovery_snapshot_cached(job.key),"absent record not trusted");check(region->write(job.key,grid),"ordinary save");check(!readGpuRecoverySnapshot(*region,job.key),"ordinary save not admitted");
 check(OwnedRecoveryJob::write(job),"durable recovery save");check(region->recovery_snapshot_cached(job.key),"session proof issued");
 unsigned before=syncs;auto words=readGpuRecoverySnapshot(*region,job.key);check(words && words->blocks==job.words.blocks && words->metadata==job.words.metadata,"32768 IDs and 32768 metadata bytes exact");check(syncs==before,"restore performs zero fsync");
 Chunk_IO io(4);check(io.confirm_recovery_snapshot(region,job.key),"owner sees recovery proof");
 check(region->write_if_changed(job.key,grid),"identical ordinary save");check(!io.confirm_recovery_snapshot(region,job.key),"ordinary save revokes proof even when identical");
 check(OwnedRecoveryJob::write(job),"recovery proof restored");region->invalidate_recovery_snapshot(job.key);check(!readGpuRecoverySnapshot(*region,job.key),"CPU acquisition invalidates proof");
 check(OwnedRecoveryJob::write(job),"recovery proof reissued");check(io.enqueue_write(region,job.key,grid),"CPU write queued");check(!io.confirm_recovery_snapshot(region,job.key),"pending or completed ordinary write denies restore");check(io.drain(),"ordinary writer drains");
 job.key={-2,4,7};fail_at=syncs+1;check(!OwnedRecoveryJob::write(job),"failed sync denies recovery");check(!region->recovery_snapshot_cached(job.key),"no proof on failed sync");fail_at=0;check(OwnedRecoveryJob::write(job),"retry commits");
 {Region_File reopened(path);check(reopened.prepare_index()&&reopened.contains(job.key),"saved snapshot survives reopen");check(bool(readGpuRecoverySnapshot(reopened,job.key)),"reopened procedural record uses direct GPU path");}
 job.region.reset();region.reset();std::filesystem::remove_all(dir);std::cout<<n-bad<<'/'<<n<<'\n';return bad!=0;
}
