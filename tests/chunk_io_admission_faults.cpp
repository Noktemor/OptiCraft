#include "world/storage/Chunk_IO.h"
#include <cstdlib>
#include <new>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <chrono>
static thread_local int fail=-1;
void* operator new(std::size_t n){if(fail>=0&&fail--==0)throw std::bad_alloc();if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept{std::free(p);}void operator delete(void* p,std::size_t) noexcept{std::free(p);}
int main(){namespace fs=std::filesystem;auto path=fs::temp_directory_path()/("oc-admission-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));{std::ofstream f(path);f<<"blocked";}int total=0,passed=0,refused=0;auto check=[&](bool b){++total;passed+=b;};
 Chunk_Block_Grid a,b;a.fill(Block_Types::Stone);a.set_meta(1,1,1,3);b.fill(Block_Types::Dirt);b.set(0,0,0,Block_Types::Stone);b.set_meta(1,1,1,9);
 for(int n=0;n<12;++n){auto r=std::make_shared<Region_File>(path/"world.region");Chunk_IO io(1);Region_File::Key k{1,0,1};bool accepted=false;fail=n;try{accepted=io.enqueue_write(r,k,b);}catch(const std::bad_alloc&){}fail=-1;if(!accepted)++refused;
 if(!accepted){auto stage=io.acquire_stage();check(stage!=Chunk_IO::kNone);if(stage!=Chunk_IO::kNone)io.release_stage(stage);}else{io.drain();check(io.has_saved(r,k));}
 check(io.enqueue_write(r,k,b));io.drain();
 }
 for(int n=0;n<8;++n){auto r=std::make_shared<Region_File>(path/"world.region");Chunk_IO io(1);Region_File::Key k{1,0,1};io.enqueue_write(r,k,a);io.drain();bool accepted=false;fail=n;try{accepted=io.enqueue_write(r,k,b);}catch(const std::bad_alloc&){}fail=-1;if(!accepted)++refused;
 std::vector<uint32_t> stages;io.read_batch(r,{k},stages);bool good=stages.size()==1&&stages[0]!=Chunk_IO::kNone;if(good){auto& g=io.stage(stages[0]);good=g.get(1,0,0)==(accepted?Block_Types::Dirt:Block_Types::Stone)&&g.get_meta(1,1,1)==(accepted?9:3);io.release_stage(stages[0]);}check(good);check(io.enqueue_write(r,k,b));io.drain();}
 fs::remove(path);std::cout<<passed<<'/'<<total<<" checks, "<<refused<<" refused writes\n";return passed!=total;}
