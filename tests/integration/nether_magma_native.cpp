#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Nether_Magma.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
using B=Block_Types;using Clock=std::chrono::steady_clock;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static void write(std::ofstream& f,const std::vector<uint32_t>& v){
    uint32_t n=uint32_t(v.size());f.write(reinterpret_cast<const char*>(&n),4);
    f.write(reinterpret_cast<const char*>(v.data()),std::streamsize(v.size()*4));ck(bool(f),"write");
}
static bool is_magma(uint32_t w){return !(w>>31)&&B(uint16_t(w))==Magma_Block::block;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    // Synthetic surfaces: negative world coordinates, aligned sections,
    // only exposed host, no writes in spawn area or other vertical sections.
    auto flat=[](int,int y,int){return y==31?B::Nether_Rock:B::Air;};
    unsigned empty=0;Nether_Magma::emit(31337,0,0,0,flat,[&](int,int,int){++empty;});ck(!empty,"spawn safe");
    std::ofstream f(argv[1],std::ios::binary);constexpr uint32_t cases=12;f.write(reinterpret_cast<const char*>(&cases),4);
    size_t emitted=0,writes=0,materialized=0,sectionsChecked=0,negative=0;double overlayUs=0;
    for(uint32_t seed:{31337u,42u}){
      World_Generator g("Classic",seed,Dimension_Id::Nether);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
      unsigned selected=0;
      for(int z=-8;z<=8&&selected<6;++z)for(int x=-8;x<=8&&selected<6;++x)for(int y=0;y<=1&&selected<6;++y){
        std::vector<uint32_t> expected;
        auto t=Clock::now();
        Nether_Magma::emit(seed,x*32,y*32,z*32,[&](int i,int j,int k){return g.get_block(i,j,k);},
          [&](int i,int j,int k){const auto lx=i-x*32,ly=j-y*32,lz=k-z*32;
            ck(lx>=0&&lx<32&&ly>=0&&ly<32&&lz>=0&&lz<32,"exact section clipping");
            ck(Nether_Magma::host(g.get_block(i,j,k))&&Nether_Magma::exposed(g.get_block(i,j+1,k)),"natural exposed host");
            expected.push_back(uint32_t(Magma_Block::block)|(uint32_t(lx)<<16)|(uint32_t(lz)<<21)|(uint32_t(ly)<<26));
          });
        overlayUs+=std::chrono::duration<double,std::micro>(Clock::now()-t).count();++sectionsChecked;
        if(expected.empty())continue;
        ck(std::set<uint32_t>(expected.begin(),expected.end()).size()==expected.size(),"no duplicate patches");
        std::vector<uint32_t> actual,native;Generation_Overlay a(x,y,z,actual),b(x,y,z,native,nullptr,nullptr,true);
        collect_generation_overlay(g,a);collect_generation_overlay(g,b);
        std::vector<uint32_t> ac,na;std::copy_if(actual.begin(),actual.end(),std::back_inserter(ac),is_magma);std::copy_if(native.begin(),native.end(),std::back_inserter(na),is_magma);
        ck(ac==expected&&na==expected,"same ordered actual production overlay");
        Chunk chunk(x,y,z,g);auto prep=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(prep,0,chunk);
        std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());std::vector<uint32_t> words(16384);
        for(size_t i=0;i<words.size();++i)words[i]=uint32_t(base[2*i])|(uint32_t(base[2*i+1])<<16u);
        for(auto w:expected)ck(Nether_Magma::host(B(base[(w>>16)&32767u])),"real base material preserved until overlay");
        write(f,words);write(f,expected);chunk.finish_generation(false,true);
        unsigned retained=0;
        for(auto w:expected){int lx=(w>>16)&31,ly=(w>>26)&31,lz=(w>>21)&31;if(chunk.get_block(lx,ly,lz)==Magma_Block::block)++retained;}
        ck(retained>0,"natural generated magma actually persists");
        materialized+=retained;writes+=expected.size();++selected;++emitted;negative+=x<0||z<0;
        std::cout<<"seed="<<seed<<" section="<<x<<','<<y<<','<<z<<" writes="<<expected.size()<<" actual="<<retained<<'\n';
      }
      ck(selected==6,"six natural sections per seed");
    }
    ck(emitted==cases&&negative>0&&writes>=24&&materialized>=24,"real natural ore patches across seeds");
    std::cout<<"PASS "<<emitted<<" generated Nether sections; ordered writes="<<writes<<" materialized="<<materialized
      <<" sample_sections="<<sectionsChecked<<" mean_patch_scan_us="<<overlayUs/sectionsChecked<<"\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
