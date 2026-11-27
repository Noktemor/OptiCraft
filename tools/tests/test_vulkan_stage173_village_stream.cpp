#include "world/generation/Gpu_Village_Streaming_Queue.h"
#include <cassert>
#include <climits>
#include <iostream>
#include <set>
int main(){
    Gpu_Village_Streaming_Queue q;
    assert(q.note_column(0,0));
    for(int x=0;x<10;++x)for(int z=0;z<10;++z)assert(!q.note_column(x,z));
    assert(q.pending()==1);
    int submissions=0;
    for(int n=0;n<300;++n){
        assert(!q.pump(true,true,true,63,123,63,[&](auto){++submissions;return true;}));
    }
    assert(!submissions);
    for(int n=0;n<10;++n)assert(!q.pump(false,true,true,128,123,63,[&](auto){++submissions;return true;}));
    assert(!submissions);
    assert(!q.pump(true,false,true,128,123,63,[&](auto){++submissions;return true;}));
    assert(!q.pump(true,true,false,128,123,63,[&](auto){++submissions;return true;}));
    assert(!q.pump(true,true,true,128,123,63,[&](auto){++submissions;return false;}));
    assert(q.pending()==1&&!q.in_flight());
    // Backpressure must not consume the job. The next allowed poll may start it.
    for(int n=0;n<63;++n)q.pump(true,true,true,128,123,63,[&](auto){++submissions;return false;});
    auto capture=[&](Gpu_Village_Sites::Cell cell){
        assert(cell.cell_x==0&&cell.cell_z==0&&cell.seed==123&&cell.sea_level==63);
        ++submissions;return true;
    };
    for(int n=0;n<65&&!q.in_flight();++n)q.pump(true,true,true,128,123,63,capture);
    assert(q.in_flight()&&q.pending()==0);
    assert(!q.pump(true,true,true,128,123,63,capture));
    assert(q.completed(true,1));assert(!q.completed(true,1));
    assert(q.stats().submitted==1&&q.stats().accepted==1);
    assert(q.note_column(-1,-1)); // (-1,-1) != (0,0), mathematical floor
    for(int n=0;n<100&&!q.in_flight();++n)q.pump(true,true,true,128,3,63,[](auto){return true;});
    assert(q.in_flight());assert(q.completed(false,0)&&q.stats().failed==1);
    // High-throughput flight: no unbounded queue or seen set growth.
    std::set<std::pair<int,int>> distinct;
    for(int i=-8000;i<8000;++i){
        q.note_column(i*10,i*11);
        assert(q.pending()<=q.maximum_pending);
        assert(q.remembered()<=q.maximum_remembered);
    }
    assert(q.stats().discarded>0);
    q.reset();assert(!q.in_flight()&&q.pending()==0&&q.stats().submitted==0);
    assert(q.note_column(0,0));
    // Extreme coordinates must not overflow 32-bit products on the CPU.
    q.note_column(INT_MAX,INT_MIN);
    // Stage191: missing witnessed chunks are not permanent head-of-line
    // blockers. Temporary Vulkan Busy must never consume or discard work.
    q.reset();
    assert(q.note_column(0,0)&&q.note_column(10,0));
    int missingTries=0;
    for(int frame=0;frame<1500 && q.pending()==2;++frame){
        q.pump(true,true,true,128,123,63,[&](auto cell){
            assert(cell.cell_x==0);
            ++missingTries;
            return Gpu_Village_Streaming_Queue::SubmitResult::MissingWitness;
        });
    }
    assert(missingTries==int(Gpu_Village_Streaming_Queue::missing_witness_retries));
    assert(q.pending()==1&&!q.in_flight()&&q.stats().discarded==1);
    int busyTries=0;
    for(int frame=0;frame<3500;++frame){
        q.pump(true,true,true,128,123,63,[&](auto cell){
            assert(cell.cell_x==1);
            ++busyTries;
            return Gpu_Village_Streaming_Queue::SubmitResult::Busy;
        });
    }
    assert(busyTries>int(Gpu_Village_Streaming_Queue::missing_witness_retries));
    assert(q.pending()==1&&!q.stats().submitted&&!q.stats().failed);
    for(int frame=0;frame<70 && !q.in_flight();++frame)
        q.pump(true,true,true,128,123,63,[](auto){
            return Gpu_Village_Streaming_Queue::SubmitResult::Submitted;
        });
    assert(q.in_flight()&&q.pending()==0&&q.stats().submitted==1);
    assert(q.completed(true,1));
    std::cout<<"Stage173/191: bounded streaming queue, missing-witness FIFO recovery and true backpressure PASS\n";
}
