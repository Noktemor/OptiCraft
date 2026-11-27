#include "world/generation/Village_Territory_Window.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <optional>
#include <thread>
#include <vector>

namespace {
using Window = Village_Territory_Window;
uint64_t splitmix(uint64_t v) {
    v += 0x9E3779B97F4A7C15ull;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    return v ^ (v >> 31);
}
int floor_cell(int64_t n){return int(n>=0?n/320:-((-n-1)/320)-1);}
std::optional<Village_Site> site(int cx,int cz,uint32_t seed) {
    uint64_t h=splitmix(seed^splitmix(uint32_t(cx))^(splitmix(uint32_t(cz))<<1));
    if(h%5==0)return std::nullopt;
    const int x=int(int64_t(cx)*320+64+int((h>>8)%192));
    const int z=int(int64_t(cz)*320+64+int((h>>21)%192));
    const int radius=60+int((h>>39)%60);
    return Village_Site{x,z,radius};
}
bool original(int x,int z,uint32_t seed) {
    bool any=false;
    for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
        const auto s=site(floor_cell(x)+dx,floor_cell(z)+dz,seed);
        if(!s)continue;
        const int64_t ex=int64_t(s->x)-x,ez=int64_t(s->z)-z;
        if(ex*ex+ez*ez<=int64_t(s->radius)*s->radius)any=true;
    }
    return any;
}
void scene(int cx,int cz,uint32_t seed) {
    Window window;
    assert(window.reset(cx,cz));
    assert(window.ready());
    int calls=0;
    const auto lookup=[&](int x,int z) {
        ++calls;return site(x,z,seed);
    };
    const int64_t x0=int64_t(cx)*32-Window::margin;
    const int64_t z0=int64_t(cz)*32-Window::margin;
    assert(x0>=INT32_MIN&&x0+Window::side<=INT32_MAX);
    assert(z0>=INT32_MIN&&z0+Window::side<=INT32_MAX);
    // First two tests exercise an initially cold cache and its hot repeat.
    const auto first=window.at(int(x0),int(z0),lookup);
    assert(first&&*first==original(int(x0),int(z0),seed));
    const int first_calls=calls;
    assert(first_calls<=9);
    assert(window.at(int(x0),int(z0),lookup)==first);
    assert(calls==first_calls);
    for(int z=0;z<Window::side;++z)for(int x=0;x<Window::side;++x){
        auto hit=window.at(int(x0)+x,int(z0)+z,lookup);
        assert(hit.has_value()&&*hit==original(int(x0)+x,int(z0)+z,seed));
    }
    assert(calls<=16);
    // The exact original lookup still applies beyond the decoration footprint.
    assert(!window.at(int(x0)-1,int(z0),lookup));
    assert(!window.at(int(x0)+Window::side,int(z0),lookup));
    const int used=calls;
    // No per-column shared-cache hits once warmed.
    for(int z=0;z<Window::side;++z)for(int x=0;x<Window::side;++x)
        assert(window.at(int(x0)+x,int(z0)+z,lookup).has_value());
    assert(calls==used);
    // Site identities are not reused after world/seed switches.
    assert(window.reset(cx,cz));
    assert(window.at(int(x0),int(z0),lookup).has_value());
    assert(calls>used);
}
}
int main() {
    assert(sizeof(Window)<=512);
    Window w;
    assert(!w.at(0,0,[](int,int)->std::optional<Village_Site>{return std::nullopt;}));
    assert(!w.reset(INT32_MAX,INT32_MIN));
    assert(!w.ready());
    for(uint32_t seed: {0u,1u,1327u,0xabcdefu}) {
        for(int cx: {-24,-20,-11,-10,-1,0,1,9,10,19,20,37})
            for(int cz: {-23,-11,-10,-1,0,1,10,20,31})
                scene(cx,cz,seed);
    }
    std::vector<std::thread> workers;
    for(int t=0;t<4;++t)workers.emplace_back([t] {
        for(int i=0;i<20;++i)scene(-14+t*9+i,21-i,1327u+unsigned(t));
    });
    for(auto& t:workers)t.join();
    std::cout<<"Stage159: 432*2304+80*2304 exact village territory checks; first lookup <=9, per overlay <=16, per-column cached; threads PASS\n";
}
