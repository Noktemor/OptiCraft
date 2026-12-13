#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <cerrno>
#include <unistd.h>
using namespace OptiCraft::Vulkan;
namespace fs=std::filesystem;
static unsigned syncs=0,fail_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){++syncs;if(syncs==fail_at){errno=EIO;return -1;}return __real_fsync(fd);}
static std::shared_ptr<OwnedRecoveryJob> make(std::shared_ptr<Region_File> r,int y){
 auto job=std::make_shared<OwnedRecoveryJob>();job->region=std::move(r);job->key={-2,y,7};job->words.blocks.fill(0);job->words.metadata.fill(0);
 for(unsigned i=0;i<32768;++i){job->words.blocks[i/2]|=uint32_t((i+y)%6)<<((i%2)*16);job->words.metadata[i/4]|=uint32_t((i*17+y)%256)<<((i%4)*8);}return job;
}
static bool save(const std::shared_ptr<OwnedRecoveryJob>& a,const std::shared_ptr<OwnedRecoveryJob>& b){
#ifdef OC_BEFORE
 return OwnedRecoveryJob::write(*a)&&OwnedRecoveryJob::write(*b);
#else
 OwnedRecoveryBatch batch;batch.jobs={a,b};batch.count=2;return OwnedRecoveryBatch::write(batch);
#endif
}
static bool match(Region_File& r,int y){Chunk_Block_Grid g;if(!r.read({-2,y,7},g))return false;for(unsigned i=0;i<32768;++i){int x=i%32,z=(i/32)%32,h=i/1024;if(uint32_t(g.get(x,h,z))!=(i+y)%6||g.get_meta(x,h,z)!=(i*17+y)%256)return false;}return true;}
int main(){
 int n=0,bad=0;auto check=[&](bool ok,const char* msg){++n;bad+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 auto dir=fs::temp_directory_path()/("oc-batch-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(dir);auto path=dir/"world.region";
 {auto r=std::make_shared<Region_File>(path);check(r->prepare_index(),"initialize region");unsigned before=syncs;bool ok=true;auto start=std::chrono::steady_clock::now();for(int y=0;y<64;y+=2)ok=save(make(r,y),make(r,y+1))&&ok;
 auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();std::cout<<"new64 fsync="<<syncs-before<<" elapsed_ms="<<ms<<'\n';check(ok,"64 new chunks accepted");check(syncs-before==64,"two fsync per pair");
 before=syncs;ok=true;for(int y=0;y<64;y+=2)ok=save(make(r,y),make(r,y+1))&&ok;check(ok&&syncs==before,"duplicate batches do not sync");}
 {Region_File r(path);bool ok=true;for(int y=0;y<64;++y)ok=match(r,y)&&ok;check(ok,"64 exact chunks reopened");}
 for(unsigned phase=1;phase<=2;++phase){auto r=std::make_shared<Region_File>(path);auto a=make(r,64+phase*2),b=make(r,65+phase*2);fail_at=syncs+phase;check(!save(a,b),"sync failure denies receipt");fail_at=0;unsigned before=syncs;check(save(a,b)&&syncs>before,"retry commits dirty records");r.reset();a.reset();b.reset();Region_File reopened(path);check(match(reopened,64+phase*2)&&match(reopened,65+phase*2),"both retry records restored");}
 {auto r=std::make_shared<Region_File>(path);auto a=make(r,80),b=make(r,81);b->words.blocks[0]=0x0000ffff;unsigned before=syncs;check(!save(a,b),"invalid second chunk rejects batch");check(syncs==before&&!r->contains(a->key),"validation before any disk mutation");}
#ifndef OC_BEFORE
 {auto r=std::make_shared<Region_File>(path);auto other=std::make_shared<Region_File>(dir/"other.region");OwnedRecoveryBatch batch;batch.count=2;batch.jobs={make(r,90),make(other,91)};check(!OwnedRecoveryBatch::write(batch),"mixed region batch rejected");batch.jobs={make(r,90),make(r,90)};check(!OwnedRecoveryBatch::write(batch),"duplicate key batch rejected");std::vector<Region_File::Key> keys{{0,0,0}};std::vector<const Chunk_Block_Grid*> blocks;check(!r->write_batch_if_changed(keys,blocks),"mismatched input rejected");blocks.push_back(nullptr);check(!r->write_batch_if_changed(keys,blocks),"null input rejected");}
#endif
 fs::remove_all(dir);std::cout<<n-bad<<'/'<<n<<'\n';return bad!=0;
}
