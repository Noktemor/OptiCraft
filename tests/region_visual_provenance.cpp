#include "world/storage/Region_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <algorithm>
#include <atomic>
#include <thread>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <cerrno>
#include <unistd.h>
#include <sys/wait.h>
namespace fs=std::filesystem;
using Key=Region_File::Key;
static int syncs=0,crash_at=0,total=0,failures=0;
static std::atomic<bool> hold_sync{false},entered_sync{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(hold_sync.load()){entered_sync=true;while(hold_sync.load())std::this_thread::yield();}int r=__real_fsync(fd);if(r==0&&++syncs==crash_at)_exit(81);return r;}
static void check(bool ok,const char* text){++total;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<text<<'\n';}
template<class T>static T get(std::ifstream& f,uint64_t at){T v{};f.seekg(at);f.read(reinterpret_cast<char*>(&v),sizeof(v));return v;}
template<class T>static void set(char* p,T v){std::memcpy(p,&v,sizeof(v));}
static uint32_t crc(const char* p,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;++i){c^=static_cast<unsigned char>(p[i]);for(int j=0;j<8;++j)c=(c>>1)^((c&1)?0xedb88320u:0);}return ~c;}
static uint32_t payload_sector(const fs::path& path,Key key){
 std::ifstream f(path,std::ios::binary);const uint64_t h=get<uint64_t>(f,36)>get<uint64_t>(f,292)?0:256;
 const uint64_t root=get<uint64_t>(f,h+12);const uint32_t pages=get<uint32_t>(f,h+20);
 for(uint32_t i=0;i<pages;++i){
  const uint64_t page=uint64_t(get<uint32_t>(f,root+i*24+12))*512;const uint32_t count=get<uint32_t>(f,root+i*24+16);
  for(uint32_t j=0;j<count;++j){const uint64_t at=page+j*56;Key k{get<int32_t>(f,at),get<int32_t>(f,at+4),get<int32_t>(f,at+8)};if(k==key)return get<uint32_t>(f,at+12);}
 }
 return 0;
}
static bool has(const std::vector<Key>& out,Key k){return std::find(out.begin(),out.end(),k)!=out.end();}
int main(){
 (void)Atlas_Registry::get_instance().load_all("assets/atlases",false);
 const auto& registry=Block_Registry::get_instance();
 auto dir=fs::temp_directory_path()/("oc-visual-provenance-"+std::to_string(getpid()));fs::create_directories(dir);
 auto path=dir/"world.region";Key center{-8,3,-5},p{-8,3,-5},p2{-7,3,-5},a{-9,3,-5},r{-8,3,-6},far{300,3,300};
 Chunk_Block_Grid stone,air;stone.fill(Block_Types::Stone);air.fill(Block_Types::Air);
 std::vector<Key> out;uint64_t rev=0,old=0;
 {
  Region_File region(path);
  check(!region.collect_visual_candidates(center,12,32,out,rev),"unopened index rejects optional query");
  check(region.write_procedural_batch({p,p2},{&stone,&stone}),"procedural records committed");
  check(region.write(a,stone)&&region.write(far,stone)&&region.write_recovery_batch({r},{&stone}),"potentially authored and recovery records committed");
  check(region.collect_visual_candidates(center,12,32,out,rev)&&!has(out,p)&&!has(out,p2)&&has(out,a)&&has(out,r)&&!has(out,far),"only confirmed procedural records excluded");
  check(region.try_visual_revision(rev),"committed revision");
  old=rev;auto sector=payload_sector(path,p);
  check(region.write_if_changed(p,stone)&&payload_sector(path,p)==sector&&sector!=0,"identical normal write promotes without payload rewrite");
  check(!region.try_visual_revision(old)&&region.collect_visual_candidates(center,12,32,out,rev)&&has(out,p)&&!has(out,p2),"promotion visible; old root revision rejected");
  check(region.collect_visual_candidates(center,12,1,out,rev)&&out.size()==1&&out.front()==p,"deterministic nearest candidate cap");
  hold_sync=true;entered_sync=false;bool saved=false;
  std::thread writer([&]{saved=region.write({-5,3,-5},stone);});
  for(int i=0;i<1000&&!entered_sync;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  const bool entered=entered_sync.load();
  std::thread release([&]{std::this_thread::sleep_for(std::chrono::milliseconds(75));hold_sync=false;});
  const auto start=std::chrono::steady_clock::now();
  const bool busy=region.collect_visual_candidates(center,12,32,out,rev);
  const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  release.join();writer.join();
  check(entered&&!busy&&elapsed<50.&&saved,"optional lookup never waits for active fsync");
 }
 {
  Region_File region(path);check(region.prepare_index()&&region.collect_visual_candidates(center,12,32,out,rev)&&has(out,p)&&has(out,a)&&has(out,r)&&!has(out,p2),"reopen preserves procedural distinction");
  Chunk_Block_Grid b;check(region.read(p,b)&&b.get(0,0,0)==Block_Types::Stone&&region.read(p2,b),"both payloads retained");
 }
 auto lights=dir/"lights.region";
 {
  Region_File region(lights);std::vector<Key> halo;for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)halo.push_back({center.x+x,center.y+y,center.z+z});
  check(region.write_procedural_batch(halo,std::vector<const Chunk_Block_Grid*>(halo.size(),&air)),"procedural light halo");
  namespace R=Resolved_Block_Light_Cache;
  R::Levels levels{};R::Stamp stamp;stamp.center={center.x,center.y,center.z};
  const std::span<const bool> transparent(registry.sky_transparent_table(),registry.id_capacity());
  const std::span<const uint8_t> emission(registry.light_emission_table(),registry.id_capacity());
  R::Digest digest;check(R::fingerprint(air,transparent,emission,digest),"procedural optical digest");
  stamp.optics.fill(digest);auto encoded=R::encode(stamp,air,transparent,emission,levels);uint8_t accepted=0;
  check(encoded&&region.attach_verified_light(center,encoded,{},&accepted)&&accepted==1&&region.resolve_saved_block_light(center,levels)==Region_File::Resolved_Light_Result::Hit,"real cache-only durable rewrite");
  check(region.collect_visual_candidates(center,12,32,out,rev)&&out.empty(),"light-only rewrite keeps procedural provenance");
 }
 {Region_File region(lights);check(region.prepare_index()&&region.collect_visual_candidates(center,12,32,out,rev)&&out.empty(),"light-cache provenance survives reopen");}
 auto legacy=dir/"legacy.region";
 {Region_File region(legacy);check(region.write(a,stone),"unmarked fixture");}
 {
  std::fstream f(legacy,std::ios::binary|std::ios::in|std::ios::out);
  for(uint64_t off:{0ull,256ull}){std::array<char,64> h{};f.clear();f.seekg(off);f.read(h.data(),h.size());if(!f||memcmp(h.data(),"OPCR",4))continue;set<uint32_t>(h.data()+4,4);set<uint32_t>(h.data()+48,crc(h.data(),48));f.seekp(off);f.write(h.data(),h.size());}
 }
 {Region_File region(legacy);check(region.prepare_index()&&region.collect_visual_candidates(center,12,32,out,rev)&&has(out,a),"v4 unknown record is conservative candidate");
  check(region.write_procedural_batch({p2},{&air})&&region.collect_visual_candidates(center,12,32,out,rev)&&has(out,a)&&!has(out,p2),"v4 to v5 retains legacy record");}
 auto original=dir/"crash-base.region";
 {Region_File region(original);check(region.write_procedural_batch({p},{&stone}),"crash fixture");}
 for(int phase:{1,2}){
  auto file=dir/("crash-"+std::to_string(phase));fs::copy_file(original,file);
  pid_t pid=fork();if(pid==0){Region_File region(file);if(!region.prepare_index())_exit(2);syncs=0;crash_at=phase;region.write_if_changed(p,stone);_exit(3);}
  int status=0;waitpid(pid,&status,0);check(WIFEXITED(status)&&WEXITSTATUS(status)==81,"crash at commit phase");
  Region_File region(file);Chunk_Block_Grid b;
  check(region.prepare_index()&&region.collect_visual_candidates(center,12,32,out,rev)&&has(out,p)==(phase==2)&&region.read(p,b)&&b.get(0,0,0)==Block_Types::Stone,"COW root provenance and blocks recover together");
 }
 fs::remove_all(dir);std::cout<<"RESULT "<<total-failures<<"/"<<total<<'\n';return failures?1:0;
}
