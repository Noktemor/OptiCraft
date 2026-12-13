#include "world/chunks/Gpu_World_Window_View.h"
#include "world/chunks/Gpu_World_Distances.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
using Gpu_World_Streaming::Window;
constexpr int invalid=std::numeric_limits<int>::min();
// Reproduce the pre-fix getter without running a C++ data race (undefined behavior).
struct Fixture {
    Window live{invalid,0,invalid,20,4,6};
#ifndef OC_WINDOW_BASELINE
    OptiCraft::Gpu_World_Window_View view;
#endif
    void publish(Window w,bool settings=false){live=w;
#ifndef OC_WINDOW_BASELINE
        if(settings)view.publish_settings(live);else view.publish(live);
#endif
    }
    Window read()const{
#ifdef OC_WINDOW_BASELINE
        return live;
#else
        return view.read();
#endif
    }
};
static bool eq(Window a,Window b){return a.x==b.x&&a.y==b.y&&a.z==b.z&&a.render_radius==b.render_radius&&a.vertical_half==b.vertical_half&&a.cpu_radius==b.cpu_radius;}
int main(){int pass=0,total=0;auto check=[&](bool v,const char* name){++total;pass+=v;std::cout<<(v?"PASS ":"FAIL ")<<name<<'\n';};
    Fixture f;
    f.publish({invalid,0,invalid,20,4,6});
    check(eq(f.read(),{invalid,0,invalid,20,4,6}),"initial settings before player position");
    f.publish({-20,3,42,20,4,6});
    check(eq(f.read(),f.live),"initial negative/positive coordinates");
    f.publish({invalid,3,invalid,25,4,6},true);
    check(eq(f.read(),{-20,3,42,25,4,6}),"radius change does not publish rescan sentinel");
    f.publish({invalid,3,invalid,25,8,6},true);
    check(eq(f.read(),{-20,3,42,25,8,6}),"vertical change retains real center");
    f.publish({invalid,3,invalid,25,8,10},true);
    check(eq(f.read(),{-20,3,42,25,8,10}),"CPU radius change retains real center");
    check(Gpu_World_Streaming::zone(f.read(),-20,3,42)==Gpu_World_Streaming::Zone::Cpu,"settings do not classify current chunk as outside");
    f.publish({200,-2,-80,25,8,10});
    check(eq(f.read(),f.live),"real teleport replaces all coordinates");
    check(Gpu_World_Streaming::zone(f.read(),-20,3,42)==Gpu_World_Streaming::Zone::Outside,"real teleport removes previous window");
    f.publish({invalid,0,invalid,25,8,10});
    check(eq(f.read(),f.live),"world reset clears previous center");
    f.publish({invalid,0,invalid,20,4,6},true);
    check(eq(f.read(),f.live),"settings after reset do not revive prior world");
#ifndef OC_WINDOW_BASELINE
    // 4 simultaneous graphics/preparation readers and a world owner.
    constexpr int iterations=200000;OptiCraft::Gpu_World_Window_View v;
    const auto make=[](int n){return Window{n,-n,n*2,n%31,n%9,n%11};};
    v.publish(make(0));std::atomic<bool> start{false};std::atomic<unsigned> ready{0};std::atomic<uint64_t> errors{0};
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{ready.fetch_add(1);while(!start.load(std::memory_order_acquire))std::this_thread::yield();for(int j=0;j<iterations;++j){auto w=v.read();if(!eq(w,make(w.x)))errors.fetch_add(1,std::memory_order_relaxed);}});
    while(ready.load()!=4)std::this_thread::yield();const auto t=std::chrono::steady_clock::now();start.store(true,std::memory_order_release);
    for(int n=1;n<=iterations;++n)v.publish(make(n));for(auto& r:readers)r.join();
    check(errors.load()==0,"800000 concurrent reads: no mixed window");
    check(eq(v.read(),make(iterations)),"last publication preserved");
    std::cout<<"STRESS ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count()<<'\n';
#endif
    std::cout<<pass<<'/'<<total<<'\n';return pass==total?0:1;
}
