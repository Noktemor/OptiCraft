#include "rendering/vulkan/streaming/GpuRecoveryRestore.h"
#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cerrno>
#include <unistd.h>
using namespace OptiCraft::Vulkan;
namespace fs=std::filesystem;
static unsigned syncs=0,fail_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){++syncs;if(syncs==fail_at){errno=EIO;return -1;}return __real_fsync(fd);}
int main(){
 int n=0,bad=0;auto check=[&](bool ok,const char* msg){++n;bad+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 auto dir=fs::temp_directory_path()/("oc-provenance-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(dir);auto path=dir/"world.region";
 OwnedRecoveryJob job;job.key={-2,3,7};job.words.blocks.fill(0);job.words.metadata.fill(0);
 for(unsigned i=0;i<32768;++i){job.words.blocks[i/2]|=uint32_t(i%6)<<((i%2)*16);job.words.metadata[i/4]|=uint32_t((i*17)%256)<<((i%4)*8);}
 job.region=std::make_shared<Region_File>(path);Chunk_Block_Grid grid;check(OwnedRecoveryJob::decode(job,grid),"decode source");
 auto normal=Region_File::Key{3,4,5};check(job.region->write(normal,grid),"normal metadata save");check(OwnedRecoveryJob::write(job),"procedural commit");
 auto plain=job;plain.key={1,2,3};plain.words.metadata.fill(0);check(OwnedRecoveryJob::write(plain),"procedural commit without metadata");job.region.reset();plain.region.reset();
 {Region_File r(path);check(r.prepare_index(),"reopen");check(!r.recovery_snapshot_cached(normal),"ordinary record not trusted after reopen");check(r.recovery_snapshot_cached(job.key),"procedural marker survives reopen");auto w=readGpuRecoverySnapshot(r,job.key);check(w&&w->blocks==job.words.blocks&&w->metadata==job.words.metadata,"exact blocks and metadata across sessions");auto v=readGpuRecoverySnapshot(r,plain.key);check(v&&v->blocks==plain.words.blocks&&v->metadata==plain.words.metadata,"metadata-free record restores exactly");check(!readGpuRecoverySnapshot(r,normal),"ordinary snapshot cannot use GPU restore");}
 job.region=std::make_shared<Region_File>(path);auto before=syncs;check(OwnedRecoveryJob::write(job)&&syncs==before,"dedup still zero fsync after reopen");check(job.region->write_if_changed(job.key,grid),"byte-identical CPU save revokes marker");check(!job.region->recovery_snapshot_cached(job.key),"session marker revoked");job.region.reset();
 {Region_File r(path);check(r.prepare_index()&&!r.recovery_snapshot_cached(job.key)&&!readGpuRecoverySnapshot(r,job.key),"CPU revocation survives reopen");check(r.read(job.key,grid),"CPU payload still readable");}
 for(unsigned phase=1;phase<=2;++phase){job.key={10,int(phase),-8};job.region=std::make_shared<Region_File>(path);fail_at=syncs+phase;check(!OwnedRecoveryJob::write(job),"failed commit not acknowledged");check(!job.region->recovery_snapshot_cached(job.key),"no admission after failed commit");fail_at=0;check(OwnedRecoveryJob::write(job),"retry commits");job.region.reset();Region_File r(path);check(r.prepare_index()&&bool(readGpuRecoverySnapshot(r,job.key)),"retry marker durable");}
 job.key={11,0,0};job.region=std::make_shared<Region_File>(path);job.words.metadata.fill(0x01010101);check(OwnedRecoveryJob::write(job),"max-size snapshot remains writable");job.region.reset();
 {Region_File r(path);check(r.prepare_index()&&!r.recovery_snapshot_cached(job.key),"max-size snapshot safely uses CPU fallback");check(r.read(job.key,grid),"max-size snapshot survives reopen");}
 auto damaged=dir/"damaged.region";job.key={0,0,0};job.words.metadata.fill(0);job.region=std::make_shared<Region_File>(damaged);check(OwnedRecoveryJob::write(job),"damage fixture written");job.region.reset();
 {std::fstream f(damaged,std::ios::in|std::ios::out|std::ios::binary);auto u32=[&](uint64_t p){uint32_t v=0;f.seekg(p);f.read(reinterpret_cast<char*>(&v),4);return v;};auto u64=[&](uint64_t p){uint64_t v=0;f.seekg(p);f.read(reinterpret_cast<char*>(&v),8);return v;};auto h=u64(36)>u64(292)?0:256;auto page=uint64_t(u32(u64(h+12)+12))*512;auto payload=uint64_t(u32(page+12))*512;char c;f.seekg(payload+8);f.read(&c,1);c^=1;f.seekp(payload+8);f.write(&c,1);}
 {Region_File r(damaged);check(r.prepare_index(),"corrupt payload does not corrupt index");check(!readGpuRecoverySnapshot(r,job.key),"CRC damage denies restore");check(!r.recovery_snapshot_cached(job.key),"failed restore revokes cached admission");}
 fs::remove_all(dir);std::cout<<n-bad<<'/'<<n<<'\n';return bad!=0;
}
