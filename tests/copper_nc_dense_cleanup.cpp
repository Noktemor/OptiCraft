#include "fixtures/Copper_Boundary_Fixture.h"
template<class T> concept HasCleanupMetric = requires(const T& manager) { manager.nc_cleanup_scanned_last_step(); };

int main(){
  int total=0,passed=0;
  constexpr int active=1920, sleeping=112;
  World world;
  world.loaded_chunks.insert({0,0,0});
  std::ostringstream snapshot;
  snapshot<<"OC_COPPER 8 "<<(active+sleeping+100)<<" 0 0\n";
  auto pos=[&](int i)->K{
    if(i<active)return {1+i%30,(i/30)%32,(i/960)%2};
    const int j=i-active;const int local=j%(sleeping/2);return {(j<sleeping/2?64:96)+(local%30), local/30, 1};
  };
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"N "<<p[0]<<" "<<p[1]<<" "<<p[2]<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"I "<<p[0]<<" "<<p[1]<<" "<<p[2]<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"W "<<p[0]<<" "<<p[1]<<" "<<p[2]<<" "<<i<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"E "<<p[0]<<" "<<p[1]<<" "<<p[2]<<" "<<p[0]-1<<" "<<p[1]<<" "<<p[2]<<" "<<i<<" -1\n";}
  snapshot<<"END\n";
  Logic_Manager logic;
  std::istringstream source(snapshot.str());
  check(logic.load(source),"dense shared-chunk journal accepted",total,passed);
  for(int i=0;i<active;++i){auto p=pos(i);world.set({p[0],p[1],p[2]},Block_Types::Repeater);}
  auto access=world.access();
  check(logic.pending_neighbor_deliveries()==active+sleeping,"all deliveries present before tick",total,passed);
  const auto before=std::chrono::steady_clock::now();
  logic.step(access);
  const double first_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count();
  std::cout<<"BENCH_DENSE_CLEANUP_US "<<first_us<<"\n";
  if constexpr(HasCleanupMetric<Logic_Manager>){
    const auto visited=logic.nc_cleanup_scanned_last_step();
    std::cout<<"DENSE_CLEANUP_ROWS_VISITED "<<visited<<"\n";
    check(visited<=active,"each chunk's NC journal scanned no more than once",total,passed);
  }
  check(logic.pending_neighbor_deliveries()==sleeping,"one chunk consumed, dormant deliveries preserved",total,passed);
  std::ostringstream saved;logic.save(saved);
  auto s=saved.str();
  size_t e_count=0,w_count=0;
  {std::istringstream reader(s);std::string line;while(std::getline(reader,line)){
      if(line.starts_with("E "))++e_count;else if(line.starts_with("W "))++w_count;}}
  check(e_count==sleeping,"consumed events absent from persisted journal",total,passed);
  check(w_count==sleeping,"only dormant NC wakes persist",total,passed);
  Logic_Manager restored;std::istringstream saved_in(s);
  check(restored.load(saved_in),"dense journal snapshot loads",total,passed);
  std::ostringstream saved_again;restored.save(saved_again);
  check(s==saved_again.str(),"dense journal snapshot roundtrips byte identical",total,passed);
  uint64_t hash=1469598103934665603ull;
  for(unsigned char c:s){hash^=c;hash*=1099511628211ull;}
  std::cout<<"DENSE_SNAPSHOT_HASH "<<hash<<"\n";
  for(int tick=0;tick<10;++tick)logic.step(access);
  check(logic.pending_neighbor_deliveries()==sleeping,"compaction preserves dormant events",total,passed);
  {std::ostringstream later;logic.save(later);
  auto only_nc=[](const std::string& text){std::istringstream in(text);std::string line,out;while(std::getline(in,line))if(line.starts_with("E ")||line.starts_with("W "))out+=line+"\n";return out;};
  check(only_nc(later.str())==only_nc(s),"physical compaction preserves NC entries",total,passed);}
  // Wake half of the dormant recipients in one additional loaded chunk.
  world.loaded_chunks.insert({2,0,0});
  for(int i=active;i<active+sleeping/2;++i){auto p=pos(i);world.set({p[0],p[1],p[2]},Block_Types::Repeater);}
  logic.step(access);
  check(logic.pending_neighbor_deliveries()==sleeping/2,"reload consumes exact dormant subset",total,passed);
  {std::ostringstream later;logic.save(later);std::istringstream verify(later.str());
   Logic_Manager replay;check(replay.load(verify),"reloaded partial journal is valid",total,passed);}
  std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
  return passed==total?0:1;
}
