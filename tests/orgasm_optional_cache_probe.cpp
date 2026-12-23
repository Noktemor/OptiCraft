#include "world/storage/Chunk_IO.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
namespace fs=std::filesystem;
std::atomic<bool> hold=false,entered=false,fail_flush=false;
std::thread::id owner;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    if(std::this_thread::get_id()!=owner&&hold){
        entered=true;const auto end=std::chrono::steady_clock::now()+5s;
        while(hold&&std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(1ms);
    }
    if(fail_flush){errno=EIO;return -1;}
    return __real_fsync(fd);
}
int main(){
    owner=std::this_thread::get_id();
    const auto root=fs::current_path()/("optional-budget-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{fs::path p;~Cleanup(){Region_File::forget_under(p);std::error_code e;fs::remove_all(p,e);}}cleanup{root};
    fs::create_directories(root);
    auto region=Region_File::get(root/"world.region");if(!region->prepare_index())return 1;
    Chunk_IO io(8);
    Chunk_Block_Grid proc,author;proc.fill(Block_Types::Stone);author.fill(Block_Types::Prismarine_Bricks);
    Region_File::Key a{0,0,0},b{1,0,0},c{2,0,0},d{3,0,0};
    // One cache write is pinned in the actual writer's region fsync.
    hold=true;
    if(!io.enqueue_procedural_write(region,a,proc)){hold=false;return 2;}
    for(int i=0;i<500&&!entered;++i)std::this_thread::sleep_for(2ms);
    if(!entered){hold=false;return 3;}
    if(!io.enqueue_procedural_write(region,b,proc)){hold=false;return 4;}
    if(io.enqueue_procedural_write(region,c,proc)){hold=false;return 5;}
    // Promote queued optional B into mandatory author: credit is returned,
    // but its actual stage stays held and now carries authored bytes.
    if(!io.enqueue_live_write(region,b,author,{},false)){hold=false;return 6;}
    if(!io.enqueue_procedural_write(region,c,proc)){hold=false;return 7;}
    if(io.enqueue_procedural_write(region,d,proc)){hold=false;return 8;}
    // Two optional stages + one author; five writer stages remain available
    // even while disk is stalled. Fill with distinct required snapshots.
    for(int i=10;i<15;++i)if(!io.enqueue_live_write(region,{i,0,0},author,{},false)){hold=false;return 9;}
    hold=false;
    if(!io.drain())return 10;
    Chunk_Block_Grid out;
    for(int i=10;i<15;++i){
        const bool got=region->read({i,0,0},out);
        if(!got||out.get(0,0,0)!=Block_Types::Prismarine_Bricks){
            std::cerr<<"author "<<i<<" read="<<got<<" id="<<int(out.get(0,0,0))<<" expected="<<int(Block_Types::Prismarine_Bricks)<<'\n';return 11;
        }
    }
    if(!region->read(b,out)||out.get(0,0,0)!=Block_Types::Prismarine_Bricks)return 12;
    if(region->read(d,out))return 13;
    if(!io.enqueue_procedural_write(region,d,proc)||!io.drain()||!region->read(d,out)||out.get(0,0,0)!=Block_Types::Stone)return 14;
    // An actual failed optional fsync may leave staged index data, but must
    // not retain optional queue ownership or block future required admission.
    const Region_File::Key failure{99,0,0};
    fail_flush=true;
    if(!io.enqueue_procedural_write(region,failure,proc)||!io.drain()){fail_flush=false;return 15;}
    fail_flush=false;
    if(!io.enqueue_live_write(region,failure,author,{},false)||!io.drain()||!region->read(failure,out)||
       out.get(0,0,0)!=Block_Types::Prismarine_Bricks)return 16;
    std::cout<<"OPTIONAL_CACHE_LIMIT 2/8 including inflight; queued promotion returned credit; 6 author snapshots retained; rejected optional absent, resumed after drain, optional fsync failure did not pin mandatory writer PASS\n";
}
