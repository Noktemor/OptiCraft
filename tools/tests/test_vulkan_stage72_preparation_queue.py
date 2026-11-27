#!/usr/bin/env python3
"""Exercise production queue with real worker thread, deterministic generator and
owner-thread manager stubs. No Vulkan or actual terrain generation is implied."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
stub=r'''
#pragma once
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
struct Position {int x=0,y=0,z=0;bool operator==(const Position&)const=default;};
using Dimension_Id=uint32_t;
class World_Generator {
public:
    const std::thread::id owner=std::this_thread::get_id();
    mutable std::mutex mutex;
    mutable std::condition_variable cv;
    mutable bool blocked=true;
    mutable unsigned entered=0;
    mutable unsigned batches=0;
    mutable bool reject_batch=false;
    uint32_t epoch=1;
    Dimension_Id get_dimension_id()const{return 4;}
    bool owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity& id)const{
        assert(std::this_thread::get_id()==owner);
        return id.world==this&&id.epoch==epoch&&id.dimension==4;
    }
    bool prepare_owned_gpu_input(int x,int y,int z,Gpu_Owned_Worldgen_Input& result,bool=false)const{
        assert(std::this_thread::get_id()!=owner);
        {std::unique_lock lock(mutex);++entered;cv.notify_all();cv.wait(lock,[&]{return !blocked;});}
        if(x==-1)return false;
        if(x==-2)throw std::runtime_error("preparation error");
        result.identity_={this,epoch,17,4,0,"classic"};
        result.x_=x==-3?0:x;result.y_=y;result.z_=z;
        result.region_.data={uint32_t(x),uint32_t(y),uint32_t(z)};
        return true;
    }
    bool prepare_owned_gpu_column(int x,int z,const std::vector<int>& ys,std::vector<Gpu_Owned_Worldgen_Input>& result,bool strict=false)const{
        assert(std::this_thread::get_id()!=owner);++batches;
        if(reject_batch)return false;
        for(int y:ys){Gpu_Owned_Worldgen_Input level;if(!prepare_owned_gpu_input(x,y,z,level,strict))return false;result.push_back(std::move(level));}
        return true;
    }
    void gate(bool value)const{std::lock_guard lock(mutex);blocked=value;cv.notify_all();}
    void wait_entered(unsigned n)const{
        std::unique_lock lock(mutex);assert(cv.wait_for(lock,std::chrono::seconds(5),[&]{return entered>=n;}));
    }
};
class Chunk_Manager {
public:
    struct Gpu_Generation_Request {Position position;Dimension_Id dimension;uint64_t claim,generation;};
    const std::thread::id owner=std::this_thread::get_id();
    const World_Generator* generator;
    std::unordered_map<uint64_t,Position> claims;
    unsigned cancellations=0;
    const World_Generator* world_generator()const{assert(std::this_thread::get_id()==owner);return generator;}
    bool gpu_chunk_claim_current(const Position& p,uint64_t c)const{
        assert(std::this_thread::get_id()==owner);auto it=claims.find(c);return it!=claims.end()&&it->second==p;
    }
    bool cancel_gpu_chunk_claim(const Position& p,uint64_t c){
        assert(std::this_thread::get_id()==owner);if(!gpu_chunk_claim_current(p,c))return false;
        claims.erase(c);++cancellations;return true;
    }
};
'''
main=r'''
#include "world/generation/OwnedWorldgenPreparationQueue.h"
#include <iostream>
using Queue=OptiCraft::Vulkan::OwnedWorldgenPreparationQueue;
using Poll=Queue::Poll;
using namespace std::chrono_literals;
template<class F>void until(F f){auto deadline=std::chrono::steady_clock::now()+5s;while(!f()){
    assert(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(1ms);}}
int main(){
    World_Generator gen,other;Chunk_Manager manager{std::this_thread::get_id(),&gen,{},0};
    Queue q(manager,gen);Queue::Prepared output{};
    auto request=[&](uint64_t c,int x){Queue::Request r{{x,2,-7},4,c,42};manager.claims[c]=r.position;return r;};
    auto next=[&]{Poll p=Poll::Idle;until([&]{p=q.poll(output);return p==Poll::Ready||p==Poll::Rejected;});return p;};
    auto consume=[&](uint64_t c,int x){assert(next()==Poll::Ready);assert(output.request.claim==c&&output.request.generation==42);
        assert(output.input->x()==x&&output.input->y()==2&&output.input->z()==-7);
        assert(output.input->region().data[0]==uint32_t(x));assert(manager.claims.contains(c));
        assert(q.poll(output)==Poll::OutputBusy);manager.cancel_gpu_chunk_claim(output.request.position,c);output={};};
    assert(q.poll(output)==Poll::Idle);
    assert(!q.try_enqueue({{1,2,3},4,0,1}));assert(!q.try_enqueue({{1,2,3},5,1,1}));
    assert(q.try_enqueue(request(1,1)));gen.wait_entered(1);
    for(unsigned i=2;i<=8;++i)assert(q.try_enqueue(request(i,i)));
    assert(q.stats().queued==7&&q.stats().running==1);
    assert(!q.try_enqueue(request(9,9)));assert(manager.claims.contains(9));manager.claims.erase(9);
    assert(!q.try_enqueue({{100,2,-7},4,2,42}));assert(!q.try_enqueue({{2,2,-7},4,100,42}));
    assert(q.poll(output)==Poll::Pending);
    assert(q.cancel(2)&&!q.cancel(2));assert(!manager.claims.contains(2));
    assert(q.try_enqueue(request(10,10)));
    assert(q.cancel(1));assert(q.stats().draining==1&&!manager.claims.contains(1));
    assert(!q.try_enqueue({{1,2,-7},4,11,42})); // running address cannot be reused
    gen.gate(false);
    for(unsigned i=3;i<=8;++i)consume(i,i);
    consume(10,10);assert(q.poll(output)==Poll::Idle);
    assert(manager.claims.empty());
    // Refusal, thrown exception and malformed output are all terminal fallback.
    for(int x:{-1,-2,-3})assert(q.try_enqueue(request(100+x,x)));
    for(int x:{-1,-2,-3}){assert(next()==Poll::Rejected);assert(!output.input&&!manager.claims.contains(100+x));}
    // Completed old claim cannot consume a replacement at the same position.
    assert(q.try_enqueue(request(101,11)));until([&]{return q.stats().ready==1;});
    manager.claims.erase(101);request(102,11);assert(next()==Poll::Rejected);assert(manager.claims.contains(102));
    assert(q.try_enqueue({{11,2,-7},4,102,42}));consume(102,11);
    // Stale ready and running work are pruned; a new world remains untouched.
    assert(q.try_enqueue(request(103,12)));until([&]{return q.stats().ready==1;});
    gen.gate(true);unsigned entered;{std::lock_guard lock(gen.mutex);entered=gen.entered;}
    assert(q.try_enqueue(request(104,13)));gen.wait_entered(entered+1);
    assert(q.try_enqueue(request(105,14)));manager.generator=&other;
    assert(q.prune_stale()==3);assert(q.stats().draining==1&&manager.claims.empty());
    gen.gate(false);until([&]{return q.poll(output)==Poll::Idle;});manager.generator=&gen;
    // Configuration change only after no worker accesses the generator.
    assert(q.try_enqueue(request(106,15)));until([&]{return q.stats().ready==1;});
    ++gen.epoch;assert(next()==Poll::Rejected);assert(manager.claims.empty());
    // Repeated producer/consumer handoff with bounded backpressure.
    for(unsigned base=200;base<456;base+=8){
        for(unsigned i=base;i<base+8;++i)assert(q.try_enqueue(request(i,int(i))));
        for(unsigned i=base;i<base+8;++i)consume(i,int(i));
    }
    // Stage82: batch already queued levels behind a blocked unrelated job.
    gen.gate(true);{std::lock_guard lock(gen.mutex);entered=gen.entered;}
    assert(q.try_enqueue(request(460,20)));gen.wait_entered(entered+1);
    auto level=[&](uint64_t c,int y){Queue::Request r{{30,y,-7},4,c,42};manager.claims[c]=r.position;return r;};
    assert(q.try_enqueue(level(461,3)));assert(q.try_enqueue(level(462,4)));assert(q.try_enqueue(level(463,5)));
    gen.gate(false);consume(460,20);for(uint64_t c=461;c<=463;++c){assert(next()==Poll::Ready);assert(output.request.claim==c&&output.input->y()==int(c-458));manager.cancel_gpu_chunk_claim(output.request.position,c);output={};}
    assert(gen.batches==1);assert(manager.claims.empty());
    // Rejected batch falls back independently, preserving both claims.
    gen.reject_batch=true;gen.gate(true);{std::lock_guard lock(gen.mutex);entered=gen.entered;}
    assert(q.try_enqueue(request(470,20)));gen.wait_entered(entered+1);
    assert(q.try_enqueue(level(471,3)));assert(q.try_enqueue(level(472,4)));
    gen.gate(false);consume(470,20);for(uint64_t c=471;c<=472;++c){assert(next()==Poll::Ready);assert(output.request.claim==c);manager.cancel_gpu_chunk_claim(output.request.position,c);output={};}
    assert(gen.batches==2);assert(manager.claims.empty());
    gen.reject_batch=false;gen.gate(true);{std::lock_guard lock(gen.mutex);entered=gen.entered;}
    assert(q.try_enqueue(request(480,20)));gen.wait_entered(entered+1);
    assert(q.try_enqueue(level(481,3)));assert(q.try_enqueue(level(482,4)));assert(q.try_enqueue(level(483,5)));
    assert(q.try_enqueue(request(484,21)));gen.gate(false);consume(480,20);
    until([&]{return q.stats().ready==4;});manager.claims.erase(482);
    std::vector<Queue::Prepared> column;
    assert(q.poll_column(column)==Poll::Ready&&column.size()==2&&column[0].request.claim==481&&column[1].request.claim==483);
    assert(q.poll_column(column)==Poll::OutputBusy);
    for(auto& e:column)manager.cancel_gpu_chunk_claim(e.request.position,e.request.claim);
    column.clear();assert(q.poll_column(column)==Poll::Ready&&column.size()==1&&column[0].request.claim==484);
    manager.cancel_gpu_chunk_claim(column[0].request.position,484);column.clear();assert(q.poll_column(column)==Poll::Idle);
    // Shutdown joins an in-flight preparation and cancels ready/queued claims.
    assert(q.try_enqueue(request(500,20)));until([&]{return q.stats().ready==1;});
    gen.gate(true);{std::lock_guard lock(gen.mutex);entered=gen.entered;}
    assert(q.try_enqueue(request(501,21)));gen.wait_entered(entered+1);
    assert(q.try_enqueue(request(502,22)));
    std::thread release([&]{std::this_thread::sleep_for(20ms);gen.gate(false);});
    q.shutdown();release.join();q.shutdown();assert(manager.claims.empty());
    assert(!q.try_enqueue({{23,2,-7},4,503,42}));assert(q.poll(output)==Poll::Idle);
    std::cout<<"Stage72: bounded FIFO, 256 handoffs, owner-thread claim checks, rejection, stale world, cancellation/drain, shutdown PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    q=p/'world/chunks/Chunk_Manager.h';q.parent.mkdir(parents=True);q.write_text(stub)
    q=p/'world/blocks/Block_Types.h';q.parent.mkdir(parents=True);q.write_text('#pragma once\n#include <cstdint>\nusing Block_ID=uint16_t;enum class Block_Types:Block_ID {Air,Water,Stone,Sand,Mantle_Stone,Count};\n')
    (p/'test.cpp').write_text(main)
    subprocess.run(['g++','-std=c++20','-O2','-Wall','-Wextra','-Werror','-pthread','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True,timeout=30)
