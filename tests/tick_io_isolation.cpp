#include "world/storage/Chunk_IO.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <future>
#include <iostream>
#include <mutex>
#include <fstream>
#include <thread>
using namespace std::chrono_literals;
namespace fs=std::filesystem;
static std::mutex gate_mutex;
static std::condition_variable gate_cv;
static bool armed=false, entered=false, released=false;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    {std::unique_lock lock(gate_mutex);if(armed){armed=false;entered=true;gate_cv.notify_all();gate_cv.wait(lock,[]{return released;});}}
    return __real_fsync(fd);
}
static int total=0,fail=0;
static void check(bool ok,const char* n){++total;fail+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<n<<'\n';}
int main(){
    const auto dir=fs::temp_directory_path()/("oc-tick-io-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const Region_File::Key saved{1,2,3},queued{4,5,6},absent{-1,-2,-3};
    Chunk_Block_Grid grid;grid.fill(Block_Types::Stone);grid.set_meta(1,2,3,9);
    {
        auto cold=std::make_shared<Region_File>(dir/"cold.region");Chunk_IO io(4);
        check(io.has_saved(cold,absent),"unknown storage conservatively routed to reader");
        check(!fs::exists(dir/"cold.region"),"cold probe performs no filesystem creation");
        check(!io.confirm_unsaved(cold,absent),"unopened index not proof of absence");
    }
    {
        auto region=std::make_shared<Region_File>(dir/"world.region");Chunk_IO io(4);
        check(region->write(saved,grid),"initial durable write");
        check(io.has_saved(region,saved)&&!io.has_saved(region,absent)&&io.confirm_unsaved(region,absent),"warm index exact membership");
        {std::lock_guard lock(gate_mutex);armed=true;entered=false;released=false;}
        check(io.enqueue_write(region,queued,grid),"enqueue background write");
        {std::unique_lock lock(gate_mutex);check(gate_cv.wait_for(lock,3s,[]{return entered;}),"writer entered deliberately stalled fsync");}
        const auto start=std::chrono::steady_clock::now();
        auto lookup=std::async(std::launch::async,[&]{return io.has_saved(region,saved)&&io.has_saved(region,queued)&&!io.has_saved(region,absent)&&io.confirm_unsaved(region,absent)&&!io.confirm_unsaved(region,saved);});
        const bool nonblocking=lookup.wait_for(250ms)==std::future_status::ready;
        const double wait_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        check(nonblocking,"membership finishes while fsync is held");
        std::cout<<"PROBE_WAIT_MS "<<wait_ms<<" (250ms censor if blocked)\n";
        {std::lock_guard lock(gate_mutex);released=true;}gate_cv.notify_all();
        check(lookup.get(),"saved/pending/absent results correct");
        check(io.drain(),"writer completes once released");
        check(io.has_saved(region,queued)&&!io.confirm_unsaved(region,queued),"pending-to-index handoff preserves ownership");
        Chunk_Block_Grid loaded;check(region->read(queued,loaded)&&loaded.get_meta(1,2,3)==9,"durable payload and metadata intact");
        // Exercise concurrent inserts (including unordered_map rehash) and readers.
        std::atomic<bool> done=false,bad=false;
        auto reader=std::thread([&]{while(!done.load()){if(!io.has_saved(region,saved)||!io.confirm_unsaved(region,absent))bad=true;}});
        std::vector<Region_File::Key> keys;std::vector<const Chunk_Block_Grid*> blocks;
        for(int i=0;i<512;++i){keys.push_back({i+100,0,0});blocks.push_back(&grid);}
        const bool written=region->write_batch(keys,blocks);done=true;reader.join();
        check(written&&!bad,"concurrent readers survive inserts and rehash");
        bool all=true;for(const auto& k:keys)all &= io.has_saved(region,k);check(all,"all inserted keys visible");
    }
    {
        const auto path=dir/"broken.region";{std::ofstream f(path);f<<"bad";}
        auto region=std::make_shared<Region_File>(path);Chunk_IO io(2);
        check(io.has_saved(region,absent)&&!io.confirm_unsaved(region,absent),"corruption/unknown never means safe generation");
        check(!region->contains(saved)&&!io.confirm_unsaved(region,absent),"failed open does not publish absence");
    }
    fs::remove_all(dir);std::cout<<"RESULT "<<total-fail<<"/"<<total<<" passed\n";return fail?1:0;
}
