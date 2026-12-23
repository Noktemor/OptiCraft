#include "world/storage/World_Checkpoint.h"
#include "world/storage/Atomic_File.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstring>
namespace fs=std::filesystem;
using namespace Checkpoint_Sidecar_Capture;
std::atomic<bool> fail_sync{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
 if(fail_sync.exchange(false)){errno=EIO;return -1;}
 return __real_fsync(fd);
}
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);assert(f);return {std::istreambuf_iterator<char>(f),{}};}
bool write(const fs::path& p,std::string_view s){return Atomic_File::replace(p,[&](std::ostream& o){o.write(s.data(),s.size());});}
File position(std::string_view s){return {"dimension_positions.txt",std::vector<char>(s.begin(),s.end()),{}};}
File map(uint32_t seed){File f{"waypoints.txt.tiles",std::vector<char>(Minimap_Tile_Bytes::header_size),{}};uint32_t magic=Minimap_Tile_Bytes::magic;std::memcpy(f.data.data(),&magic,4);std::memcpy(f.data.data()+4,&seed,4);return f;}
std::string as_string(const File& f){return {f.data.begin(),f.data.end()};}
int main(){
 const auto root=fs::temp_directory_path()/("oc-pos-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
 fs::create_directories(root);
 assert(write(root/"world.json","{}\n")&&write(root/"dimension_positions.txt","old")&&write(root/"waypoints.txt.tiles",as_string(map(1)))&&write(root/"fires.txt","old fire"));
 World_Checkpoint cp;assert(cp.open(root));
 const auto work=cp.working();
 const auto committed=[&]{return World_Checkpoint::metadata(root).parent_path();};
 for(int mode:{1,0}){
  ::setenv("OPTICRAFT_AUTOSAVE_RAM_CAPTURE",mode?"1":"0",1);
  const auto bytes=std::string("\"overworld\" 8.25 130 -9.5\n")+std::to_string(mode);
  const auto m=map(uint32_t(20+mode));
  std::vector<File> sidecars{{"fires.txt",{'n','e','w',char('0'+mode)},{}},{"bosses_nether.txt",{'b'}, {}}};
  assert(cp.start_background({},m,position(bytes),sidecars)&&cp.wait_background().value_or(false));
  assert(read(committed()/"fires.txt")==as_string(sidecars[0])&&read(committed()/"bosses_nether.txt")=="b");
  assert(read(work/"fires.txt")=="old fire"&&!fs::exists(work/"bosses_nether.txt"));
  assert(read(committed()/"dimension_positions.txt")==bytes&&read(committed()/"waypoints.txt.tiles")==as_string(m));
  assert(read(work/"dimension_positions.txt")=="old"&&read(work/"waypoints.txt.tiles")==as_string(map(1)));
 }
 // The ordinary override caller is responsible for regenerating each
 // allowed leaf on every subsequent save. Simulate switching back to the
 // ordinary writer before testing the position-only route.
 assert(write(work/"fires.txt","new0")&&write(work/"bosses_nether.txt","b"));
 // Override an absent leaf, reject nonregular existing leaves and invalid paths.
 fs::remove(work/"dimension_positions.txt");
 ::setenv("OPTICRAFT_AUTOSAVE_RAM_CAPTURE","1",1);
 assert(cp.start_background({},{},position("absent"))&&cp.wait_background().value_or(false));
 assert(read(committed()/"dimension_positions.txt")=="absent"&&!fs::exists(work/"dimension_positions.txt"));
 ::setenv("OPTICRAFT_AUTOSAVE_RAM_CAPTURE","0",1);
 assert(cp.start_background({},{},position("absent"))&&cp.wait_background().value_or(false));
 assert(read(committed()/"dimension_positions.txt")=="absent"&&!fs::exists(work/"dimension_positions.txt"));
 ::setenv("OPTICRAFT_AUTOSAVE_RAM_CAPTURE","1",1);
 assert(!cp.start_background({},{},File{"../dimension_positions.txt",{'x'},{}}));
 assert(!cp.start_background({},{},File{"dimension_positions.txt",std::vector<char>(position_override_limit+1),{}}));
 assert(!cp.start_background({},{},{},{{"inventory.txt",{'x'},{}}}));
 assert(!cp.start_background({},{},{},{{"fires.txt",{'x'},{}},{"fires.txt",{'y'},{}}}));
 assert(!cp.start_background({},{},{},{{"fires.txt",std::vector<char>(deferred_file_limit+1),{}}}));
 fs::create_symlink(work/"world.json",work/"dimension_positions.txt");
 assert(!cp.start_background({},{},position("unsafe")));
 assert(read(committed()/"dimension_positions.txt")=="absent");
 fs::remove(work/"dimension_positions.txt");
 // Failed background sync cannot publish the new position. Retry succeeds.
 fail_sync=true;assert(cp.start_background({},{},position("retry"),{{"fires.txt",{'x'},{}}}));
 assert(!cp.wait_background().value_or(true)&&!fail_sync&&read(committed()/"dimension_positions.txt")=="absent"&&read(committed()/"fires.txt")=="new0");
 assert(cp.start_background({},{},position("retry"),{{"fires.txt",{'x'},{}}})&&cp.wait_background().value_or(false));
 assert(read(committed()/"dimension_positions.txt")=="retry"&&read(committed()/"fires.txt")=="x");
 assert(write(work/"dimension_positions.txt","manual")&&write(work/"waypoints.txt.tiles",as_string(map(21)))&&write(work/"fires.txt","manual fire")&&cp.commit());
 assert(read(committed()/"dimension_positions.txt")=="manual"&&read(committed()/"waypoints.txt.tiles")==as_string(map(21)));
 cp.close();assert(cp.open(root));
 assert(read(cp.working()/"dimension_positions.txt")=="manual"&&read(cp.working()/"fires.txt")=="manual fire");
 std::cout<<"POSITION + SIDECAR OVERRIDE RAM/fallback, map coexist, absent, unsafe, failed durability, retry, manual reopen PASS\n";
}
