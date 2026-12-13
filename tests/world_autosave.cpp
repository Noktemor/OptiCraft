#include "world/storage/World_Checkpoint.h"
#include "world/storage/World_File.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
static std::thread::id owner;
static std::atomic<int> background_fault{0}; // 1=EIO, 2=process crash
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd){
    if(std::this_thread::get_id()!=owner){
        const int mode=background_fault.exchange(0);
        if(mode==1){errno=EIO;return -1;}
        if(mode==2)_exit(81);
    }
    return __real_fsync(fd);
}
#endif
namespace fs=std::filesystem;
static int passed=0,total=0;
static void check(bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static std::string read(const fs::path& p){std::ifstream in(p);return {std::istreambuf_iterator<char>(in),{}};}
static bool write(const fs::path& p,int n){return Atomic_File::replace(p,[&](std::ostream& o){o<<n;});}
static bool state(const fs::path& dir,int n){
    World_File f(dir/"world.json");World_Settings s;s.name="autosave";s.player_x=float(n);s.has_player_position=true;
    Chunk_Block_Grid grid;grid.fill(n%2?Block_Types::Stone:Block_Types::Dirt);grid.set_meta(1,2,3,uint8_t(n));
    return f.save(s)&&write(dir/"inventory.txt",n)&&write(dir/"pets.txt",n)&&f.save_chunk(0,0,0,"Classic",grid);
}
static bool matches(const fs::path& dir,int n){
    World_File f(dir/"world.json");World_Settings s;Chunk_Block_Grid grid;
    return f.load(s)&&s.player_x==float(n)&&read(dir/"inventory.txt")==std::to_string(n)&&read(dir/"pets.txt")==std::to_string(n)&&
        f.load_chunk(0,0,0,"Classic",grid)&&grid.get(0,0,0)==(n%2?Block_Types::Stone:Block_Types::Dirt)&&grid.get_meta(1,2,3)==n;
}
static bool published_matches(const fs::path& root,int n){
    // The game menu reads metadata only. Test-only region readers must not retain
    // a cached stream into an immutable slot that can be recycled by a later commit.
    const auto dir=World_Checkpoint::metadata(root).parent_path();
    if(dir.empty())return false;
    Region_File::forget_under(dir);
    const bool ok=matches(dir,n);
    Region_File::forget_under(dir);
    return ok;
}
static bool capture(World_Checkpoint& cp){World_File f(cp.working()/"world.json");return f.checkpoint([&]{return cp.start_background();});}
static bool commit(World_Checkpoint& cp){World_File f(cp.working()/"world.json");return f.checkpoint([&]{return cp.commit();});}
static void close(World_Checkpoint& cp){Region_File::forget_under(cp.working());cp.close();}
int main(){
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
    owner=std::this_thread::get_id();
#endif
    const auto root=fs::temp_directory_path()/ ("opticraft-autosave-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);check(state(root,1),"legacy state");Region_File::forget_under(root);
    World_Checkpoint cp;check(cp.open(root)&&matches(cp.working(),1),"open verified initial state");
    check(state(cp.working(),2)&&capture(cp),"capture complete revision");
    check(cp.background_pending()&&!capture(cp),"single outstanding background revision");
    check(state(cp.working(),3),"live region and gameplay files change after snapshot");
    check(cp.wait_background()==true,"background publication confirmed");
    check(published_matches(root,2),"published snapshot remains revision 2, not mixed with revision 3");
    check(matches(cp.working(),3),"live work remains revision 3");
    check(!cp.background_pending()&&!cp.poll_background().has_value(),"completion consumed exactly once");
    check(!fs::exists(root/".world_tx"/"autosave-stage"),"stage cleaned after publication");
    check(capture(cp)&&state(cp.working(),4)&&commit(cp),"explicit save joins older publication and commits newer state");
    close(cp);check(cp.open(root)&&matches(cp.working(),4),"newest state recovers after close");
    check(state(cp.working(),5)&&capture(cp),"background save before close");
    close(cp);check(cp.open(root)&&matches(cp.working(),5),"close drains before unlocking session");
    check(state(cp.working(),6),"new mutable state");
#ifndef _WIN32
    fs::create_symlink(cp.working()/"inventory.txt",cp.working()/"unsupported");
    check(!capture(cp)&&!cp.background_pending(),"unsupported file fails capture without queuing partial revision");
    fs::remove(cp.working()/"unsupported");
#endif
    check(published_matches(root,5),"failed capture preserves previously published revision");
    check(capture(cp)&&cp.wait_background()==true,"retry succeeds after capture failure");
    check(state(cp.working(),7)&&capture(cp),"pollable background job");
    std::optional<bool> result;for(int i=0;i<500&&!result.has_value();++i){result=cp.poll_background();if(!result)std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    check(result==true,"nonblocking polling observes completion");
    close(cp);
    // An abandoned stage alone must never be treated as a published checkpoint.
    const auto stage=root/".world_tx"/"autosave-stage";fs::create_directory(stage);check(state(stage,8),"abandoned complete stage fixture");Region_File::forget_under(stage);
    check(cp.open(root)&&matches(cp.working(),7),"abandoned stage ignored by recovery");
    check(state(cp.working(),9)&&capture(cp)&&cp.wait_background()==true,"stale stage removed and newer snapshot published");
    close(cp);check(cp.open(root)&&matches(cp.working(),9),"latest confirmed snapshot restored");close(cp);
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
    check(cp.open(root)&&state(cp.working(),10),"background disk-fault fixture");
    background_fault=1;
    check(capture(cp)&&cp.wait_background()==false,"background EIO reports unsuccessful publication");
    check(published_matches(root,9),"EIO leaves confirmed previous revision intact");
    check(capture(cp)&&cp.wait_background()==true,"background retry after EIO succeeds");
    close(cp);
    const pid_t child=fork();
    if(child==0){
        owner=std::this_thread::get_id();World_Checkpoint crashed;
        if(!crashed.open(root)||!state(crashed.working(),11))_exit(2);
        background_fault=2;
        if(!capture(crashed))_exit(3);
        crashed.wait_background();_exit(4);
    }
    int status=0;
    check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81,"abrupt termination during background commit");
    check(cp.open(root)&&matches(cp.working(),10),"restart recovers last confirmed state, not abandoned stage");close(cp);
#endif
    fs::remove_all(root);std::cout<<passed<<'/'<<total<<'\n';return passed!=total;
}
