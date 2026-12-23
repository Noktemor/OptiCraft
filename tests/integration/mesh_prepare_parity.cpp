#include "world/chunks/Chunk.h"
#include "world/fluids/Waterlogged.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <fstream>
using Clock=std::chrono::steady_clock;
int main(int argc,char** argv) {
    using B=Block_Types;
    const int repeat=argc>1?std::stoi(argv[1]):1;
    std::ofstream dump;if(argc>2)dump.open(argv[2],std::ios::binary);
    if(Atlas_Registry::get_instance().load_all("assets/atlases",false)==0)return 1;
    struct Fixture {Chunk_Block_Grid block;int x{},y{},z{};bool generated{};};
    std::vector<Fixture> fixtures;
    for(uint32_t seed:{0u,31337u,0xfedcba98u}){
      World_Generator gen("Classic",seed,Dimension_Id::Overworld);gen.set_generation_algorithm(8);
      const std::vector<int> ys={-2,0,1,2,3,4};
      for(auto [x,z]:{std::pair{0,0},std::pair{8,-9},std::pair{-2,-3},std::pair{33,57}}){
        auto col=gen.prepare_chunk_column(x,z,ys);
        for(size_t i=0;i<ys.size();++i){
          auto& f=fixtures.emplace_back();f.x=x;f.y=ys[i];f.z=z;f.generated=true;
          gen.generate_prepared_chunk(col,i,f.block);
          std::vector<uint32_t> cmds;Generation_Overlay o(x,f.y,z,cmds);
          collect_generation_overlay(gen,o);
          o.replay([&](int x,int y,int z,B b){f.block.set(x,y,z,b);},[&](int x,int y,int z,uint8_t m){f.block.set_meta(x,y,z,m);});
        }
      }
    }
    for(uint32_t kind=0;kind<48;++kind){
      auto& f=fixtures.emplace_back();f.x=kind;uint32_t rng=305419896u^kind;
      std::array<Block_ID,32768> ids{};
      for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
        const unsigned local=y%8;
        const bool shell=x==0||x==31||z==0||z==31||local==0||local==7;
        B b=B::Air;
        if(kind<6)b=kind<3?(shell?B::Air:B::Stone):(shell?B::Stone:B::Air);
        else if(kind<12)b=(((x+y+z)&1)==0)?B::Air:B::Stone;
        else if(y<8+(kind%5)*4 || (rng%8==7)){
          switch(rng%9){case 0:b=B::Air;break;case 1:b=B::Water;break;case 2:b=B::Oak_Slab;break;case 3:b=B::Oak_Stairs;break;default:b=B::Stone;}
        }
        ids[(y*32+z)*32+x]=static_cast<Block_ID>(b);
      }
      f.block.assign_flat(ids.data());for(size_t i=0;i<ids.size();++i)
        if(ids[i]==uint16_t(B::Oak_Slab)||ids[i]==uint16_t(B::Oak_Stairs))f.block.set_meta_by_index(i,uint8_t(Waterlogged::bit|(i&3)));
    }
    uint64_t h=14695981039346656037ull;
    const auto feed=[&](auto v){if(dump.is_open())dump.write(reinterpret_cast<const char*>(&v),sizeof(v));h=(h^uint64_t(v))*1099511628211ull;};
    Chunk_Light_Grid light;Chunk_Block_Faces bf;Chunk_Light_Faces lf;
    for(int round=0;round<repeat;++round){
      double totals[2][3]{};size_t words=0;
      for(const auto& f:fixtures)for(int i=0;i<3;++i){
        const auto t=Clock::now();
        auto m=prepare_chunk_gpu_input(f.block,light,bf,lf,f.x,f.y,f.z,
           [](int x,int y,int z){return ((x^y^z)&3)?B::Air:B::Water;},
           [](int x,int y,int z){return uint8_t(x+y*3+z*7);},
           [](int x,int y,int z){return uint8_t((x^y^z)&7);},false,1<<i);
        totals[unsigned(!f.generated)][i]+=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        feed(m.gpu_kinds);feed(m.lod_stride);feed(m.gpu_words.size());words+=m.gpu_words.size();
        for(auto v:m.gpu_words)feed(v);
        for(const auto& v:m.gpu_channels)for(auto p:v)feed(p);
        for(const auto& a:m.sections){
          feed(a.kinds);feed(a.has_geometry);feed(std::bit_cast<uint32_t>(a.min_y));feed(std::bit_cast<uint32_t>(a.max_y));
          auto& c=a.conn;feed(unsigned(c.kind));feed(c.comp_count);for(auto v:c.face_begin)feed(v);
          feed(c.face_comps.size());for(auto q:c.face_comps){feed(q.comp);feed(q.mask);}
          feed(c.masks.size());for(auto v:c.masks)feed(v);
        }
      }
      std::printf("ROUND gen1=%.3f gen2=%.3f gen4=%.3f mixed1=%.3f mixed2=%.3f mixed4=%.3f words=%zu checksum=%016llx\n",totals[0][0],totals[0][1],totals[0][2],totals[1][0],totals[1][1],totals[1][2],words,(unsigned long long)h);
    }
}
