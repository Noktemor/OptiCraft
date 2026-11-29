#!/usr/bin/env python3
"""Actual tree archive + C++ capture/CSR + production GLSL in Mesa/EGL.
No native Vulkan driver or hardware performance claim."""
import ctypes as C
import struct, subprocess, tempfile, sys
from pathlib import Path
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py')
exec(helper.read_text().split('# Actual production C++ compiler')[0],globals())
cpp=r'''
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <random>
using namespace Gpu_Tree_Overlay;
int main(int argc,char**argv){
    const auto& pack=Tree_Pack::instance();assert(pack.valid()&&pack.template_count()==templates);
    const auto catalog=catalog_words();assert(!catalog.empty());
    assert(instance_offset==142337 && range_offset==instance_offset+max_instances*4 && record_offset==range_offset+total_templates*2);
    int scene=std::stoi(argv[1]);const bool defer=std::stoi(argv[3])!=0;const bool native=std::stoi(argv[4])!=0;const bool candidate=std::stoi(argv[5])!=0;std::mt19937 rng(134u+scene);
    std::vector<uint32_t> raw,marked;
    std::vector<Instance> instances;
    std::vector<Selection> selections;
    std::vector<uint32_t> base(16384),meta(8192),changes(8192);
    for(auto& w:base)w=(rng()%3?0u:5u)|((rng()%3?0u:5u)<<16);
    auto expected=base;
    auto base_id=[&](int x,int y,int z){uint32_t v=uint32_t(y)*1024+uint32_t(z)*32+uint32_t(x);return uint16_t(base[v/2]>>((v&1)*16));};
    // Negative world chunk coordinates exercise conversion of instance origins.
    const int cx=-11,cy=2,cz=-7;
    Generation_Overlay capture(cx,cy,cz,marked,&instances,&selections);
    Generation_Overlay reference(cx,cy,cz,raw);
    auto common=[&](int n){for(int i=0;i<n;++i){int x=rng()%32,y=rng()%32,z=rng()%32;auto id=Block_Types(rng()%200);uint8_t m=rng()%256;
        capture.set_block(x,y,z,id);reference.set_block(x,y,z,id);
        capture.set_meta(x,y,z,m);reference.set_meta(x,y,z,m);}};
    auto emit=[&](auto tree,int x,int y,int z,bool palm){
        for(auto b:tree){int lx=x+b.x,ly=y+b.y,lz=z+b.z;
            if(lx<0||lx>=32||ly<0||ly>=32||lz<0||lz>=32)continue;
            if(palm||base_id(lx,ly,lz)==0)reference.set_block(lx,ly,lz,b.type);
        }
    };
    for(int s=0;s<16;++s){
        common(100);auto tree=pack.template_at(Tree_Type(s),scene);assert(!tree.empty());
        // All 576 variants, including roots near both horizontal and vertical edges.
        int x=(s%4==0?-2:s%4==1?31:12+int(rng()%7));
        int y=(s%5==0?-8:s%5==1?27:5+int(rng()%12));
        int z=(s%4==1?-2:s%4==2?31:12+int(rng()%7));bool palm=s==1;
        assert(append(marked,instances,tree,uint32_t(s*36+scene),x,y,z,[&](int a,int b,int c){assert(!defer||palm);return palm||base_id(a,b,c)==0;},defer&&!palm));
        emit(tree,x,y,z,palm);
        // Same-voxel meta and block writes across trees, in both directions.
        for(int i=0;i<4;++i){int a=std::clamp(x+i,0,31),b=std::clamp(y+1,0,31),c=std::clamp(z,0,31);
            capture.set_meta(a,b,c,17);reference.set_meta(a,b,c,17);
            if(i%2){capture.set_block(a,b,c,Block_Types::Air);reference.set_block(a,b,c,Block_Types::Air);}}
    }
    // Real Generation_Overlay::capture_tree entry used by World_Generator.
    for(int s=0;s<16;++s){int x=12+s%4,y=8,z=12+s/4;uint64_t seed=0xface1234u+scene;
        auto type=Tree_Type(s);auto tree=pack.selected_template(type,cx*32+x,cz*32+z,seed);
        assert(capture.capture_tree(type,cx*32+x,cy*32+y,cz*32+z,seed,[&](int wx,int wy,int wz){assert(!defer||s==1);return base_id(wx-cx*32,wy-cy*32,wz-cz*32)==0;},s==1?9u:native?4u:0xffffffffu,defer&&s!=1));
        emit(tree,x,y,z,false);
        if(native&&s!=1){assert(selections.back().biome==variant_only);assert(instances[selections.back().instance].handle==uint32_t(s*36));
            assert(fallback_variant(cx*32+x,cz*32+z,s,uint32_t(seed))==uint32_t(pack.variant_at(type,cx*32+x,cz*32+z,seed)));}
    }
    if(candidate){
        // Exercise real capture with accepted/rejected candidates, including both savanna species.
        for(uint32_t biome:{4u,5u,6u,7u,8u,17u,23u,24u,25u,26u,27u,28u,33u}){
            for(int want=0;want<2;++want){
                int x=10,z=10,y=8;uint32_t seed=uint32_t(scene)+1,selected=no_tree;
                for(int k=0;k<20000;++k,++seed){selected=fallback_species(cx*32+x,cz*32+z,seed,biome);if((selected!=no_tree)==bool(want))break;}
                if((selected!=no_tree)!=bool(want))continue;
                common(3);
                auto before=selections.size();
                if(!capture.capture_tree_candidate(biome,cx*32+x,cy*32+y,cz*32+z,seed))continue;
                assert(selections.size()==before+1&&selections.back().biome==(candidate_flag|biome));
                if(selected!=no_tree)emit(pack.selected_template(Tree_Type(selected),cx*32+x,cz*32+z,seed),x,y,z,false);
            }
        }
        auto before=marked.size(),count=instances.size(),sel=selections.size();
        assert(!capture.capture_tree_candidate(9,cx*32+10,cy*32+8,cz*32+10,1));
        assert(marked.size()==before&&instances.size()==count&&selections.size()==sel);
    }
    // All five structure variants and all four rotations, interleaved with
    // previous flora, explicit zero metadata, negative coordinates and clipping.
    const auto& structures=Structure_Pack::instance();assert(structures.ready());
    for(uint32_t kind=0;kind<5;++kind){
        common(20);
        const uint8_t rotation=uint8_t(scene%4);
        auto t=structures.get(Structure_Template_Id(kind));assert(t);
        Structure_Instance inst;inst.template_id=Structure_Template_Id(kind);inst.rotation=rotation;
        inst.entrance_world_x=cx*32+(scene%3==0?0:scene%3==1?31:16);
        inst.entrance_world_z=cz*32+(scene%2?31:0);inst.base_world_y=cy*32+(scene%3==0?-6:scene%3==1?25:2);
        assert(capture.capture_structure(inst));
        for(auto b:t->voxels){int x,y,z;Structure_Pack::world_position(*t,inst,b,x,y,z);
            x-=cx*32;y-=cy*32;z-=cz*32;
            reference.set_block(x,y,z,b.type);
            if(b.type!=Block_Types::Air&&(b.meta||(b.flags&1u))){const uint8_t meta=(b.flags&1u)?uint8_t((b.meta&~Block_Meta::direction_mask)|((b.meta+rotation)&Block_Meta::direction_mask)):b.meta;reference.set_meta(x,y,z,meta);}
        }
    }
    common(300);
    Gpu_Overlay_Work work;assert(work.prepare_certified_snapshot(0,marked,instances,selections)&&work.valid_certified_snapshot_input());
    assert(!work.trees.empty()&&!work.tree_selections.empty());
    auto invalidSelection=work;invalidSelection.tree_selections[0].instance=128;assert(!invalidSelection.valid_certified_snapshot_input());
    invalidSelection=work;invalidSelection.tree_selections.push_back(invalidSelection.tree_selections[0]);assert(!invalidSelection.valid_certified_snapshot_input());
    invalidSelection=work;invalidSelection.tree_selections[0].biome=39;assert(!invalidSelection.valid_certified_snapshot_input());
    invalidSelection=work;invalidSelection.trees.push_back({0,0,0,0});invalidSelection.tree_selections[0].instance=uint32_t(invalidSelection.trees.size()-1);assert(!invalidSelection.valid_certified_snapshot_input());
    if(native){
        auto n=std::find_if(selections.begin(),selections.end(),[](auto s){return s.biome==variant_only;});assert(n!=selections.end());
        invalidSelection=work;invalidSelection.trees[n->instance].handle++;assert(!invalidSelection.valid_certified_snapshot_input());
        invalidSelection=work;auto op=std::find_if(invalidSelection.packet.commands.begin(),invalidSelection.packet.commands.end(),[&](auto w){return marker(w)&&index(w)==n->instance;});
        assert(op!=invalidSelection.packet.commands.end());*op&=~air_flag;assert(!invalidSelection.valid_certified_snapshot_input());
    }
    auto bad=work;bad.trees[0].handle=total_templates;assert(!bad.valid_certified_snapshot_input());
    auto m=std::find_if(bad.packet.commands.begin(),bad.packet.commands.end(),marker);assert(m!=bad.packet.commands.end());
    bad=work;bad.trees.clear();assert(!bad.valid_certified_snapshot_input());
    bad=work;auto it=std::find_if(bad.packet.commands.begin(),bad.packet.commands.end(),marker);*it|=1u<<16;assert(!bad.valid_certified_snapshot_input());
    bad=work;it=std::find_if(bad.packet.commands.begin(),bad.packet.commands.end(),marker);*it&=~(15u<<8);assert(!bad.valid_certified_snapshot_input());
    Gpu_Overlay_Work legacy;assert(!legacy.prepare_snapshot(0,base,marked));
    if(defer){
        assert(std::any_of(work.packet.commands.begin(),work.packet.commands.end(),air_write));
        assert(std::any_of(work.packet.commands.begin(),work.packet.commands.end(),[](auto w){return marker(w)&&(w&air_flag); }));
        bad=work;auto building=std::find_if(bad.packet.commands.begin(),bad.packet.commands.end(),[&](auto w){return marker(w)&&bad.trees[index(w)].handle>=templates;});
        if(building!=bad.packet.commands.end()){*building|=air_flag;assert(!bad.valid_certified_snapshot_input());}
    }
    std::vector<Instance> full(max_instances);std::vector<uint32_t> scratch;
    assert(!append(scratch,full,pack.template_at(Tree_Type::Oak,0),0,0,0,0,[](int,int,int){return true;}));assert(scratch.empty()&&full.size()==max_instances);
    Generation_Overlay_Packet oracle;assert(oracle.compile(raw));
    for(auto t:oracle.tasks)changes[t.group]=Generation_Overlay_Packet::apply(std::span<const uint32_t>(oracle.commands).subspan(t.begin,t.end-t.begin),expected[t.group*2],expected[t.group*2+1],meta[t.group]);
    Gpu_Overlay_Work expanded;assert(work.expand_tree_snapshot(catalog,expanded)&&expanded.trees.empty());
    auto fallbackBase=base;std::vector<uint32_t> fallbackMeta(8192);
    for(auto t:expanded.packet.tasks)Generation_Overlay_Packet::apply(std::span<const uint32_t>(expanded.packet.commands).subspan(t.begin,t.end-t.begin),fallbackBase[t.group*2],fallbackBase[t.group*2+1],fallbackMeta[t.group]);
    assert(fallbackBase==expected&&fallbackMeta==meta);
    assert(!work.expand_tree_snapshot(catalog.first(1),expanded));
    // Compare to Stage133 compact path as well as raw command count.
    oracle.compact_zero_meta_snapshot();
    std::vector<uint32_t> commands(range_offset+catalog.size()+selections.size()*6,0xdeadbeefu);
    std::copy(work.packet.commands.begin(),work.packet.commands.end(),commands.begin());
    auto instanceWords=reinterpret_cast<const char*>(work.trees.data());
    std::memcpy(commands.data()+instance_offset,instanceWords,work.trees.size()*sizeof(Instance));
    std::copy(catalog.begin(),catalog.end(),commands.begin()+range_offset);
    std::memcpy(commands.data()+range_offset+catalog.size(),selections.data(),selections.size()*sizeof(Selection));
    std::ofstream f(argv[2],std::ios::binary);auto wr=[&](auto const& a){f.write(reinterpret_cast<const char*>(a.data()),a.size()*sizeof(a[0]));};
    std::array<uint32_t,8> hdr{uint32_t(work.packet.tasks.size()),uint32_t(raw.size()),uint32_t(oracle.commands.size()),uint32_t(work.packet.commands.size()),uint32_t(instances.size()),uint32_t(commands.size()),uint32_t(catalog.size()),uint32_t(selections.size())};
    wr(hdr);wr(work.packet.tasks);wr(commands);wr(base);wr(expected);wr(meta);wr(changes);
    std::array<uint32_t,2> fallbackHeader{uint32_t(expanded.packet.tasks.size()),uint32_t(expanded.packet.commands.size())};
    wr(fallbackHeader);wr(expanded.packet.tasks);wr(expanded.packet.commands);
}
'''.replace('#include <cassert>','#include <cassert>\n#include <cstring>')
with tempfile.TemporaryDirectory() as td:
    d=Path(td);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir();(d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 { float x,y,z,w; constexpr vec4(float v=0):x(v),y(v),z(v),w(v){} };}\n')
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I'+str(root/'src'),'-I'+str(d),str(d/'test.cpp'),str(root/'src/world/generation/Tree_Pack.cpp'),str(root/'src/world/generation/Structure_Pack.cpp'),'-o',str(d/'test')],check=True)
    raw=compact=markers=instances=native_count=candidate_count=rejected_count=0; guard=0xdeadbeef
    for scene in range(36):
        subprocess.run([str(d/'test'),str(scene),str(d/'out'),str(int('--gpu-air' in sys.argv)),str(int('--native-variant' in sys.argv)),str(int('--native-candidate' in sys.argv))],cwd=root,check=True)
        data=(d/'out').read_bytes();words=struct.unpack('<%dI'%(len(data)//4),data)
        n,r,c,k,ni,ncmd,ncatalog,ns=words[:8];off=8
        def take(count):
            global off
            a=list(words[off:off+count]);off+=count;return a
        tasks=take(n*3);cmd=take(ncmd);base=take(16384);expected=take(16384);meta=take(8192);changes=take(8192);nf,nw=take(2);fallback_tasks=take(nf*3);fallback_commands=take(nw);assert off==len(words)
        bo,mo=3,7
        bs=[buffer(0,[guard]*bo+base+[guard]*5),buffer(1,[guard]*mo+[0]*8192+[guard]*5),buffer(2,tasks),buffer(3,cmd),buffer(4,[guard]*(n+5))]
        offset=142337+1024*4+ncatalog
        for name,value in [('taskCount',0x80000002),('blockBase',offset),('metaBase',ns)]:u1ui(loc(prog,name.encode()),value)
        dispatch((ns+63)//64,1,1);barrier(0x2000|0x0200);assert err()==0
        actual=read(bs[3],ncmd)
        for i in range(ns):
            pos=offset+i*6;address=142337+cmd[pos]*4+3;handle=cmd[address]
            if cmd[pos+4]==0x80000000:
                # Independently verify the signed-coordinate / seed rule.
                mask=(1<<64)-1
                def mix(h):
                    h=((h^(h>>30))*0xbf58476d1ce4e5b9)&mask
                    h=((h^(h>>27))*0x94d049bb133111eb)&mask
                    return h^(h>>31)
                def signed(n): return n if n<2**31 else n-2**32
                cx=signed(cmd[pos+1])//16;cz=signed(cmd[pos+2])//16;tx=cx//6;tz=cz//6
                h=mix(cmd[pos+3]^((handle//36)<<48));h=mix(h^((tx*0x9e3779b185ebca87)&mask));h=mix(h^((tz*0xc2b2ae3d27d4eb4f)&mask))
                selected=handle+((cz%6)*6+cx%6+h%36)%36
                assert actual[address]==selected and actual[pos+5]==(0x40000000|selected),scene
                cmd[address]=selected;native_count+=1
            elif cmd[pos+4]&0xffffff00==0x80000100:
                selected=actual[address]
                assert selected==0xffffffff or selected<576
                assert actual[pos+5]==(0x40000000|(selected&65535))
                cmd[address]=selected;candidate_count+=1;rejected_count+=selected==0xffffffff
            else: assert actual[pos+5]==(0x80000000|handle),scene
            cmd[pos+5]=actual[pos+5]
        assert actual==cmd
        for name,value in [('taskCount',n),('blockBase',bo),('metaBase',mo)]:u1ui(loc(prog,name.encode()),value)
        dispatch((n+63)//64+1,1,1);barrier(0x2000|0x0200);assert err()==0
        assert read(bs[0],bo+16384+5)==[guard]*bo+expected+[guard]*5,scene
        assert read(bs[1],mo+8192+5)==[guard]*mo+meta+[guard]*5,scene
        got=read(bs[4],n+5);assert got[n:]==[guard]*5
        for t in range(n):
            group,begin,end=tasks[t*3:t*3+3]
            if any((op&0x80008000)==0x80008000 or (op&0x8000c000)==0x80004000 for op in cmd[begin:end]):assert got[t]==changes[group],scene
        for b in bs:delete(1,C.byref(b))
        if '--gpu-air' in sys.argv:
            bs=[buffer(0,base),buffer(1,[0]*8192),buffer(2,fallback_tasks),buffer(3,fallback_commands),buffer(4,[0]*nf)]
            for name,value in [('taskCount',nf),('blockBase',0),('metaBase',0)]:u1ui(loc(prog,name.encode()),value)
            dispatch((nf+63)//64,1,1);barrier(0x2000|0x0200);assert err()==0
            assert read(bs[0],16384)==expected and read(bs[1],8192)==meta,scene
            for b in bs:delete(1,C.byref(b))
        raw+=r;compact+=c;markers+=k;instances+=ni
    if '--native-candidate' in sys.argv: assert 0<rejected_count<candidate_count
    print(f'Native candidates: {candidate_count}, rejected: {rejected_count}; Native variant choices: {native_count}; Stage148/137 (deferred predicate={"--gpu-air" in sys.argv}): 576 tree archive variants and 20 rotated building variants, {36*32768} exact GPU voxel/meta comparisons, {instances} retained instances; {raw} raw -> {compact} Stage133 compact -> {markers} mixed command words (+{instances*4} instance words); catalog {ncatalog*4} bytes; guards and edit counts PASS')
