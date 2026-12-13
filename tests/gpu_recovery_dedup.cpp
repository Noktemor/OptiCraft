#include "world/storage/Region_File.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
#include <cstring>
#include <cerrno>
#include <unistd.h>
namespace fs=std::filesystem;
static unsigned syncs=0, fail_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) { ++syncs; if(syncs==fail_at){errno=EIO;return -1;} return __real_fsync(fd); }
static bool save(Region_File& r, Region_File::Key k, const Chunk_Block_Grid& b){
#ifdef OC_BEFORE
 return r.write(k,b);
#else
 return r.write_if_changed(k,b);
#endif
}
static std::vector<char> bytes(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int main(){
 unsigned n=0,bad=0; auto check=[&](bool b,const char* s){++n;bad+=!b;std::cout<<(b?"PASS ":"FAIL ")<<s<<'\n';};
 auto dir=fs::temp_directory_path()/("oc-dedup-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(dir);
 auto path=dir/"world.region";Region_File::Key k{2,-3,4};Chunk_Block_Grid b;std::array<Block_ID,32768> flat{};flat.fill(1);b.assign_flat(flat.data());b.set_meta_by_index(8,42);
 {Region_File r(path);check(save(r,k,b),"first write durable");const auto original=bytes(path);const auto before=syncs;
  bool ok=true;auto start=std::chrono::steady_clock::now();for(int i=0;i<64;++i)ok=save(r,k,b)&&ok;
  auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  std::cout<<"duplicate64 fsync="<<syncs-before<<" elapsed_ms="<<ms<<'\n';
  check(ok,"64 identical writes accepted");check(syncs==before,"no duplicate fsync");check(bytes(path)==original,"no byte changes on duplicate");
  b.clear_meta();b.set_meta_by_index(8,43);auto s=syncs;check(save(r,k,b)&&syncs>s,"metadata change commits");
  flat[3]=2;b.assign_flat(flat.data());b.set_meta_by_index(8,43);s=syncs;check(save(r,k,b)&&syncs>s,"block change commits");
  flat[3]=3;b.assign_flat(flat.data());fail_at=syncs+1;check(!save(r,k,b),"failed sync not acknowledged");fail_at=0;s=syncs;check(save(r,k,b)&&syncs>s,"retry flushes dirty index even when payload matches");
 }
 {Region_File r(path);Chunk_Block_Grid got;check(r.read(k,got)&&got.get(3,0,0)==Block_Types(3),"reopen latest payload");auto s=syncs;check(save(r,k,b)&&syncs==s,"identical payload after reopen avoids sync");}
 // Damage the encoded RLE payload while leaving its index checksum intact.
 {auto p=bytes(path);auto load32=[&](size_t i){uint32_t v;std::memcpy(&v,p.data()+i,4);return v;};auto load64=[&](size_t i){uint64_t v;std::memcpy(&v,p.data()+i,8);return v;};size_t h=load64(36)>load64(256+36)?0:256;auto sector=load32(h+8);auto root=load64(h+12);auto page=uint64_t(load32(root+12))*sector;auto payload=uint64_t(load32(page+12))*sector;
  std::fstream f(path,std::ios::binary|std::ios::in|std::ios::out);f.seekp(payload);char c=p[payload]^1;f.write(&c,1);}
 {Region_File r(path);Chunk_Block_Grid got;check(!r.read(k,got),"corruption detected");auto s=syncs;check(save(r,k,b)&&syncs>s,"exact comparison repairs corrupted image");check(r.read(k,got)&&got.get(3,0,0)==Block_Types(3),"repair readable");}
 fs::remove_all(dir);std::cout<<n-bad<<'/'<<n<<'\n';return bad!=0;
}
