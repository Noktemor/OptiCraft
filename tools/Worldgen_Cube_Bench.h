#pragma once
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Tree_Pack.h"
#include "world/generation/Structure_Pack.h"
#include "world/chunks/Chunk.h"
#include <atomic>
#include <charconv>
#include <string_view>
#include <chrono>
#include <cstdio>
#include <array>
#include <algorithm>
#include <memory>
#include <thread>
#include <unordered_set>
#include <vector>
using Clock=std::chrono::steady_clock;
inline int run_worldgen_cube_bench(int argc,char** argv){
 int cy=-2,threads=8,sx=0,sz=0,rounds=2,algorithm=6;
 int* params[]={&cy,&threads,&sx,&sz,&rounds,&algorithm};
 if(argc>7){std::fputs("Usage: --bench-worldgen [chunk_y workers chunk_x chunk_z rounds algorithm=4|5|6]\n",stderr);return 2;}
 for(int i=1;i<argc;++i){
   const std::string_view str=argv[i];
   const auto result=std::from_chars(str.data(),str.data()+str.size(),*params[i-1]);
   if(result.ec!=std::errc{} || result.ptr!=str.data()+str.size())return 2;
 }
 Atlas_Registry::get_instance().load_all("assets/atlases",false); Block_Registry::get_instance();
 (void)Tree_Pack::instance(); (void)Structure_Pack::instance();
 if(cy<Config::world_min_chunk_y || cy>Config::world_max_chunk_y-4 || threads<1 || threads>64 || rounds<1 || rounds>100 ||
    (algorithm<4 || algorithm>6) || sx < -100000 || sx > 100000 || sz < -100000 || sz > 100000){std::fputs("Invalid benchmark bounds.\n",stderr);return 2;}
 World_Generator g("Classic",1052820792u,Dimension_Id::Overworld);g.set_generation_algorithm(unsigned(algorithm));
 std::printf("Worldgen algorithm %d, 125 chunks, terrain + decoration (no lighting, meshes or disk).\n",algorithm);
 const std::vector<int> ys{cy,cy+1,cy+2,cy+3,cy+4};
 for(int run=0;run<rounds;++run){
   std::atomic<int> next=0;std::array<std::unique_ptr<Chunk>,125> chunks;
   std::array<double,25> prep{},base{},overlay{};
   const auto t=Clock::now(); std::vector<std::jthread> workers;
   for(int i=0;i<threads;++i)workers.emplace_back([&]{
     for(int col;(col=next.fetch_add(1))<25;){
       const int x=sx+col%5,z=sz+col/5;
       const auto start=Clock::now();
       auto p=g.prepare_chunk_column(x,z,ys);
       const auto ready=Clock::now();
       for(int y=0;y<5;++y){auto c=std::make_unique<Chunk>(x,cy+y,z,g);g.generate_prepared_chunk(p,y,*c);chunks[col*5+y]=std::move(c);}
       const auto terrain=Clock::now();
       for(int y=0;y<5;++y)chunks[col*5+y]->finish_generation(false,true);
       const auto done=Clock::now();
       const auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
       prep[col]=ms(ready-start);base[col]=ms(terrain-ready);overlay[col]=ms(done-terrain);
     }
   });
   workers.clear();
   const double ms=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
   uint64_t h=1469598103934665603ull;size_t bytes=0,large=0,maxb=0,dedup=0;
   std::unordered_set<const std::vector<uint64_t>*> shared;
   std::array<Block_ID,32768> voxels;std::array<uint8_t,32768> meta;
   for(const auto& c:chunks){ const auto& q=c->get_blocks();const auto n=q.memory_bytes();bytes+=n;large+=(n>2048);maxb=std::max(maxb,n);
     if(const auto* payload=q.shared_word_payload();payload&&!shared.insert(payload).second)dedup+=payload->size()*8;
     q.unpack(voxels.data());q.unpack_meta(meta.data());for(auto v:voxels)h=(h^v)*1099511628211ull;for(auto v:meta)h=(h^v)*1099511628211ull;
   }
   const auto total=[](const auto& a){double r=0;for(auto v:a)r+=v;return r;};
   std::printf("RESULT cy=%d threads=%d run=%d wall=%.3f summedPrep=%.3f material=%.3f final=%.3f bytes=%zu peak=%zu over2KiB=%zu sharedSaved=%zu chunkObject=%zu hash=%llu\n",cy,threads,run,ms,total(prep),total(base),total(overlay),bytes,maxb,large,dedup,sizeof(Chunk),(unsigned long long)h);std::fflush(stdout);
 }
 return 0;
}
