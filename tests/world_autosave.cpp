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
#include <cstdio>
#include <cstring>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
static std::thread::id owner;
static std::atomic<int> background_fault{0};
static std::atomic<const char*> background_match{nullptr};
static bool is_fault_target(int fd) {
    const auto* match = background_match.load();
    if (!match) return true;
    char descriptor[40], path[4096];
    std::snprintf(descriptor, sizeof(descriptor), "/proc/self/fd/%d", fd);
    const auto length = ::readlink(descriptor, path, sizeof(path)-1);
    if (length < 0) return false;
    path[length] = '\0';
    return std::strstr(path, match) != nullptr;
}
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd){
    if(std::this_thread::get_id()!=owner && background_fault.load() && is_fault_target(fd)){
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
static bool capture(World_Checkpoint& cp) {
    if (cp.background_pending()) return false;
    World_File f(cp.working()/"world.json");
    return f.capture_checkpoint([&](Checkpoint_Region_Sources regions) {
        return cp.start_background(std::move(regions));
    });
}
static bool commit(World_Checkpoint& cp){World_File f(cp.working()/"world.json");return f.checkpoint([&]{return cp.commit();});}
static void close(World_Checkpoint& cp){Region_File::forget_under(cp.working());cp.close();}
// Останавливаем чтение снимка до серии реальных COW-записей. Без
// закрепления префикса старые слоты освобождаются и будут перезаписаны.
static void check_region_capture(World_Checkpoint& cp) {
    const auto work = cp.working();
    World_File file(work/"world.json");
    Chunk_Block_Grid before, after;
    before.fill(Block_Types::Stone);
    before.set_meta(1,2,3,39);
    after.fill(Block_Types::Dirt);
    const auto nether = "nether_Classic";
    const auto rift = "end_Classic";
    check(file.save_chunk(0,0,0,nether,before), "write Nether before the barrier");
    Region_File::forget_under(work); // существующий регион без открытого индекса
    const auto relative = fs::path("chunks/Hell.region");
    const auto hash_file = [](const fs::path& path) {
        Checkpoint_Integrity::Hash h;
        return Checkpoint_Integrity::file(path,h) ? h.value() : uint64_t{0};
    };
    const auto original = hash_file(work/relative);

    Checkpoint_Region_Sources pinned;
    check(file.capture_checkpoint([&](Checkpoint_Region_Sources sources) {
        pinned = std::move(sources);
        return pinned.contains(relative) && !pinned.contains("chunks/Rift.region");
    }), "capture unopened regions and omit an absent dimension");
    check(!file.capture_checkpoint([](Checkpoint_Region_Sources) { return true; }),
          "refuse a second pin for the same file");

    const World_File alias(work/"."/"world.json");
    bool wrote = true;
    for (uint8_t revision = 40; revision < 64; ++revision) {
        after.set_meta(1,2,3,revision);
        wrote &= alias.save_chunk(0,0,0,nether,after);
        wrote &= file.save_chunk(revision,0,0,nether,after);
    }
    check(wrote && file.save_chunk(0,0,0,rift,after), "live edits and lazy region creation continue while pin held");

    const auto copied_path = work.parent_path()/"pinned-region-test.bin";
    std::vector<char> buffer(256);
    if (pinned.contains(relative)) {
        check(pinned.at(relative).copy_to(copied_path,buffer), "materialize pinned image after 48 region writes");
        check(original != 0 && hash_file(copied_path)==original, "all pinned bytes including both OPCR headers stay identical");
        Chunk_Block_Grid grid;
        {
            Region_File copied(copied_path);
            check(copied.read({0,0,0},grid) && grid.get_meta(1,2,3)==39 &&
                  !copied.read({50,0,0},grid), "pinned OPCR opens at the original revision");
        }
        check(file.load_chunk(0,0,0,nether,grid) && grid.get_meta(1,2,3)==63,
              "live OPCR opens at the latest revision");
        fs::remove(copied_path);
    }
    pinned.clear();
    const auto size_before = fs::file_size(work/relative);
    for (uint8_t revision = 70; revision < 100; ++revision) {
        after.set_meta(1,2,3,revision);
        wrote &= file.save_chunk(0,0,0,nether,after);
    }
    check(wrote && fs::file_size(work/relative)==size_before, "freed sectors reused again once pin is released");
}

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
    const auto crash_and_reopen = [&](const char* target, int revision, int expected,
                                      const char* crash_label, const char* recovery_label) {
        const pid_t child=fork();
        if(child==0){
            owner=std::this_thread::get_id();
            World_Checkpoint crashed;
            if(!crashed.open(root)||!state(crashed.working(),revision))_exit(2);
            background_match=target;
            background_fault=2;
            if(!capture(crashed))_exit(3);
            crashed.wait_background();
            _exit(4);
        }
        int status=0;
        check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81,crash_label);
        check(cp.open(root)&&matches(cp.working(),expected),recovery_label);
        close(cp);
    };
    crash_and_reopen(nullptr,11,10,"abrupt termination before inactive slot is touched",
                     "restart ignores abandoned stage");
    crash_and_reopen("/Terra.region",12,10,"abrupt termination while syncing staged region",
                     "restart recovers old chunks and matching gameplay state");
    crash_and_reopen("/current.tmp",13,10,"abrupt termination before primary pointer rename",
                     "restart recovers old complete snapshot");
    crash_and_reopen("/current.backup.tmp",14,14,"abrupt termination after primary pointer rename",
                     "restart recovers new complete snapshot and repairs mirror");
#endif
    if (cp.open(root)) { check_region_capture(cp); close(cp); }
    else check(false, "open region pinning fixture");
    fs::remove_all(root);std::cout<<passed<<'/'<<total<<'\n';return passed!=total;
}
