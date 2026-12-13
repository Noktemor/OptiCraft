#include "hud/Minimap_Gpu_Inbox.h"
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
using Inbox=Minimap_Gpu_Inbox;
using Key=Inbox::Key;
using Cells=Inbox::Cells;
int main(){
    int passed=0,total=0;
    auto check=[&](bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
    Inbox q; Cells out{};out.fill(999);
    auto produce=[](const Key& k,Cells& c){c.fill(uint32_t(k.x+1000));return true;};
    Key a{1,2,3,44,false}, b{1,2,3,44,true}, c{1,2,3,45,true}, d{2,2,3,0,false};
    check(!q.request(a,out)&&out[0]==999,"request never fabricates data");
    check(!q.request({1,2,3,0,false},out),"surface key ignores height");
    int calls=0;check(q.service([&](auto k,auto& o){++calls;return produce(k,o);})==1&&calls==1,"coalesce duplicate requests");
    check(q.request(a,out)&&out[0]==1002&&out[63]==1002,"complete payload consumed");
    check(!q.request(a,out),"ready consumed once and refresh queued");
    q.reset();q.request(a,out);q.request(b,out);q.request(c,out);q.request(d,out);
    q.service([](const Key& k,Cells& o){o.fill(uint32_t(k.dimension*1000+k.y+(k.cave?100:0)));return true;});
    check(q.request(a,out)&&out[0]==1000&&q.request(b,out)&&out[0]==1144&&q.request(c,out)&&out[0]==1145&&q.request(d,out)&&out[0]==2000,"dimension cave mode and band distinct");
    q.reset();q.request(a,out);check(q.service([](auto,auto&){return false;})==1&&!q.request(a,out),"not ready is retriable");
    check(q.service(produce)==1&&q.request(a,out),"retry succeeds");
    q.reset();q.request(a,out);bool threw=false;try{q.service([](auto,auto&)->bool{throw std::runtime_error("fault");});}catch(const std::runtime_error&){threw=true;}
    check(threw&&!q.request(a,out)&&q.service(produce)==1,"exception releases in-flight entry");
    q.reset();for(int i=0;i<10;++i)q.request({0,i,0,0,false},out);
    int expected=0;bool ordered=true;auto order=[&](auto k,auto& o){ordered&=k.x==expected++;return produce(k,o);};
    check(q.service(order,999)==Inbox::per_frame&&expected==6,"frame budget clamps");
    check(q.service(order)==4&&ordered,"FIFO order");
    q.reset();for(int i=0;i<17*17;++i){q.request({0,i,0,0,false},out);q.service(produce);}
    bool sweep=true;for(int i=0;i<17*17;++i){sweep&=q.request({0,i,0,0,false},out)&&out[0]==uint32_t(i+1000);q.service(produce);}
    check(sweep,"all 289 maximum zoom keys survive a scan cycle");
    q.reset();for(int i=0;i<int(Inbox::capacity);++i)q.request({0,i,0,0,false},out);
    q.request({0,900,0,0,false},out);int n=0;while(auto k=q.service(produce))n+=k;
    check(n==int(Inbox::capacity),"bounded pending queue");
    q.request({0,900,0,0,false},out);q.service(produce);check(q.request({0,900,0,0,false},out)&&out[0]==1900,"ready eviction admits new key");
    q.reset();check(!q.request(a,out),"reset drops ready and pending");
    std::promise<void> entered,release;auto started=entered.get_future();auto released=release.get_future();
    std::thread graphics([&]{q.service([&](auto,auto& o){entered.set_value();released.wait();o.fill(777);return true;},1);});
    started.wait();auto reset=std::async(std::launch::async,[&]{q.reset();Cells unused{};q.request(a,unused);});
    bool nonblocking=reset.wait_for(std::chrono::seconds(1))==std::future_status::ready;
    release.set_value();graphics.join();reset.get();
    check(nonblocking,"reset and request do not wait for GPU callback");
    check(!q.request(a,out)&&q.service(produce)==1&&q.request(a,out)&&out[0]==1002,"late old-world response rejected even for same key");
    q.reset();std::atomic<bool> done=false;std::atomic<int> services=0;
    std::thread reader([&]{while(!done.load()){services+=int(q.service(produce));std::this_thread::yield();}});
    bool consistent=true;for(int i=0;i<20000;++i){Key k{0,i%100,0,0,false};while(!q.request(k,out))std::this_thread::yield();for(auto v:out)consistent&=v==uint32_t(k.x+1000);}
    done=true;reader.join();check(consistent&&services>=20000,"20000 concurrent responses consistent");
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
