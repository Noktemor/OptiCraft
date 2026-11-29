#!/usr/bin/env python3
"""Compare immutable coverage indexing against Stage137 per-voxel capture."""
import subprocess, tempfile
from pathlib import Path
root=Path(__file__).resolve().parents[2]
cpp=r'''
#include "world/generation/Gpu_Tree_Coverage.h"
#include "world/generation/Generation_Overlay_Packet.h"
#include <cassert>
#include <iostream>
#include <chrono>
using namespace Gpu_Tree_Overlay;
int main(){
    const auto& pack=Tree_Pack::instance();assert(pack.valid());
    const auto& all=tree_coverage_catalog();
    size_t cases=0,groups=0,bytes=0,raw=0,cached=0;
    auto check=[&](auto tree,const TreeCoverage& c,uint32_t h,int x,int y,int z){
        std::vector<uint32_t> a,b;std::vector<Instance> ia,ib;
        auto no=[](int,int,int){assert(false);return false;};
        auto t=std::chrono::steady_clock::now();
        assert(append(a,ia,tree,h,x,y,z,no,true));
        raw+=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t).count();
        t=std::chrono::steady_clock::now();
        assert(append_deferred_coverage(b,ib,c,h,x,y,z));
        cached+=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t).count();
        assert(ia.size()==ib.size());
        for(size_t i=0;i<ia.size();++i)assert(ia[i].x==ib[i].x&&ia[i].y==ib[i].y&&ia[i].z==ib[i].z&&ia[i].handle==ib[i].handle);
        std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());assert(a==b);++cases;groups+=a.size();
    };
    for(uint32_t h=0;h<templates;++h){
        const auto tree=pack.template_at(Tree_Type(h/36),int(h%36));assert(all[h].ready);
        for(auto& v:all[h].alignments)bytes+=v.capacity()*sizeof(CoverageGroup);
        for(int phase=0;phase<4;++phase){
            for(auto x:{-8,-4,0,12,28,32,36})for(auto yz:{std::pair{-8,-2},std::pair{0,0},std::pair{10,16},std::pair{26,31},std::pair{32,32}})
                check(tree,all[h],h,x+phase,yz.first,yz.second);
        }
    }
    // Deliberate duplicate and signed-coordinate extremes; unsupported IDs.
    using B=Tree_Pack::Block;
    const B custom[]={{-4,0,-1,Block_Types(1)},{-4,0,-1,Block_Types(2)},{-3,0,-1,Block_Types(3)},{32767,-32768,32767,Block_Types(4)},{-32768,32767,-32768,Block_Types(5)}};
    const auto c=build_coverage(std::span<const B>(custom));
    for(int x=-4;x<9;++x)check(std::span<const B>(custom),c,0,x,1,2);
    const B invalid[]={{0,0,0,Block_Types(16384)}};
    assert(!build_coverage(std::span<const B>(invalid)).ready);
    std::vector<uint32_t> w{123};std::vector<Instance> full(max_instances);
    assert(!append_deferred_coverage(w,full,c,0,0,0,0));assert(w.size()==1&&full.size()==max_instances);
    full.clear();assert(!append_deferred_coverage(w,full,c,0,32768,0,0));assert(w.size()==1&&full.empty());
    assert(!append_deferred_coverage(w,full,c,templates,0,0,0));
    std::cout<<cases<<" placements, "<<groups<<" identical group commands, "<<bytes<<" index payload bytes, old/new capture ns "<<raw<<"/"<<cached<<"\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    d=Path(td);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir();(d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w; constexpr vec4(float v=0):x(v),y(v),z(v),w(v){} };}\n')
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I'+str(root/'src'),'-I'+str(d),str(d/'test.cpp'),str(root/'src/world/generation/Tree_Pack.cpp'),'-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test')],cwd=root,check=True)
