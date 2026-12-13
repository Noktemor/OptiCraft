#!/usr/bin/env python3
"""Fault injection against the actual Chunk_Block_Grid definition and implementation.
Each failure point runs in a fresh process; a corrupt old implementation can crash.
No game simulation or driver is involved.
"""
import argparse, subprocess, tempfile, os
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--source',type=Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args()
r=(a.source or a.project).resolve();h=(r/'src/world/chunks/Chunk.h').read_text();c=(r/'src/world/chunks/Chunk.cpp').read_text()
meta_header=r/'src/world/chunks/Chunk_MetaWord.h'
meta_code=(meta_header.read_text().replace('#pragma once','')+'\n') if meta_header.exists() else ''
grid=meta_code+h[h.index('class Chunk_Block_Grid {'):h.index('// Each voxel stores BOTH')]
methods=c[c.index('void Chunk_Block_Grid::apply_bits'):c.index('Chunk::Chunk(')]
code=r'''
#include <algorithm>
#include <vector>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <iostream>
#include <string>
#include <array>
#include <bit>
#include <memory>
#include <mutex>
#include <unordered_map>
using Block_ID=uint16_t; enum class Block_Types:Block_ID {Air=0,Stone=5};
namespace Config{constexpr int chunk_size=32,chunk_height=32;}
constexpr size_t k_max_block_types=65536;
static long fail=-1;
void* operator new(size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,size_t)noexcept{std::free(p);}
void* operator new[](size_t n){return ::operator new(n);}void operator delete[](void* p)noexcept{::operator delete(p);}void operator delete[](void* p,size_t)noexcept{::operator delete(p);}
'''+grid+methods+r'''
using Grid=Chunk_Block_Grid; using Flat=std::array<Block_ID,Grid::voxel_count>;using Meta=std::array<uint8_t,Grid::voxel_count>;
Block_Types id(int i){return static_cast<Block_Types>(i);}
bool equal(Grid& g,const Flat& f,const Meta& m){Flat out{};Meta meta{};if(g.packed_meta_entries().size()>Grid::voxel_count)return false;g.unpack(out.data());g.unpack_meta(meta.data());return out==f&&meta==m;}
int main(int argc,char**argv){std::string mode=argv[1];int n=std::stoi(argv[2]);Grid g;Flat old{},next{};Meta om{},nm{};
 if(mode=="palette") {int width=std::stoi(argv[3]);for(int i=1;i<width;i++){g.set(i%32,i/1024,(i/32)%32,id(i));old[i]=i;}g.set_meta(0,0,0,19);om[0]=19;next=old;next[0]=width;nm=om;nm[0]=0;}
 else if(mode=="encoded"||mode=="encoded_prepare"||mode=="encoded_assign") {
   for(size_t i=0;i<old.size();++i)old[i]=i<old.size()/2 ? 10 : 11;
   g.assign_flat(old.data());g.set_meta(0,0,0,7);om[0]=7;g.compress_readmostly();
   if(g.memory_bytes()>2048||!equal(g,old,om)) return 5;
   next=old;nm=om;
   if(mode=="encoded_assign"){next.fill(22);nm.fill(0);}
   else {next[0]=12;nm[0]=0;}
 }
 else if(mode=="intern") {
   Grid other;Flat a{},b{};
   for(size_t i=0;i<a.size();++i){const auto band=Block_ID((i/16)%4);a[i]=10+band;b[i]=20+band;}
   g.assign_flat(a.data());other.assign_flat(b.data());
   std::vector<uint64_t> raw,decoded;g.copy_palette_words(raw);
   g.compress_readmostly();other.compress_readmostly();g.copy_palette_words(decoded);
   if(raw!=decoded||!g.shared_word_payload()||g.shared_word_payload()!=other.shared_word_payload())return 6;
   g.set(0,0,0,id(88));a[0]=88;
   if(g.shared_word_payload()||!equal(g,a,om)||!equal(other,b,om))return 7;
   return 0;
 }
 else if(mode=="meta_empty"||mode=="meta_index_empty"){next=old;nm[1]=21;}
 else if(mode=="meta"||mode=="meta_index"){g.set_meta(0,0,0,7);om[0]=7;next=old;nm=om;nm[1]=21;}
 else if(mode=="compact"){for(int i=1;i<=8;i++)g.set(i,0,0,id(i));for(int i=2;i<=8;i++)g.set(i,0,0,id(0));old[1]=1;g.set_meta(1,0,0,7);om[1]=7;next=old;nm=om;}
 else if(mode=="flat"){g.set(0,0,0,id(5));g.set_meta(0,0,0,7);old[0]=5;om[0]=7;for(size_t i=0;i<next.size();i++)next[i]=static_cast<Block_ID>(i%257);}
 else if(mode=="same"){g.set_meta(0,0,0,7);om[0]=7;g.set(0,0,0,id(0));return equal(g,old,om)?0:1;}
 auto op=[&]{if(mode=="palette")g.set(0,0,0,id(std::stoi(argv[3])));else if(mode=="meta"||mode=="meta_empty")g.set_meta(1,0,0,21);else if(mode=="meta_index"||mode=="meta_index_empty")g.set_meta_by_index(1,21);else if(mode=="compact")g.compact();else if(mode=="encoded")g.set(0,0,0,id(12));else if(mode=="encoded_prepare"){g.prepare_pair_write(id(12),0);g.set(0,0,0,id(12));}else g.assign_flat(next.data());};
 bool threw=false;fail=n;try{op();}catch(const std::bad_alloc&){threw=true;}fail=-1;
 if(!equal(g,threw?old:next,threw?om:nm))return 2;
 op();if(!equal(g,next,nm))return 3;
 // Probe counts and packing after the retry (including scratch reuse).
 g.set(0,0,0,id(500));next[0]=500;nm[0]=0;g.compact();if(!equal(g,next,nm))return 4;
 return 0;}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'test.cpp').write_text(code);cmd=['g++','-std=c++20','-O1','-g',str(d/'test.cpp'),'-o',str(d/'test')];
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run(cmd,check=True)
    cases=[('palette',i,str(w)) for w in (1,2,4,16,256) for i in range(7)]+[(m,i) for m in ('meta','meta_index','compact','flat') for i in range(16)]+[(m,i) for m in ('meta_empty','meta_index_empty') for i in range(3)]+[('same',0),('intern',0)]+[(m,i) for m in ('encoded','encoded_prepare','encoded_assign') for i in range(7)]
    passed=0
    for case in cases:
        result=subprocess.run([str(d/'test'),*map(str,case)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=5)
        passed+=result.returncode==0
        print('PASS' if result.returncode==0 else 'FAIL',*case,'code',result.returncode)
    print(f'RESULT {passed}/{len(cases)}')
    raise SystemExit(passed!=len(cases))
