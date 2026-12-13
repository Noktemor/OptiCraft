#include "world/storage/Chunk_IO.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <new>
#include <thread>
static thread_local int local_fail=-1;
static std::atomic<int> worker_fail{-1};
static std::thread::id main_thread;
void* operator new(std::size_t n) {
    if (local_fail>=0 && local_fail--==0) throw std::bad_alloc();
    if (std::this_thread::get_id()!=main_thread) {
        int old=worker_fail.load();
        while(old>=0) { if(worker_fail.compare_exchange_weak(old,old-1)) { if(old==0)throw std::bad_alloc();break; } }
    }
    if (auto p=std::malloc(n?n:1))return p;throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
int main(int argc,char** argv){
    main_thread=std::this_thread::get_id();
    namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/ ("oc-bg-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    Chunk_Block_Grid a,b;a.fill(Block_Types::Stone);a.set_meta(1,1,1,3);b.fill(Block_Types::Dirt);b.set_meta(1,1,1,9);
    int pass=0,total=0, injected=0;
    auto check=[&](bool v){++total;pass+=v;if(!v)std::cerr<<"FAIL "<<total<<'\n';};
    const Region_File::Key k{1,0,1}, k2{2,0,1};
    std::string mode=argc>1?argv[1]:"all";
    if(mode=="all"||mode=="reader") {
        auto r=std::make_shared<Region_File>(root/"read.region");check(r->write(k,a));Chunk_IO io(2);
        std::vector<Region_File::Key> keys(64,k);
        for(int n=0;n<20;++n){
            std::vector<uint32_t> stages;local_fail=n;bool fault=false;
            try{io.read_batch(r,keys,stages);}catch(const std::bad_alloc&){fault=true;++injected;}
            local_fail=-1;
            if(fault){bool clear=true;for(auto i:stages)clear&=i==Chunk_IO::kNone;check(clear);if(!clear){for(auto i:stages)if(i!=Chunk_IO::kNone)io.release_stage(i);}}
            else {for(auto i:stages)if(i!=Chunk_IO::kNone)io.release_stage(i);}
            io.read_batch(r,keys,stages);bool good=stages.size()==64;for(auto i:stages){good&=i!=Chunk_IO::kNone;if(i!=Chunk_IO::kNone)io.release_stage(i);}check(good);
        }
    }
    if(mode=="all"||mode=="writer") {
        for(int n=0;n<32;++n){
            auto r=std::make_shared<Region_File>(root/("write"+std::to_string(n)+".region"));check(r->write(k,a));Chunk_IO io(2);
            worker_fail=n;check(io.enqueue_write(r,k,b));bool ok=io.drain();worker_fail=-1;if(!ok)ok=io.drain();check(ok);
            Chunk_Block_Grid out;check(r->read(k,out)&&out.get(0,0,0)==Block_Types::Dirt&&out.get_meta(1,1,1)==9);
            check(io.enqueue_write(r,k2,a)&&io.drain());
        }
    }
    if(mode=="all"||mode=="region") {
        for(int n=0;n<40;++n){
            auto path=root/("region"+std::to_string(n)+".region");
            {Region_File r(path);check(r.write(k,a));local_fail=n;try{r.write(k2,b);}catch(const std::bad_alloc&){++injected;}local_fail=-1;check(r.write(k2,b));}
            {Region_File r(path);Chunk_Block_Grid out;check(r.read(k,out)&&out.get_meta(1,1,1)==3);check(r.read(k2,out)&&out.get_meta(1,1,1)==9);}
        }
    }
    if(mode=="all"||mode=="concurrent") {
        auto r=std::make_shared<Region_File>(root/"concurrent.region");check(r->write(k,a));Chunk_IO io(2);std::atomic<int> good{0};
        auto read=[&]{std::vector<Region_File::Key> keys(48,k);for(int n=0;n<20;++n){std::vector<uint32_t> stages;io.read_batch(r,keys,stages);bool ok=stages.size()==48;for(auto i:stages){ok&=i!=Chunk_IO::kNone;if(i!=Chunk_IO::kNone)io.release_stage(i);}good+=ok;}};
        std::thread x(read),y(read);x.join();y.join();check(good==40);
    }
    fs::remove_all(root);std::cout<<pass<<'/'<<total<<" checks; "<<injected<<" caught injected faults\n";return pass!=total;
}
