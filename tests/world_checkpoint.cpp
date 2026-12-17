#include "world/storage/World_File.h"
#include "world/storage/Atomic_File.h"
#include "world/blocks/Deferred_Break_Effects.h"
#if __has_include("world/storage/World_Checkpoint.h")
#include "world/storage/World_Checkpoint.h"
#define HAVE_TX 1
#else
#define HAVE_TX 0
// Baseline adapter: old Game writes directly to world root, no commit barrier.
class World_Checkpoint {
    std::filesystem::path root_;
public:
    bool open(const std::filesystem::path& p){root_=p;return true;}
    void close(){root_.clear();}
    auto working() const{return root_;}
    static auto metadata(const std::filesystem::path& p){return p/"world.json";}
    bool commit() const{return true;}
};
#endif
#include <chrono>
#include <iostream>
#include <thread>
#include <atomic>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
static int sync_calls=0, crash_on_sync=0, fail_on_sync=0;
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd){
    ++sync_calls;if(sync_calls==fail_on_sync){errno=EIO;return -1;}
    const int r=__real_fsync(fd);if(sync_calls==crash_on_sync && r==0)_exit(81);return r;
}
#endif
namespace fs=std::filesystem;
static int total=0,failed=0;
static void check(bool ok,const std::string& name){++total;failed+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static bool text(const fs::path& p,const std::string& s){return Atomic_File::replace(p,[&](std::ostream& out){out<<s;});}
static std::string read(const fs::path& p){std::ifstream in(p);return {std::istreambuf_iterator<char>(in),{}};}
static bool write_chunk(const fs::path& root,int rev){World_File f(root/"world.json");Chunk_Block_Grid g;g.fill(rev==1?Block_Types::Stone:Block_Types::Dirt);g.set_meta(1,2,3,uint8_t(rev));return f.save_chunk(1,2,3,"Classic",g);}
static bool write_breaks(const fs::path& root,int rev){
 Deferred_Break_Effects source,destination;
 if(!source.admit({31,rev,4},0,rev==1)||!destination.admit({-32,rev,7},6,rev==2))return false;
 return Atomic_File::replace(root/"deferred_breaks.txt",[&](std::ostream& o){source.save(o);})&&Atomic_File::replace(root/"deferred_breaks_nether.txt",[&](std::ostream& o){destination.save(o);});
}
static bool matches_breaks(const fs::path& root,int rev){
 Deferred_Break_Effects source,destination;std::ifstream a(root/"deferred_breaks.txt"),b(root/"deferred_breaks_nether.txt");
 if(!source.load(a)||!destination.load(b)||source.size()!=1||destination.size()!=1)return false;
 bool ok=true;source.retry([&](auto p,int index,bool drops){ok&=p==glm::ivec3(31,rev,4)&&index==0&&drops==(rev==1);return Deferred_Break_Effects::Result::Done;});
 destination.retry([&](auto p,int index,bool drops){ok&=p==glm::ivec3(-32,rev,7)&&index==6&&drops==(rev==2);return Deferred_Break_Effects::Result::Done;});return ok;
}
static bool write_state(const fs::path& root,int rev){World_File f(root/"world.json");World_Settings s;s.name="checkpoint";s.has_player_position=true;s.player_x=float(rev);s.dimension=rev==1?"overworld":"nether";const auto r=std::to_string(rev);return write_chunk(root,rev)&&text(root/"inventory.txt",r)&&text(root/"block_entities_Classic.json",r)&&text(root/"pets.txt",rev==1?"pet":"")&&text(root/"pets_nether.txt",rev==1?"":"pet")&&text(root/"dropped_items.txt",rev==1?"drops-source-1":"drops-source-2")&&text(root/"dropped_items_nether.txt",rev==1?"drops-destination-1":"drops-destination-2")&&write_breaks(root,rev)&&f.save(s);}
static bool matches(const fs::path& root,int rev){World_File f(root/"world.json");World_Settings s;Chunk_Block_Grid g;const auto r=std::to_string(rev);return f.load(s)&&s.player_x==float(rev)&&s.dimension==(rev==1?"overworld":"nether")&&f.load_chunk(1,2,3,"Classic",g)&&g.get(0,0,0)==(rev==1?Block_Types::Stone:Block_Types::Dirt)&&g.get_meta(1,2,3)==rev&&read(root/"inventory.txt")==r&&read(root/"block_entities_Classic.json")==r&&read(root/"pets.txt")== (rev==1?"pet":"")&&read(root/"pets_nether.txt")== (rev==1?"":"pet")&&read(root/"dropped_items.txt")== (rev==1?"drops-source-1":"drops-source-2")&&read(root/"dropped_items_nether.txt")== (rev==1?"drops-destination-1":"drops-destination-2")&&matches_breaks(root,rev);}
static bool publish(World_Checkpoint& tx){
#if HAVE_TX
 World_File f(tx.working()/"world.json");return f.checkpoint([&]{return tx.commit();});
#else
 return tx.commit();
#endif
}
static void close(World_Checkpoint& tx){Region_File::forget_under(tx.working());tx.close();}
static bool recover(const fs::path& root,int rev){World_Checkpoint tx;if(!tx.open(root))return false;const bool ok=matches(tx.working(),rev);close(tx);return ok;}
static bool coherent(const fs::path& root){World_Checkpoint tx;if(!tx.open(root))return false;const bool ok=matches(tx.working(),1)||matches(tx.working(),2);close(tx);return ok;}
int main(){
 const auto base=fs::temp_directory_path()/("opticraft-world-tx-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(base);
 const auto setup=[&](const fs::path& root){fs::create_directories(root);const bool ok=write_state(root,1);Region_File::forget_under(root);return ok;};
 const auto root=base/"main";check(setup(root),"legacy world fixture");World_Checkpoint tx;check(tx.open(root)&&matches(tx.working(),1),"existing world opens with all state");
 {World_Checkpoint second;check(!second.open(root),"exclusive world session");}
 check(write_chunk(tx.working(),2)&&text(tx.working()/"inventory.txt","2")&&text(tx.working()/"dropped_items.txt","unpublished-loot")&&write_breaks(tx.working(),2),"partial live update fixture");
 check(read(World_Checkpoint::metadata(root).parent_path()/"inventory.txt")=="1","menu sees only committed state");
 close(tx);check(recover(root,1),"partial update discarded; chunk, inventory, entities and pets consistent");
 check(tx.open(root)&&write_state(tx.working(),2)&&publish(tx),"publish full world revision");close(tx);check(recover(root,2),"new complete revision survives reopen");
 check(read(root/"inventory.txt")=="1","legacy original preserved after migration");
 check(tx.open(root)&&write_state(tx.working(),1)&&publish(tx),"publish another revision");close(tx);check(recover(root,1),"alternate slot publishes and restores latest revision");
 check(tx.open(root)&&text(tx.working()/"pets.txt",""),"portal departure staged");close(tx);check(recover(root,1),"interrupted portal retains pet in source dimension");
 check(tx.open(root)&&write_chunk(tx.working(),2),"mutate work after checkpoint");close(tx);check(recover(root,1),"checkpoint region remains immutable");
 check(tx.open(root)&&text(tx.working()/"new.txt","new"),"new file staged");fs::remove(tx.working()/"pets.txt");close(tx);
 check(tx.open(root)&&!fs::exists(tx.working()/"new.txt")&&read(tx.working()/"pets.txt")=="pet","recovery restores exact file set");close(tx);
#if HAVE_TX
 const auto rollback=base/"rollback";check(setup(rollback)&&tx.open(rollback),"in-session rollback fixture");
 const auto original=tx.diagnostic_base();
 check(original.has_value()&&write_state(tx.working(),2),"unpublished destination staged");
 auto mismatch=*original;mismatch.tree^=1u;
 check(!tx.restore_current(mismatch)&&matches(tx.working(),2),"wrong rollback digest leaves work and lock untouched");
 Region_File::forget_under(tx.working());
 check(tx.restore_current(*original)&&matches(tx.working(),1),"restore exact source in the same session");
 {World_Checkpoint other;check(!other.open(rollback),"rollback retains the exclusive lock");}
 check(matches(rollback/".world_tx"/"uncommitted",2),"partial work survives for manual recovery");
 close(tx);
#endif
 const auto bad=base/"bad";check(setup(bad)&&tx.open(bad),"failed publication fixture");check(write_state(tx.working(),2),"complete state before failed publication");
 std::error_code ec;fs::create_symlink(tx.working()/"inventory.txt",tx.working()/"unsupported",ec);
 if(!ec){check(!publish(tx),"unsupported file rejects publication");fs::remove(tx.working()/"unsupported",ec);}
 close(tx);check(recover(bad,1),"failed publication keeps old state");
#ifndef _WIN32
 const auto interrupted=base/"process";check(setup(interrupted),"process crash fixture");
 pid_t child=fork();if(child==0){World_Checkpoint c;if(!c.open(interrupted)||!write_chunk(c.working(),2)||!text(c.working()/"pets.txt",""))_exit(2);_exit(81);}
 int status=0;check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81,"process exits without destructors midway through save");check(recover(interrupted,1),"process crash recovers last complete revision");
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 const auto probe=base/"probe";check(setup(probe)&&tx.open(probe),"fault sweep fixture");
 check(matches(tx.working(),1),"fault sweep starts from complete state");
 sync_calls=0;const bool probe_ok=write_state(tx.working(),2)&&publish(tx);const int calls=sync_calls;
 check(probe_ok&&calls>0,"measure actual sync boundaries");close(tx);
 int crashes=0,consistent=0,reported=0,failed_consistent=0;
 for(int i=1;i<=calls;++i){const auto path=base/("crash-"+std::to_string(i));if(!setup(path))continue;
 child=fork();if(child==0){World_Checkpoint c;if(!c.open(path))_exit(2);
 sync_calls=0;crash_on_sync=i;if(write_state(c.working(),2))publish(c);
 _exit(82);}
 status=0;if(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81){++crashes;if(coherent(path))++consistent;}
 const auto err=base/("fail-"+std::to_string(i));if(!setup(err)||!tx.open(err))continue;
 sync_calls=0;fail_on_sync=i;bool ok=write_state(tx.working(),2)&&publish(tx);
 fail_on_sync=0;reported+=!ok;close(tx);failed_consistent+=coherent(err);
 }
 std::cout<<"FAULT_SWEEP sync_points="<<calls<<" crashes="<<crashes<<" coherent="<<consistent<<" reported_errors="<<reported<<" coherent_after_error="<<failed_consistent<<'\n';
 check(crashes==calls&&consistent==calls,"all forced crashes recover a complete old or new revision");check(reported==calls&&failed_consistent==calls,"all sync failures reported and coherent after reopen");
#endif
 const auto salvage=base/"salvage";check(setup(salvage)&&tx.open(salvage)&&text(tx.working()/"inventory.txt","unsaved"),"salvage fixture");close(tx);
 check(tx.open(salvage)&&read(tx.working()/"inventory.txt")=="1"&&read(salvage/".world_tx"/"uncommitted"/"inventory.txt")=="unsaved","interrupted work retained separately for manual salvage");
#if HAVE_TX
 Region_File::forget_under(tx.working());tx.retire_work();check(!fs::exists(tx.working()),"clean close retires only work, not committed state");tx.close();
#else
 check(!fs::exists(tx.working()),"clean close retires only work, not committed state");close(tx);
#endif
 check(recover(salvage,1),"published revision survives cleanup of work");
 const auto race=base/"race";check(setup(race)&&tx.open(race),"concurrent region fixture");std::atomic<bool> entered=false,finished=false;
#if HAVE_TX
 World_File f(tx.working()/"world.json");auto region=Region_File::get(f.get_region_path("Classic"));Chunk_Block_Grid g;g.fill(Block_Types::Dirt);std::thread writer;bool excluded=false;
 const bool frozen=f.checkpoint([&]{writer=std::thread([&]{entered=true;region->write({1,2,3},g);finished=true;});while(!entered)std::this_thread::yield();std::this_thread::sleep_for(std::chrono::milliseconds(40));excluded=!finished;return tx.commit();});if(writer.joinable())writer.join();region.reset();check(frozen&&excluded&&finished,"region writer waits until snapshot publication");
#else
 std::thread writer([&]{entered=true;write_chunk(tx.working(),2);finished=true;});writer.join();check(!finished,"region writer waits until snapshot publication");
#endif
 close(tx);check(recover(race,1),"concurrent work write not visible in checkpoint");
 fs::remove_all(base);std::cout<<"RESULT "<<total-failed<<"/"<<total<<" passed\n";return failed?1:0;
}
