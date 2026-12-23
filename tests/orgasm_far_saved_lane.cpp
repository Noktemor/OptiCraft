#include "world/chunks/Orgasm_Far_Saved.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
int main(){
    Far_Saved_Lane lane;std::atomic<int> starts{0};std::atomic<int> mode{0};
    const auto build=[&](std::stop_token stop)->std::shared_ptr<const Far_Saved_Frame>{
        ++starts;if(stop.stop_requested()||mode.load()==1)return {};
        auto frame=std::make_shared<Far_Saved_Frame>();
        if(mode.load()!=2){frame->records.push_back({0,0,0,1,2,3,uint32_t(mode.load()==3?5:4)});frame->records.push_back({1,0,0,2,2,3,4});frame->boxes=2;}
        return frame;
    };
    auto now=Clock::now();const auto wait=[&](auto pred,auto t,int x,int z,uint64_t epoch,bool fresh){
        for(int i=0;i<1000;++i){lane.update(x,z,2,epoch,fresh,t,build);if(pred())return;std::this_thread::sleep_for(1ms);}
        assert(false);
    };
    wait([&]{return bool(lane.snapshot());},now,0,0,1,true);
    auto initial=lane.snapshot();initial->visibleRecords.store(3);initial->storageRecords=3;assert(starts==1);
    lane.update(0,0,2,1,true,now+2s,build);assert(starts==1&&lane.snapshot()==initial);
    mode=1;lane.update(0,0,2,2,true,now+3s,build);
    wait([&]{return starts>=2;},now+3s,0,0,2,true);
    // A failed/busy refresh keeps prior valid image, then retries rather
    // than permanently blocking on the same authored epoch.
    for(int i=0;i<10;++i){lane.update(0,0,2,2,true,now+3s,build);std::this_thread::sleep_for(1ms);}
    assert(lane.snapshot()==initial&&initial->visibleRecords.load());
    mode=3;wait([&]{return lane.snapshot()!=initial;},now+5s,0,0,2,true);
    auto next=lane.snapshot();assert(starts==3&&!initial->visibleRecords.load());next->visibleRecords.store(2);next->storageRecords=3;
    assert(!next->has_record(2,0,0,0)&&next->has_record(2,1,0,0));
    lane.update(12,0,2,3,false,now+9s,build);assert(starts==3&&lane.snapshot()==next);
    mode=2;wait([&]{return lane.snapshot()!=next;},now+10s,12,0,3,true);
    auto empty=lane.snapshot();assert(starts==4&&empty->records.empty()&&!next->visibleRecords.load());
    lane.update(12,0,2,3,true,now+13s,build);assert(starts==4);
    mode=0;wait([&]{return lane.snapshot()!=empty;},now+19s,12,0,3,true);
    assert(starts==5&&!empty->visibleRecords.load());
    auto same=lane.snapshot();same->visibleRecords.store(3);same->storageRecords=3;
    wait([&]{return starts>=6;},now+21s,12,0,4,true);
    for(int i=0;i<10;++i){lane.update(12,0,2,4,true,now+21s,build);std::this_thread::sleep_for(1ms);}
    assert(starts==6&&lane.snapshot()==same&&same->visibleRecords.load()==3);
    // An independently invalid bit retries before the ordinary 8-second
    // poll, without movement or a second authored admission.
    same->visibleRecords.store(2);
    // Only a live exclusion: full storage identity still matches. Do not
    // re-read the region during the short interval.
    lane.update(12,0,2,4,true,now+23s,build);
    assert(starts==6&&lane.snapshot()==same);
    same->storageRecords=2;
    wait([&]{return starts>=7;},now+24s,12,0,4,true);
    for(int i=0;i<10;++i){lane.update(12,0,2,4,true,now+24s,build);std::this_thread::sleep_for(1ms);}
    assert(starts==7&&lane.snapshot()==same&&same->visibleRecords.load()==2);
    assert(visual_record_mask(0)==0&&visual_record_mask(1)==1&&visual_record_mask(64)==UINT64_MAX);
    std::cout<<"SAVED LANE initial, same, busy retry, authored refresh, motion freeze, empty replacement, periodic refresh, identical proof reuse PASS\n";
}
