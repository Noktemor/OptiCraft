#!/usr/bin/env python3
"""Stage 160: exact production fast road capture versus ordered catalog capture.

Exercises real Tree_Pack/Structure_Pack, clipping, physical world bounds,
1024-instance admission and same-owner ordering, under UBSan. No Vulkan SDK.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
cpp = r'''
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <random>
#include <chrono>
#include <vector>
using namespace Gpu_Tree_Overlay;

uint64_t rng_state=0x160c0ffe1984abcdull;
uint32_t next(){rng_state^=rng_state>>12;rng_state^=rng_state<<25;rng_state^=rng_state>>27;return uint32_t((rng_state*0x2545f4914f6cdd1dull)>>32);}
int val(int lo,int hi){return lo+int(next()%uint32_t(hi-lo+1));}

int main(){
    auto catalog=catalog_words();assert(!catalog.empty());
    CatalogRange r{};assert(catalog_range(catalog,road_template,r));
    assert(r.stride==3u&&r.end-r.begin==135u);
    std::vector<uint32_t> a,b;
    std::vector<Instance> ia,ib;
    constexpr int kCases=100000;
    uint64_t accepted=0,clipped=0,nonempty=0;
    for(int test=0;test<kCases;++test){
        a.clear();b.clear();ia.clear();ib.clear();
        // Include previous writes and markers. The new append operation must
        // retain byte-identical order even if a road overlaps other geometry.
        for(int n=val(0,7);n>0;--n){auto op=next()&0x7fffffffu;a.push_back(op);b.push_back(op);}
        const int prefix=(test%53==0)?1024:(test%37==0)?1023:val(0,7);
        ia.reserve(prefix+1);ib.reserve(prefix+1);
        for(int n=0;n<prefix;++n){ia.push_back({0,0,0,road_template});ib.push_back({0,0,0,road_template});}
        const int64_t x=(test%19==0)?val(-32775,-32760):(test%23==0)?val(32759,32774):val(-6,38);
        const int64_t y=(test%17==0)?val(-32775,-32760):(test%29==0)?val(32759,32774):val(-7,37);
        const int64_t z=(test%13==0)?val(-32775,-32760):(test%31==0)?val(32759,32774):val(-6,38);
        const int minY=(test%11==0)?val(28,34):val(0,9);
        const int maxY=(test%11==0)?val(28,31):val(24,31);
        bool old=append_structure(a,ia,catalog,road_template,x,y,z,minY,maxY);
        bool fast=append_road(b,ib,catalog,x,y,z,minY,maxY);
        if(old!=fast||a!=b||ia.size()!=ib.size()){
            std::cerr<<"FAIL case="<<test<<" x="<<x<<" y="<<y<<" z="<<z<<" old="<<old<<" fast="<<fast
                     <<" words="<<a.size()<<"/"<<b.size()<<" instances="<<ia.size()<<"/"<<ib.size()<<"\n";return 1;
        }
        for(size_t i=0;i<ia.size();++i)if(ia[i].x!=ib[i].x||ia[i].y!=ib[i].y||ia[i].z!=ib[i].z||ia[i].handle!=ib[i].handle)return 2;
        accepted+=old;nonempty+=a.size()>8;clipped+=x<0||x>31||z<0||z>31||y<0||y>31;
    }
    // An invalid/missing road template must preserve the caller's CPU fallback.
    auto corrupt=std::vector<uint32_t>(catalog.begin(),catalog.end());
    corrupt[road_template*2u+1u]=corrupt[road_template*2u];
    a.clear();ia.clear();
    assert(!append_road(a,ia,corrupt,4,1,4,0,31));
    assert(a.empty()&&ia.empty());
    // Full chunk road tiling, repeated writes, same owners and Y clipping.
    for(int cy : {-8,-7,1,2,3,32}){
        std::vector<uint32_t> oldW,fastW;
        std::vector<Instance> oldI,fastI;
        for(int n=0;n<300;++n){
            int64_t x=val(-1,32),y=val(-2,32),z=val(-1,32);
            int minY=int(std::max<int64_t>(0,int64_t(Config::world_min_y)-int64_t(cy)*32));
            int maxY=int(std::min<int64_t>(31,int64_t(Config::world_max_y)-int64_t(cy)*32));
            bool aa=append_structure(oldW,oldI,catalog,road_template,x,y,z,minY,maxY);
            bool bb=append_road(fastW,fastI,catalog,x,y,z,minY,maxY);
            assert(aa==bb&&oldW==fastW&&oldI.size()==fastI.size());
        }
    }
    // One instrumented CPU microbenchmark, equal compiler/runtime and 1% of
    // the possible metadata occupancy. No hardware FPS implication.
    constexpr int reps=100000;
    volatile uint32_t guard=0;
    auto bench=[&](bool fast){
        auto t=std::chrono::steady_clock::now();
        for(int i=0;i<reps;++i){
            std::vector<uint32_t> words;std::vector<Instance> instances;
            bool ok=fast?append_road(words,instances,catalog,10+(i%3),1,10+(i%3),0,31):
                         append_structure(words,instances,catalog,road_template,10+(i%3),1,10+(i%3),0,31);
            if(!ok)return -1.0;
            guard=guard+uint32_t(words.size());
        }
        return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    };
    double oldMs=bench(false),fastMs=bench(true);
    assert(oldMs>0&&fastMs>0&&guard>0);
    std::cout<<"Stage160 exact road compiler: "<<kCases<<" randomized calls, "<<accepted
             <<" accepted, "<<clipped<<" out-of-chunk origins, 1800 extended sequence calls; "
             <<"old="<<oldMs<<" ms, fast="<<fastMs<<" ms for "<<reps<<" road captures. PASS\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    d = Path(td)
    (d / 'road.cpp').write_text(cpp)
    (d / 'glm').mkdir()
    (d / 'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
    exe=d/'road'
    subprocess.run(['g++','-std=c++20','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-UNDEBUG',
                    '-I'+str(root/'src'),'-I'+str(d),str(d/'road.cpp'),
                    str(root/'src/world/generation/Tree_Pack.cpp'),
                    str(root/'src/world/generation/Structure_Pack.cpp'),
                    '-o',str(exe)],check=True)
    subprocess.run([str(exe)],cwd=root,check=True)
