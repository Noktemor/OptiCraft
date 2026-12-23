#include "world/storage/World_Checkpoint.h"
#include "world/storage/Atomic_File.h"
#include "world/storage/World_File.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
thread_local bool capture=false;
std::atomic<unsigned> owner_sync{0},other_sync{0};
std::atomic<bool> fail_background{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    if(capture)++owner_sync;
    else {
        ++other_sync;
        if(fail_background.exchange(false)){errno=EIO;return -1;}
    }
    return __real_fsync(fd);
}
std::string read(const fs::path&p){std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};}
bool write(const fs::path&p,const std::string& s){return Atomic_File::replace(p,[&](std::ostream&o){o<<s;});}
int main(){
    const auto root=(std::getenv("OPTICRAFT_QA_EXTFS")?fs::current_path():fs::temp_directory_path())/("oc-work-stage-"+std::to_string(Clock::now().time_since_epoch().count()));
    struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
    fs::create_directories(root);
    if(!write(root/"world.json","{}\n")||!write(root/"test0.txt","baseline"))return 1;
    World_Checkpoint cp;if(!cp.open(root))return 2;
    const auto work=cp.working();
    World_File world(work/"world.json");
    const auto start_background=[&]{return world.capture_checkpoint([&](Checkpoint_Region_Sources regions){
        return cp.start_background(std::move(regions));
    });};
    std::vector<double> pauses,totals;
    unsigned captureCalls=0,backgroundCalls=0;
    for(int r=1;r<=8;++r){
        const auto value=std::to_string(r);
        Chunk_Block_Grid grid;grid.fill(r%2?Block_Types::Stone:Block_Types::Dirt);grid.set_meta(1,2,3,uint8_t(r));
        if(!world.save_chunk(0,0,0,"Classic",grid)||!world.flush_chunks("Classic"))return 13;
        const auto start=Clock::now();owner_sync=0;other_sync=0;capture=true;
        {
            Atomic_File::Deferred_Work_Staging staging(work);
            for(int i=0;i<30;++i)if(!write(work/("test"+std::to_string(i)+".txt"),value))return 3;
            if(!start_background())return 4;
        }
        capture=false;
        pauses.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        captureCalls+=owner_sync;
        if(!cp.wait_background().value_or(false))return 5;
        totals.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        backgroundCalls+=other_sync;
        const auto committed=World_Checkpoint::metadata(root).parent_path();
        for(int i=0;i<30;++i)if(read(committed/("test"+std::to_string(i)+".txt"))!=value)return 6;
        Region_File::forget_under(committed);
        World_File saved(committed/"world.json");Chunk_Block_Grid restored;
        const bool loaded=saved.load_chunk(0,0,0,"Classic",restored);
        if(!loaded||restored.get(0,0,0)!=grid.get(0,0,0)||restored.get_meta(1,2,3)!=r){
            std::cerr<<"round="<<r<<" loaded="<<loaded<<" id="<<int(restored.get(0,0,0))<<" expected="<<int(grid.get(0,0,0))<<" meta="<<int(restored.get_meta(1,2,3))<<'\n';return 14;
        }
        Region_File::forget_under(committed);
    }
    // Background durability failure may not publish the unsynced work.
    // A retry must recover the same bytes without rewriting cleared dirty files.
    fail_background=true;capture=true;
    {
        Atomic_File::Deferred_Work_Staging staging(work);
        if(!write(work/"test0.txt","retry-bytes")||!start_background())return 15;
    }
    capture=false;
    if(cp.wait_background().value_or(true)||fail_background||
       read(World_Checkpoint::metadata(root).parent_path()/"test0.txt")!="8")return 16;
    if(!start_background()||!cp.wait_background().value_or(false)||
       read(World_Checkpoint::metadata(root).parent_path()/"test0.txt")!="retry-bytes")return 17;
    // The captured revision must remain exact after working-file replacement.
    {
        Atomic_File::Deferred_Work_Staging staging(work);
        if(!write(work/"test0.txt","captured")||!start_background())return 7;
    }
    if(!write(work/"test0.txt","later")||!cp.wait_background().value_or(false))return 8;
    if(read(World_Checkpoint::metadata(root).parent_path()/"test0.txt")!="captured")return 9;
    // Outside the managed work root and after scope, durability stays immediate.
    owner_sync=0;capture=true;
    {
        Atomic_File::Deferred_Work_Staging staging(work);
        if(!write(root/"outside.txt","durable"))return 10;
    }
    if(!write(work/"test0.txt","manual"))return 11;
    capture=false;if(owner_sync!=4)return 12;
    Region_File::forget_under(work);
    std::sort(pauses.begin(),pauses.end());std::sort(totals.begin(),totals.end());
    std::cout<<"CHECKPOINT_SYNC capture_calls="<<captureCalls<<" background_calls="<<backgroundCalls
             <<" p50_ms="<<pauses[4]<<" max_ms="<<pauses.back()<<" end_to_end_p50_ms="<<totals[4]
             <<" 8x30 files+OPCR exact; injected sync failure prior intact/retry; later edit isolated; outside/manual calls="<<owner_sync<<'\n';
}
