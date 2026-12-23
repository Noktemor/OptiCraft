#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <thread>
#include <barrier>
#include <exception>
#include <stdexcept>
#include <algorithm>
#include <sys/resource.h>
using Clock=std::chrono::steady_clock;
using ClockPoint=Clock::time_point;
static double ms(ClockPoint a,ClockPoint b=Clock::now()){return std::chrono::duration<double,std::milli>(b-a).count();}
struct Coord{int x,z;};
struct Row{double finish{},working{},cold{},prep{},fill{},overlay{};uint64_t hash{};};
int main(int argc,char**argv) try {
 if(argc!=5)throw std::runtime_error("Syntax: probe workers radius wrap|jumps gen");
 const int n=std::stoi(argv[1]),r=std::stoi(argv[2]);const std::string mode=argv[3];const uint32_t version=std::stoul(argv[4]);
 if(n<1||n>32||r<1||r>12||(mode!="wrap"&&mode!="jumps"))throw std::runtime_error("Invalid benchmark args");
 if(!Atlas_Registry::get_instance().load_all("assets/atlases",false))throw std::runtime_error("Missing atlases");
 World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(version);g.set_classic_landmarks(true);
 std::vector<Coord> cols={{0,0}};
 if(mode=="wrap"){
  for(int d=1;d<=r;++d)for(int z=-d;z<=d;++z)for(int x=-d;x<=d;++x)if(std::max(std::abs(x),std::abs(z))==d)cols.push_back({x,z});
 }else{
  for(int k=1;k<=r*2;++k)for(auto [dx,dz]:{Coord{0,0},Coord{1,0},Coord{0,1},Coord{1,1}})cols.push_back({k*137+dx,-k*197+dz});
 }
 const std::vector<int> ys={-3,-1,0,1,2,3};
 std::vector<Row> rows(cols.size());std::vector<std::exception_ptr> errors(n);std::atomic<size_t> cursor{}; ClockPoint start;
 std::barrier sync(n+1,[&]() noexcept { start=Clock::now(); });
 std::vector<std::jthread> workers;
 for(int wi=0;wi<n;++wi)workers.emplace_back([&,wi]{
  sync.arrive_and_wait();
  try{for(size_t i;(i=cursor.fetch_add(1,std::memory_order_relaxed))<cols.size();){
    auto [x,z]=cols[i];auto& m=rows[i];auto begin=Clock::now(),t=begin;
    g.prewarm_generation_region_for_chunk(x,z);m.cold=ms(t);t=Clock::now();
    auto column=g.prepare_chunk_column(x,z,ys);m.prep=ms(t);
    uint64_t h=14695981039346656037ull;
    for(size_t j=0;j<ys.size();++j){
      Chunk_Block_Grid grid;t=Clock::now();g.generate_prepared_chunk(column,j,grid);m.fill+=ms(t);
      std::vector<uint32_t> cmds;t=Clock::now();Generation_Overlay overlay(x,ys[j],z,cmds);collect_generation_overlay(g,overlay);
      std::array<Block_ID,32768> ids;grid.unpack(ids.data());
      std::array<uint8_t,32768> meta{};
      for(auto c:cmds){size_t k=(c>>16)&32767;if(c>>31)meta[k]=uint8_t(c);else{if(ids[k]!=Block_ID(c))meta[k]=0;ids[k]=Block_ID(c);}}
      m.overlay+=ms(t);
      for(size_t k=0;k<ids.size();++k)h=(h^(uint64_t(ids[k])|(uint64_t(meta[k])<<16)))*1099511628211ull;
    }
    m.hash=h;auto end=Clock::now();m.finish=ms(start,end);m.working=ms(begin,end);
  }}catch(...){errors[wi]=std::current_exception();}
 });
 sync.arrive_and_wait();workers.clear();
 for(auto e:errors)if(e)std::rethrow_exception(e);
 uint64_t h=14695981039346656037ull;std::vector<double> times,completion;
 for(size_t i=0;i<rows.size();++i){const auto& m=rows[i];times.push_back(m.working);completion.push_back(m.finish);h=(h^m.hash)*1099511628211ull;
   std::printf("ROW x=%d z=%d finish=%.3f work=%.3f cold=%.3f prep=%.3f fill=%.3f overlay=%.3f hash=%016llx\n",cols[i].x,cols[i].z,m.finish,m.working,m.cold,m.prep,m.fill,m.overlay,(unsigned long long)m.hash);}
 std::sort(times.begin(),times.end());std::sort(completion.begin(),completion.end());
 const auto quantile=[](const auto& v,size_t p){return v[(v.size()*p+99)/100-1];};
 const size_t discard=rows.size()/4;const double elapsed=completion.back(),tail=elapsed-completion[discard-1];
 const double tail_rate=(rows.size()-discard)*ys.size()*1000/tail;
 rusage u{};getrusage(RUSAGE_SELF,&u);
 std::printf("SUMMARY workers=%d mode=%s cols=%zu sections=%zu first_center_ms=%.3f first_ready_ms=%.3f p50_service_ms=%.3f p95_service_ms=%.3f p50_completion_ms=%.3f p95_completion_ms=%.3f elapsed_ms=%.3f overall_sec_rate=%.2f last75_sec_rate=%.2f peak_rss_kib=%ld checksum=%016llx\n",n,mode.c_str(),rows.size(),rows.size()*ys.size(),rows[0].finish,completion.front(),quantile(times,50),quantile(times,95),quantile(completion,50),quantile(completion,95),elapsed,rows.size()*ys.size()*1000/elapsed,tail_rate,u.ru_maxrss,(unsigned long long)h);
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
