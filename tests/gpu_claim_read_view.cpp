#include "world/chunks/Gpu_Claim_Read_View.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

using OptiCraft::Gpu_Claim_Read_View;
static int checks=0;
static void check(bool ok,const char* what){
    ++checks;
    if(!ok)throw std::runtime_error(what);
}
int main(int argc,char** argv){
    try {
        Gpu_Claim_Read_View v(17);
        check(!v.current(1,2,3,0,17),"zero claim");
        check(!v.current(1,2,3,42,0),"zero generation");
        check(!v.current(1,2,3,42,17),"absent");
        check(!v.grant(1,2,3,0,17),"reject zero claim");
        check(!v.grant(1,2,3,42,16),"reject past generation");
        check(!v.grant(1,2,3,42,18),"reject future generation");
        check(v.grant(1,2,3,42,17),"grant");
        check(v.current(1,2,3,42,17),"read grant");
        check(!v.current(1,2,3,41,17),"reject stale ticket");
        check(!v.current(1,2,4,42,17),"reject nearby position");
        check(!v.current(1,2,3,42,16),"reject prior generation");
        check(!v.grant(1,2,3,43,17),"do not overwrite existing claim");
        check(!v.revoke(1,2,3,41),"stale revoke must be ignored");
        check(v.current(1,2,3,42,17),"stale revoke did not modify");
        check(v.revoke(1,2,3,42),"revoke");
        check(!v.current(1,2,3,42,17),"revoke is visible");
        check(!v.revoke(1,2,3,42),"idempotent revoke");
        check(v.grant(1,2,3,43,17),"replacement grant");
        check(!v.revoke(1,2,3,42),"old request cannot revoke replacement");
        check(v.current(1,2,3,43,17),"replacement persists");
        check(v.grant(-15,-7,-2048,55,17),"negative coordinate grant");
        check(v.current(-15,-7,-2048,55,17),"negative coordinate read");
        check(!v.current(-15,-7,2048,55,17),"coordinate sign must matter");
        check(v.size()==2,"size after grants");
        auto retained=std::make_shared<Gpu_Claim_Read_View>(97);
        check(retained->grant(0,0,0,101,97),"retained snapshot grant");
        std::shared_ptr<const Gpu_Claim_Read_View> reader=retained;
        retained.reset();
        check(reader->current(0,0,0,101,97),"reader handle owns its lifetime");
        v.begin_generation(18);
        check(!v.current(1,2,3,43,17),"old generation invalidated");
        check(!v.current(-15,-7,-2048,55,17),"all old positions invalidated");
        check(v.size()==0,"all old claims cleared");
        check(!v.grant(1,2,3,43,17),"cannot publish to old generation");
        check(v.grant(1,2,3,43,18),"new generation can reuse position");
        check(!v.current(1,2,3,43,17),"same serial cannot cross generation");
        check(v.current(1,2,3,43,18),"new generation is visible");

        // One owner writer and eight GPU readers, including a generation switch.
        auto live=std::make_shared<Gpu_Claim_Read_View>(102);
        const int n=argc>1?30000:2000;
        std::atomic<bool> running{true};
        std::atomic<int> bad{0};
        std::atomic<uint64_t> reads{0};
        std::vector<std::thread> readers;
        for(int t=0;t<8;++t)readers.emplace_back([&,t]{
            std::minstd_rand rng(37+t*1337);
            while(running.load(std::memory_order_acquire)){
                int i=int(rng()%2048);
                // For all i in the stress loop, only (i, -i, i%31)
                // and the *matching* ticket are ever valid in either epoch.
                bool impossible=live->current(i,-i,i%31,100000+uint64_t(i)+1,102) ||
                    live->current(i,-i,i%31,200000+uint64_t(i)+1,103);
                if(impossible)bad.fetch_add(1,std::memory_order_relaxed);
                (void)live->current(i,-i,i%31,100000+uint64_t(i),102);
                (void)live->current(i,-i,i%31,200000+uint64_t(i),103);
                reads.fetch_add(1,std::memory_order_relaxed);
            }
        });
        for(int i=0;i<n;++i){
            int j=i%2048;
            uint64_t claim=100000+uint64_t(j);
            if(!live->grant(j,-j,j%31,claim,102)){
                ++bad;break;
            }
            if(!live->revoke(j,-j,j%31,claim)){
                ++bad;break;
            }
        }
        live->begin_generation(103);
        for(int i=0;i<2048;++i)
            if(!live->grant(i,-i,i%31,200000+uint64_t(i),103))++bad;
        running.store(false,std::memory_order_release);
        for(auto& t:readers)t.join();
        check(bad.load()==0,"concurrent readers never observe forged tickets");
        check(live->size()==2048,"all new generation claims remain");
        check(!live->current(2,-2,2,100002,102),"old generation fenced after concurrent workload");
        check(live->current(2,-2,2,200002,103),"new generation remains readable");
        for(int i=0;i<2048;++i)check(live->revoke(i,-i,i%31,200000+uint64_t(i)),"final retire");
        check(live->size()==0,"final index empty");
        std::cout<<"PASS "<<checks<<"/"<<checks<<" checks, stress_iterations="<<n
                 <<" reader_probes="<<reads.load()<<"\n";
    } catch(const std::exception& e){
        std::cerr<<"FAIL at check "<<checks<<": "<<e.what()<<"\n";
        return 1;
    }
}
