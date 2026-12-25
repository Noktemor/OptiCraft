#include "fixtures/Copper_Boundary_Fixture.h"

int main(){
 int total=0,passed=0;
 constexpr int dormant=12000;
 std::ostringstream snapshot;
 snapshot<<"OC_COPPER 8 "<<(dormant+100)<<" 0 0\n";
 // Sleeping recipients of previously delivered NC events; every W is the
 // first E sequence. Same target has exactly one E in this scenario.
 snapshot<<"N 1 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"N "<<(i+100)*32+2<<" 0 0\n";
 snapshot<<"I 1 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"I "<<(i+100)*32+2<<" 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"W "<<(i+100)*32+2<<" 0 0 "<<i<<"\n";
 for(int i=0;i<dormant;++i) snapshot<<"E "<<(i+100)*32+2<<" 0 0 "<<(i+100)*32+1<<" 0 0 "<<i<<" 15\n";
 snapshot<<"END\n";
 Logic_Manager logic;
 std::istringstream input(snapshot.str());
 check(logic.load(input),"load twelve thousand dormant NC deliveries",total,passed);
 World world;world.loaded_chunks.insert({0,0,0});world.set({1,0,0},Block_Types::Repeater);auto access=world.access();
 check(logic.pending_neighbor_deliveries()==dormant,"all sleeping deliveries preserved",total,passed);
 std::vector<double> elapsed;
 for(int i=0;i<12;++i){auto start=std::chrono::steady_clock::now();logic.step(access);
  elapsed.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());}
 std::sort(elapsed.begin(),elapsed.end());
 std::cout<<"BENCH_NC_SLEEPING count="<<dormant<<" median_us="<<elapsed[6]<<" p95_us="<<elapsed.back()<<" loaded_calls="<<world.load_calls<<"\n";
 check(world.load_calls<1000,"dormant NCs do not trigger per-tick loaded queries",total,passed);
 check(logic.pending_neighbor_deliveries()==dormant,"sleeping delivery count stable across ticks",total,passed);
 std::ostringstream saved;logic.save(saved);
 Logic_Manager restored;std::istringstream saved_in(saved.str());
 check(restored.load(saved_in),"save and restore full dormant journal",total,passed);
 std::ostringstream roundtrip;restored.save(roundtrip);
 check(saved.str()==roundtrip.str(),"byte-identical snapshot roundtrip",total,passed);
 // Re-enable a sleeping recipient; it must consume exactly that event.
 glm::ivec3 receiver{100*32+2,0,0};
 world.loaded_chunks.insert(ck(receiver));world.set(receiver,Block_Types::Repeater);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()<dormant,"reloaded NC is consumed",total,passed);
 std::ostringstream reactivated;logic.save(reactivated);
 check(reactivated.str().find("E 3202 0 0 ")==std::string::npos,"reactivated entry is absent from save",total,passed);
 check(logic.pending_neighbor_deliveries()>=dormant-2,"other sleeping deliveries survive",total,passed);
 // Verify a second pass and snapshot after physical cleanup.
 Logic_Manager replay;std::istringstream after(reactivated.str());
 check(replay.load(after),"snapshot with consumed delivery loads",total,passed);
 std::ostringstream replayed;replay.save(replayed);
 check(replayed.str()==reactivated.str(),"snapshot after consumption identical",total,passed);
 // 16k duplicate deliveries to an active repeater. The first wake is
 // coalesced but every E is recorded, consumed, and eventually compacted.
 world.set({1,0,0},Block_Types::Repeater);
 world.set({0,0,0},Block_Types::Lever_On);
 constexpr int repeats=16000;
 for(int i=0;i<repeats;++i)logic.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
 const size_t before=logic.pending_neighbor_deliveries();
 check(before==dormant-1+repeats,"repeated NC deliveries are not silently coalesced",total,passed);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-1,"active NC drained without losing sleeping deliveries",total,passed);
 std::ostringstream compacted;logic.save(compacted);
 check(compacted.str().find("E 1 0 0 ")==std::string::npos,
       "consumed duplicates removed from persisted journal",total,passed);
 Logic_Manager after_compaction;
 std::istringstream compacted_input(compacted.str());
 check(after_compaction.load(compacted_input),"compacted NC journal snapshot loads",total,passed);
 uint64_t compacted_hash=1469598103934665603ull;
 for(unsigned char c:compacted.str()){compacted_hash^=c;compacted_hash*=1099511628211ull;}
 std::cout<<"COMPACTED_SNAPSHOT_HASH "<<compacted_hash<<"\n";
 std::ostringstream roundtrip2;after_compaction.save(roundtrip2);
 check(compacted.str()==roundtrip2.str(),"compacted snapshot roundtrip exact",total,passed);
 // Rebuilding indexes must preserve the next live notification as well.
 logic.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
 check(logic.pending_neighbor_deliveries()==dormant,
       "new delivery accepted after compaction",total,passed);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-1,
       "new delivery consumed after compaction",total,passed);
 // A later sleeping chunk can still be restored with its exact pending E.
 glm::ivec3 second{101*32+2,0,0};
 world.loaded_chunks.insert(ck(second));world.set(second,Block_Types::Repeater);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-2,
       "unloaded journal index survives active churn",total,passed);
 std::ostringstream last;logic.save(last);
 uint64_t final_hash=1469598103934665603ull;
 for(unsigned char c:last.str()){final_hash^=c;final_hash*=1099511628211ull;}
 std::cout<<"FINAL_NC_HASH "<<final_hash<<"\n";
 std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
