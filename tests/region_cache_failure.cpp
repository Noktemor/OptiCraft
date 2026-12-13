#include "world/generation/Region_Cache.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <thread>
static thread_local int fail_after = -1;
void* operator new(std::size_t n) {
    if (fail_after >= 0 && fail_after-- == 0) throw std::bad_alloc();
    if (auto p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
int main() {
    int pass=0, total=0;
    auto check=[&](bool ok){++total;pass+=ok;};
    auto good=[] {return std::make_unique<int>(42);};
    auto bad=[]()->std::unique_ptr<int>{throw std::runtime_error("injected generation failure");};
    {
        Region_Cache<int> cache;
        bool threw=false;
        try { cache.get(1, 2, bad); } catch (...) { threw=true; }
        check(threw); check(!cache.is_ready(1));
        bool no_cached_error=false; try { no_cached_error=!cache.try_get(1); } catch (...) {}
        check(no_cached_error);
        bool retry=false; try { auto x=cache.get(1,2,good); retry=x&&*x==42; } catch (...) {}
        check(retry);
    }
    {
        Region_Cache<int> cache;
        std::atomic<bool> building=false, release=false, failed=false;
        std::thread old([&]{try { cache.get(4,2,[&]()->std::unique_ptr<int>{building=true;while(!release)std::this_thread::yield();return bad();}); }catch(...){failed=true;}});
        while(!building) std::this_thread::yield();
        cache.clear(); // new attempt of same key while old builder still running
        auto next=cache.get(4,2,good); release=true; old.join();
        check(failed); check(cache.try_get(4)==next);
    }
    // Faults while constructing promise, LRU node, hash index, or value.
    // Subsequent misses/hits and capacity-one eviction must remain consistent.
    for(int n=0;n<16;++n) {
        Region_Cache<int> cache;
        fail_after=n; try { cache.get(1,1,good); } catch(...) {} fail_after=-1;
        bool retry=false; try{auto x=cache.get(1,1,good);retry=x&&*x==42;}catch(...){}
        check(retry);
        bool eviction=false;try{auto x=cache.get(2,1,good);eviction=x&&*x==42&&cache.is_ready(2)&&!cache.is_ready(1);}catch(...){}
        check(eviction);
    }
    // A successful hot hit must not allocate a new promise.
    {
        Region_Cache<int> cache; auto initial=cache.get(1,2,good); bool same=false;
        fail_after=0;try{same=cache.get(1,2,good)==initial;}catch(...){}fail_after=-1;check(same);
    }
    std::cout<<pass<<'/'<<total<<" checks\n";return pass!=total;
}
