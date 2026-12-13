#include "world/storage/Chunk_IO.h"
#include "world/storage/World_Checkpoint.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <stdexcept>
namespace fs=std::filesystem;
#ifdef OC_BEFORE
struct NoPause {};
static NoPause pause(Chunk_IO&) {return {};}
static bool cache(Chunk_IO& io,const std::shared_ptr<Region_File>& r,Region_File::Key k,const Chunk_Block_Grid& b){return io.enqueue_write(r,k,b);}
#else
static auto pause(Chunk_IO& io){return io.pause_procedural_writes();}
static bool cache(Chunk_IO& io,const std::shared_ptr<Region_File>& r,Region_File::Key k,const Chunk_Block_Grid& b){return io.enqueue_procedural_write(r,k,b);}
#endif
int main(){
 const auto root=fs::temp_directory_path()/("oc-checkpoint-bg-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 fs::create_directories(root);{std::ofstream(root/"world.json")<<"{}\n";}
 int n=0,pass=0;auto check=[&](bool ok,const char* label){++n;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 {
 World_Checkpoint cp; if(!cp.open(root))return 2;
 const auto work=cp.working(); auto r=Region_File::get(work/"Terra.region"); Chunk_IO io(16);
 Chunk_Block_Grid a,b;a.fill(Block_Types::Stone);a.set_meta(1,1,1,3);b.fill(Block_Types::Dirt);b.set_meta(1,1,1,9);
 const Region_File::Key pre{1,0,0},required{2,0,0},late{3,0,0},nested{4,0,0},after{5,0,0},error{6,0,0};
 auto equals=[&](Region_File::Key k,Block_Types t,int meta){Chunk_Block_Grid out;return r->read(k,out)&&out.get(0,0,0)==t&&out.get_meta(1,1,1)==meta;};
 check(cache(io,r,pre,a),"pre-barrier cache accepted");
 {
 auto guard=pause(io);
 check(io.enqueue_write(r,required,b),"required write admitted during barrier");
 check(io.drain(),"accepted writes drained");
 check(equals(pre,Block_Types::Stone,3),"previously accepted cache retained");
 check(equals(required,Block_Types::Dirt,9),"required edit retained");
 bool late_accepted=true;std::thread worker([&]{late_accepted=cache(io,r,late,a);});worker.join();
 check(!late_accepted,"late producer rejected after drain");
 {auto inner=pause(io);check(!cache(io,r,nested,a),"nested barrier closed");}
 check(!cache(io,r,nested,a),"outer barrier remains closed");
 std::atomic<int> accepted{0};std::thread x([&]{for(int i=0;i<128;++i)accepted+=cache(io,r,{100+i,0,0},a);});
 std::thread y([&]{for(int i=0;i<128;++i)accepted+=cache(io,r,{300+i,0,0},a);});x.join();y.join();
 check(accepted==0,"256 concurrent cache attempts rejected");
 check(io.drain(),"no outstanding writes before snapshot");
 check(Region_File::checkpoint_under(work,[&]{return cp.commit();}),"real checkpoint committed");
 auto committed=World_Checkpoint::metadata(root).parent_path();Region_File saved(committed/"Terra.region");Chunk_Block_Grid out;
 check(saved.read(required,out)&&out.get_meta(1,1,1)==9,"required edit present in snapshot");
 check(saved.read(pre,out)&&out.get_meta(1,1,1)==3,"accepted cache present in snapshot");
 check(!saved.read(late,out),"late cache absent from snapshot");
 check(!saved.read(nested,out),"nested attempts absent from snapshot");
 check(!cache(io,r,late,a),"barrier remains closed after publication until scope exit");
 }
 check(cache(io,r,after,a)&&io.drain(),"cache resumes after checkpoint");
 check(equals(after,Block_Types::Stone,3),"resumed cache written");
 try {auto guard=pause(io);check(!cache(io,r,error,a),"cache denied in failing scope");throw std::runtime_error("test");}catch(const std::runtime_error&){}
 check(cache(io,r,error,b)&&io.drain(),"cache resumes after exception");
 check(equals(error,Block_Types::Dirt,9),"post-exception data preserved");
 Region_File::forget_under(work);
 }
 fs::remove_all(root);std::cout<<pass<<'/'<<n<<" checks\n";return pass!=n;
}
