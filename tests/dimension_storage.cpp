#include "world/storage/World_File.h"
#include "world/storage/World_Chunk_Read.h"
#include "world/storage/Chunk_IO.h"
#include <vector>
#include "world/storage/World_Checkpoint.h"
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
#include <atomic>
namespace fs=std::filesystem;
static int total=0,fail=0;
static void check(bool ok,const char* name){++total;fail+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static const std::array<std::string,3> keys{"Classic","nether_Classic","end_Classic"},names{"Terra.region","Hell.region","Rift.region"};
static std::string bytes(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
static Chunk_Block_Grid grid(int n){Chunk_Block_Grid g;g.fill(n==1?Block_Types::Dirt:Block_Types::Stone);g.set_meta(1,2,3,uint8_t(n+5));return g;}
static bool match(const World_File& f,int d,int n){Chunk_Block_Grid g;return f.load_chunk(-7,3,19,keys[d],g)&&g.get(0,0,0)==(n==1?Block_Types::Dirt:Block_Types::Stone)&&g.get_meta(1,2,3)==n+5;}
static bool legacy(const fs::path& w,int d,int n){Region_File r(w/"chunks"/(keys[d]+".region"));return r.write({-7,3,19},grid(n));}
template<class F> static bool prepare(const F& f){if constexpr(requires{f.prepare_dimension_regions();})return f.prepare_dimension_regions();else return true;}
template<class F> static auto open_region(const F& f,const std::string& key){if constexpr(requires{f.open_region(key);})return f.open_region(key);else return Region_File::get(f.get_region_path(key));}
static void legacy_bin(const fs::path& path){fs::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);out.write("OPC1",4);for(uint32_t n:{2u,uint32_t(Config::chunk_size),uint32_t(Config::chunk_height),uint32_t(Config::chunk_size)})out.write(reinterpret_cast<const char*>(&n),4);std::vector<char> payload(Chunk_Block_Grid::voxel_count,char(Block_Types::Stone));out.write(payload.data(),payload.size());}
int main(){auto root=fs::temp_directory_path()/("opticraft-dim-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);
 {auto w=root/"new";World_File f(w/"world.json");for(int d=0;d<3;++d){check(f.save_chunk(-7,3,19,keys[d],grid(d)),"write same coordinates");check(f.get_region_path(keys[d])==w/"chunks"/names[d],"canonical path");check(fs::is_regular_file(w/"chunks"/names[d]),"canonical file");check(!fs::exists(w/"chunks"/(keys[d]+".region")),"no old file");}Region_File::forget_under(w);for(int d=0;d<3;++d)check(match(f,d,d),"isolated blocks and metadata after reopening");check(f.save_chunk(-7,3,19,"flat_test_Classic",grid(1))&&f.save_chunk(-7,3,19,"Islands",grid(2))&&match(f,0,0),"other presets and dimensions isolated");}
 {auto w=root/"migration";World_File f(w/"world.json");for(int d=0;d<3;++d){check(legacy(w,d,d),"legacy fixture");auto old=w/"chunks"/(keys[d]+".region");auto b=bytes(old);check(match(f,d,d),"load legacy");check(!fs::exists(old)&&bytes(w/"chunks"/names[d])==b,"byte-identical migration");check(f.save_chunk(-7,3,19,keys[d],grid((d+1)%3)),"write after migration");}Region_File::forget_under(w);check(match(f,0,1)&&match(f,1,2)&&match(f,2,0),"migrated worlds reopen independently");}
 {auto w=root/"conflict";World_File f(w/"world.json");legacy(w,0,0);auto old=w/"chunks/Classic.region",now=w/"chunks/Terra.region";{Region_File r(now);r.write({-7,3,19},grid(1));}auto a=bytes(old),b=bytes(now);check(!f.save_chunk(-7,3,19,keys[0],grid(2)),"conflict rejects write");Chunk_Block_Grid g;check(!f.load_chunk(-7,3,19,keys[0],g),"conflict rejects read");check(bytes(old)==a&&bytes(now)==b,"conflict preserves both files");}
 {auto w=root/"blocked";World_File f(w/"world.json");legacy(w,1,1);auto old=w/"chunks/nether_Classic.region",now=w/"chunks/Hell.region";auto a=bytes(old);fs::create_directory(now);check(!f.save_chunk(-7,3,19,keys[1],grid(2)),"blocked migration rejects write");check(bytes(old)==a,"blocked migration preserves source");fs::remove(now);check(match(f,1,1)&&!fs::exists(old)&&bytes(now)==a,"retry after obstruction removed");}
 {auto w=root/"threads";World_File f(w/"world.json");legacy(w,2,2);std::atomic<int> good=0;std::array<std::thread,8> ts;for(auto& t:ts)t=std::thread([&]{if(match(f,2,2))++good;});for(auto& t:ts)t.join();check(good==8&&!fs::exists(w/"chunks/end_Classic.region")&&fs::exists(w/"chunks/Rift.region"),"parallel migration");}
 {auto w=root/"old-bin";World_File f(w/"world.json");for(int d=0;d<3;++d){auto p=f.get_legacy_chunk_path(-7,3,19,keys[d]);legacy_bin(p);Chunk_Block_Grid g;check(f.load_chunk(-7,3,19,keys[d],g)&&g.get(0,0,0)==Block_Types::Stone,"old per-chunk binary readable");check(!fs::exists(p)&&fs::exists(w/"chunks"/names[d]),"old per-chunk binary migrated to correct dimension");}}
 {auto w=root/"corrupt-bin";World_File f(w/"world.json");legacy(w,0,0);auto p=w/"chunks/Classic.region";{std::ofstream o(p,std::ios::binary|std::ios::trunc);o<<"corrupt region";}auto bin=f.get_legacy_chunk_path(-7,3,19,keys[0]);legacy_bin(bin);Chunk_Block_Grid g;check(!f.load_chunk(-7,3,19,keys[0],g)&&fs::exists(bin),"corrupt region cannot be replaced by stale per-chunk binary");}
 {auto w=root/"async";World_File f(w/"world.json");Chunk_IO io(8);bool ok=true;for(int d=0;d<3;++d)ok=io.enqueue_write(open_region(f,keys[d]),{-7,3,19},grid(d))&&ok;check(ok&&io.drain(),"async writer accepts same coordinates for three regions");bool read_ok=true;for(int d=0;d<3;++d){std::vector<uint32_t> stages;io.read_batch(open_region(f,keys[d]),{{-7,3,19}},stages);if(stages.size()!=1||stages[0]==Chunk_IO::kNone){read_ok=false;continue;}auto& g=io.stage(stages[0]);read_ok=read_ok&&g.get(0,0,0)==(d==1?Block_Types::Dirt:Block_Types::Stone)&&g.get_meta(1,2,3)==d+5;io.release_stage(stages[0]);}check(read_ok,"async writer and reader isolate dimension snapshots");}
 {auto w=root/"prepare";World_File f(w/"world.json");for(int d=0;d<3;++d)legacy(w,d,d);check(prepare(f),"prepare dimension storage at world opening");bool all=true;for(int d=0;d<3;++d)all=all&&fs::exists(w/"chunks"/names[d])&&!fs::exists(w/"chunks"/(keys[d]+".region"));check(all,"unvisited dimensions migrated at opening");World_File fresh(root/"unused"/"world.json");check(prepare(fresh)&&!fs::exists(root/"unused"),"empty dimensions stay lazy");check(!f.save_chunk(-7,3,19,"Terra",grid(2))&&match(f,0,0),"reserved name cannot alias Terra");}
 {auto w=root/"checkpoint";World_File f(w/"world.json");World_Settings s;f.save(s);for(int d=0;d<3;++d)legacy(w,d,d);World_Checkpoint tx;bool ok=tx.open(w);check(ok,"open legacy checkpoint");if(ok){World_File work(tx.working()/"world.json");check(match(work,0,0)&&match(work,1,1)&&match(work,2,2),"read all dimensions in working snapshot");check(work.checkpoint([&]{return tx.commit();}),"commit all dimensions");auto pub=World_Checkpoint::metadata(w).parent_path();bool files=true;for(int d=0;d<3;++d)files=files&&fs::exists(pub/"chunks"/names[d])&&!fs::exists(pub/"chunks"/(keys[d]+".region"));check(files,"published snapshot has canonical names");Region_File::forget_under(tx.working());tx.retire_work();tx.close();World_Checkpoint next;bool opened=next.open(w);World_File file(next.working()/"world.json");check(opened&&match(file,0,0)&&match(file,1,1)&&match(file,2,2),"reopen all dimensions from checkpoint");Region_File::forget_under(next.working());next.retire_work();}}
 {using R=World_Chunk_Read::Result;auto w=root/"explicit-absence";World_File f(w/"world.json");Chunk_Block_Grid g;
  check(World_Chunk_Read::load(f,1,2,3,"Classic",g)==R::Absent,"missing modern and legacy proves absence");
  auto corrupt=f.get_legacy_chunk_path(1,2,3,"Classic");fs::create_directories(corrupt.parent_path());{std::ofstream o(corrupt);o<<"broken";}
  const auto old=bytes(corrupt);
  check(World_Chunk_Read::load(f,1,2,3,"Classic",g)==R::Unavailable&&bytes(corrupt)==old,"corrupt legacy is not absence");
  check(f.open_region("Classic")->cached_presence({1,2,3})==Region_File::Presence::Absent,"failed legacy read creates no modern record");
  auto dir=f.get_legacy_chunk_path(2,2,3,"Classic");fs::create_directory(dir);
  check(World_Chunk_Read::load(f,2,2,3,"Classic",g)==R::Unavailable,"directory at legacy path is unavailable");
  auto link=f.get_legacy_chunk_path(3,2,3,"Classic");std::error_code ec;fs::create_symlink("missing",link,ec);
  if(!ec)check(World_Chunk_Read::load(f,3,2,3,"Classic",g)==R::Unavailable,"dangling legacy link is not absence");
  auto valid=f.get_legacy_chunk_path(4,2,3,"Classic");legacy_bin(valid);
  check(World_Chunk_Read::load(f,4,2,3,"Classic",g)==R::Loaded&&g.get(0,0,0)==Block_Types::Stone&&!fs::exists(valid),"valid legacy is loaded and migrated");
  check(World_Chunk_Read::load(f,4,2,3,"Classic",g)==R::Loaded,"modern migrated record wins");
 }
 {auto w=root/"concurrent-bin-checkpoint";World_File f(w/"world.json");World_Settings s;f.save(s);
  auto bin=f.get_legacy_chunk_path(7,3,19,"Classic");legacy_bin(bin);
  std::atomic<bool> go=false;std::atomic<int> good=0;std::array<std::thread,8> readers;
  for(auto& t:readers)t=std::thread([&]{while(!go.load())std::this_thread::yield();Chunk_Block_Grid g;
    if(World_Chunk_Read::load(f,7,3,19,"Classic",g)==World_Chunk_Read::Result::Loaded&&g.get(0,0,0)==Block_Types::Stone)++good;});
  go=true;
  bool coherent=f.capture_checkpoint([&](Checkpoint_Region_Sources regions){
    const bool old=fs::exists(bin);const bool modern=!regions.empty();return old||modern;});
  for(auto& t:readers)t.join();
  check(coherent&&good==8&&!fs::exists(bin),"concurrent legacy migration and checkpoint preserve complete source");
 }
 Region_File::forget_under(root);fs::remove_all(root);std::cout<<"RESULT "<<total-fail<<'/'<<total<<" passed\n";return fail?1:0;}
