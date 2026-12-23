// Native integration fixture. Link with --wrap=fsync, as in durability probes.
// The gates suspend the real region writer before its durable completion,
// making queued and transferred-to-batch cases deterministic, without sleeps
// as correctness conditions or private test access.
#include "world/storage/Chunk_IO.h"
#include "world/storage/World_Checkpoint.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <algorithm>
#include <cstdio>
#include <vector>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string_view>
#include <thread>
#include <unistd.h>
using namespace std::chrono_literals;
namespace fs=std::filesystem;
struct Gate {
    std::mutex m;
    std::condition_variable cv;
    bool armed=false,hit=false,release=false;
    void arm(){std::lock_guard lock(m);armed=true;hit=false;release=false;}
    bool wait_hit(){std::unique_lock lock(m);return cv.wait_for(lock,5s,[&]{return hit;});}
    void open(){std::lock_guard lock(m);release=true;armed=false;cv.notify_all();}
    void intercept(){
        std::unique_lock lock(m);
        if(!armed)return;
        armed=false;hit=true;cv.notify_all();
        cv.wait_for(lock,10s,[&]{return release;});
    }
};
Gate gateA,gateB,gateC;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    char path[4096],proc[64];
    std::snprintf(proc,sizeof(proc),"/proc/self/fd/%d",fd);
    const ssize_t n=::readlink(proc,path,sizeof(path));
    if(n>0){
        std::string_view name(path,size_t(n));
        if(name.ends_with("/a.region"))gateA.intercept();
        if(name.ends_with("/b.region"))gateB.intercept();
        if(name.ends_with("/c.region"))gateC.intercept();
    }
    return __real_fsync(fd);
}
int main(){
    (void)Atlas_Registry::get_instance().load_all("assets/atlases",false);
    (void)Block_Registry::get_instance();
    const auto root=(std::getenv("OPTICRAFT_QA_EXTFS")?fs::current_path():fs::temp_directory_path())/("oc-shed-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Clean{fs::path p;~Clean(){Region_File::forget_under(p);std::error_code e;fs::remove_all(p,e);}} clean{root};
    fs::create_directories(root);{std::ofstream(root/"world.json")<<"{}\n";}
    World_Checkpoint cp;if(!cp.open(root))return 2;
    const auto work=cp.working();
    auto a=Region_File::get(work/"a.region"),b=Region_File::get(work/"b.region"),c=Region_File::get(work/"c.region");
    Chunk_IO io(32);
    Chunk_Block_Grid original,edit;original.fill(Block_Types::Stone);original.set_meta(1,1,1,3);
    edit.fill(Block_Types::Dirt);edit.set_meta(1,1,1,9);
    using K=Region_File::Key;
    using Receipt=Chunk_IO::Live_Write_Receipt;
    using State=Chunk_IO::Live_Write_State;
    const K anchor{0,0,0};
    if(!a->write(anchor,original)||!b->write(anchor,original)||!c->write(anchor,original))return 3;
    int tests=0,pass=0;
    auto check=[&](bool ok,const char* name){++tests;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;};
    auto equal=[&](const auto& r,K k,Block_Types type,int meta){Chunk_Block_Grid x;return r->read(k,x)&&x.get(0,0,0)==type&&x.get_meta(1,1,1)==meta;};
    auto light=[](K k){
        auto halo=std::make_shared<Light_Save_Certificate::Halo>();
        halo->center={k.x,k.y,k.z};
        auto s=std::make_shared<Light_Save_Certificate::Snapshot>();s->halo=std::move(halo);return s;
    };
    const K blocker1{1,0,0},dropped{2,0,0},promoted{3,0,0},after{4,0,0};
    const auto req1=std::make_shared<Receipt>(),author=std::make_shared<Receipt>();
    const auto proof1=std::make_shared<Light_Save_Certificate::Receipt>();
    gateA.arm();
    check(io.enqueue_live_write(a,blocker1,edit,{},false,req1),"first required write accepted");
    check(gateA.wait_hit(),"first writer held in real fsync");
    check(io.enqueue_procedural_write(b,dropped,original),"queued reproducible cache accepted");
    check(io.enqueue_procedural_write(b,promoted,original),"queued candidate later promoted");
    check(io.enqueue_live_write(b,promoted,edit,{},false,author),"same-key author promotion accepted");
    check(io.enqueue_light_checkpoint(a,light(anchor),proof1),"queued optional proof accepted");
    {
        auto guard=io.pause_procedural_writes(true);
        check(proof1->channels.load()==0,"queued proof rejected, owner may retry");
        check(req1->state.load()==State::Pending&&author->state.load()==State::Pending,"mandatory receipts remain pending before fsync");
        check(!io.enqueue_procedural_write(c,after,original),"new optional admission denied");
        gateA.open();
        check(io.drain(),"background barrier drains mandatory stages");
        check(!b->contains(dropped),"queued procedural stage absent from disk");
        check(equal(b,promoted,Block_Types::Dirt,9)&&author->state.load()==State::Durable,"promoted authored edit is durable");
        check(equal(a,blocker1,Block_Types::Dirt,9)&&req1->state.load()==State::Durable,"in-flight required edit is durable");
        check(!io.enqueue_light_checkpoint(a,light(anchor)),"proof admission stays closed");
    }
    check(io.enqueue_procedural_write(c,after,original)&&io.drain()&&equal(c,after,Block_Types::Stone,3),"cache resumes after background scope");

    // Move optional work into the writer's own batch. Block its preceding
    // mandatory group in B, then establish capture; no mid-write cancellation.
    const K blocker2{5,0,0},blockerB{6,0,0},batched{7,0,0};
    const auto req2=std::make_shared<Receipt>(),reqB=std::make_shared<Receipt>();
    const auto proof2=std::make_shared<Light_Save_Certificate::Receipt>();
    gateA.arm();gateB.arm();
    check(io.enqueue_live_write(a,blocker2,edit,{},false,req2),"second first write accepted");
    check(gateA.wait_hit(),"second first batch held");
    check(io.enqueue_live_write(b,blockerB,edit,{},false,reqB),"next batch author accepted");
    check(io.enqueue_procedural_write(c,batched,original),"next batch cache accepted");
    check(io.enqueue_light_checkpoint(a,light(anchor),proof2),"next batch proof accepted");
    gateA.open();
    check(gateB.wait_hit(),"second batch author in real fsync before optional group");
    {
        auto guard=io.pause_procedural_writes(true);
        check(proof2->channels.load()==Light_Save_Certificate::pending,"transferred proof still owned by writer");
        gateB.open();
        check(io.drain(),"transferred batch drains author before capture");
        check(proof2->channels.load()==0,"not-started transferred proof rejected");
        check(!c->contains(batched),"not-started transferred cache skipped");
        check(req2->state.load()==State::Durable&&reqB->state.load()==State::Durable,"both mandatory writes durable");
        check(equal(b,blockerB,Block_Types::Dirt,9),"second batch authored content exact");
    }
    // A procedural group already in its real fsync is not interrupted.
    const K started{10,0,0};
    gateC.arm();
    check(io.enqueue_procedural_write(c,started,original),"already-started optional admitted");
    check(gateC.wait_hit(),"optional group entered fsync before background barrier");
    {
        auto guard=io.pause_procedural_writes(true);
        gateC.open();
        check(io.drain()&&equal(c,started,Block_Types::Stone,3),"already-started optional write completes normally");
    }
    // Default/manual guard preserves queued procedural writes.
    const K blocker3{8,0,0},manual{9,0,0};
    gateA.arm();
    check(io.enqueue_write(a,blocker3,edit),"manual case required accepted");
    check(gateA.wait_hit(),"manual case held in fsync");
    check(io.enqueue_procedural_write(c,manual,original),"manual case queued cache accepted");
    {
        auto guard=io.pause_procedural_writes();
        gateA.open();
        check(io.drain()&&equal(c,manual,Block_Types::Stone,3),"manual scope preserves earlier cache");
        check(Region_File::checkpoint_under(work,[&]{return cp.commit();}),"real checkpoint publication");
    }
    Region_File savedB(World_Checkpoint::metadata(root).parent_path()/"b.region"),savedC(World_Checkpoint::metadata(root).parent_path()/"c.region");
    check(equal(&savedB,promoted,Block_Types::Dirt,9)&&equal(&savedB,blockerB,Block_Types::Dirt,9),"reopened checkpoint retains both authored edits");
    check(!savedB.contains(dropped)&&!savedC.contains(batched)&&equal(&savedC,manual,Block_Types::Stone,3),"reopened checkpoint distinguishes background from manual");
    // Real queued batch cost, alternating modes to reduce order bias.
    // Each run blocks the same writer, then admits eight identical dense
    // procedural stage payloads at distinct keys before the guard.
    Chunk_Block_Grid dense;
    const Block_Types palette[]={Block_Types::Stone,Block_Types::Dirt,Block_Types::Sand,Block_Types::Gravel};
    for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        const uint32_t h=uint32_t(x)*73856093u^uint32_t(y)*19349663u^uint32_t(z)*83492791u;
        dense.set(x,y,z,palette[(h^(h>>9))&3]);if((h&15)==0)dense.set_meta(x,y,z,uint8_t(h>>16));
    }
    std::vector<double> kept, shed;
    for(int i=0;i<8;++i){
        const bool background=(i%4==1||i%4==2);
        gateA.arm();
        bool accepted=io.enqueue_write(a,{100+i,0,0},edit)&&gateA.wait_hit();
        for(int j=0;j<8;++j)accepted=io.enqueue_procedural_write(c,{200+i*8+j,0,0},dense)&&accepted;
        const auto start=std::chrono::steady_clock::now();
        {
            auto guard=io.pause_procedural_writes(background);
            gateA.open();
            accepted=io.drain()&&accepted;
        }
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        (background?shed:kept).push_back(ms);
        bool correct=accepted;
        for(int j=0;j<8;++j)correct=correct&&(c->contains({200+i*8+j,0,0})!=background);
        check(correct,background?"timed background: eight optional absent":"timed manual: eight optional durable");
        std::cout<<"DRAIN_BENCH background="<<background<<" ms="<<ms<<std::endl;
    }
    std::sort(kept.begin(),kept.end());std::sort(shed.begin(),shed.end());
    std::cout<<"DRAIN_MEDIAN keep_ms="<<(kept[1]+kept[2])/2<<" shed_ms="<<(shed[1]+shed[2])/2<<std::endl;
    std::cout<<pass<<"/"<<tests<<" checks\n";return pass!=tests;
}
