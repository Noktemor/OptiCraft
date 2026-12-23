#include "world/storage/Chunk_IO.h"
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>
using namespace std::chrono_literals;
namespace fs=std::filesystem;
std::atomic<bool> fail_flush=false;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(fail_flush){errno=EIO;return -1;}return __real_fsync(fd);}
int main(){
    const auto root=fs::current_path()/("receipt-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{fs::path p;~Cleanup(){Region_File::forget_under(p);std::error_code e;fs::remove_all(p,e);}}cleanup{root};
    fs::create_directories(root);
    auto region=Region_File::get(root/"world.region");
    Chunk_IO io(16);
    using State=Chunk_IO::Live_Write_State;
    using Receipt=Chunk_IO::Live_Write_Receipt;
    Chunk_Block_Grid grid;grid.fill(Block_Types::Stone);
    const Region_File::Key key{0,0,0};
    std::vector<std::shared_ptr<Receipt>> receipts;
    for(int i=0;i<200;++i){
        grid.set_meta(1,2,3,uint8_t(i));
        auto r=std::make_shared<Receipt>();
        while(!io.enqueue_live_write(region,key,grid,{},true,r))std::this_thread::sleep_for(1ms);
        receipts.push_back(r);
    }
    if(!io.drain())return 2;
    size_t superseded=0,durable=0;
    for(auto& r:receipts){
        if(r->state==State::Superseded)++superseded;
        else if(r->state==State::Durable)++durable;
        else return 3;
    }
    if(receipts.back()->state!=State::Durable)return 4;
    Chunk_Block_Grid read;
    if(!region->read(key,read)||read.get_meta(1,2,3)!=199)return 5;
    // Create failure after the region is open. An accepted dirty write must
    // remain pending through a failed drain and only ack after a durable retry.
    const Region_File::Key other{1,0,0};
    auto retry=std::make_shared<Receipt>();grid.set_meta(1,2,3,77);
    fail_flush=true;
    while(!io.enqueue_live_write(region,other,grid,{},true,retry))std::this_thread::sleep_for(1ms);
    if(io.drain()||retry->state!=State::Pending)return 6;
    if(io.enqueue_procedural_write(region,other,grid))return 7;
    fail_flush=false;
    if(!io.drain()||retry->state!=State::Durable||!region->read(other,read)||read.get_meta(1,2,3)!=77)return 8;
    std::cout<<"LIVE_RECEIPTS durable="<<durable<<" superseded="<<superseded<<" pending=0 latest=199; injected flush failure pending, retry77 durable, procedural denied\n";
}
