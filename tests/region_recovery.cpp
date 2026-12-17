#include "world/storage/Region_File.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstring>
#include <array>
#include <chrono>
#ifndef _WIN32
#include <unistd.h>
#include <sys/wait.h>
#include <cerrno>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
// Fault injection only in this test executable, never in the engine.
static int sync_calls=0, crash_on_sync=0, fail_on_sync=0;
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd){
    ++sync_calls;
    if(sync_calls==fail_on_sync){errno=EIO;return -1;}
    const int result=__real_fsync(fd);
    if(sync_calls==crash_on_sync && result==0)_exit(81);
    return result;
}
#endif
namespace fs=std::filesystem;
static int total=0, failed=0;
static void check(bool ok,const char* name){++total;failed+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
template<class T> T load(const char* p){T v;std::memcpy(&v,p,sizeof(v));return v;}
template<class T> void store(char* p,T v){std::memcpy(p,&v,sizeof(v));}
struct Header{uint64_t pos=0, index=0, gen=0;uint32_t count=0,version=0;};
static Header latest(const fs::path& p){std::ifstream f(p,std::ios::binary);Header result;for(uint64_t pos:{0ull,256ull}){std::array<char,64> b{};f.clear();f.seekg(pos);f.read(b.data(),b.size());if(!f||std::memcmp(b.data(),"OPCR",4))continue;auto ver=load<uint32_t>(b.data()+4);auto gen=ver>=2?load<uint64_t>(b.data()+36):0;if(!result.version||gen>result.gen)result={pos,load<uint64_t>(b.data()+12),gen,load<uint32_t>(b.data()+20),ver};}return result;}
static void flip(const fs::path& p,uint64_t offset){std::fstream f(p,std::ios::binary|std::ios::in|std::ios::out);f.seekg(offset);char b=0;f.read(&b,1);b^=0x40;f.seekp(offset);f.write(&b,1);}
static bool match(const fs::path& p,const Region_File::Key& k,Block_Types type,uint8_t meta){Region_File r(p);Chunk_Block_Grid g;return r.read(k,g)&&g.get(0,0,0)==type&&g.get_meta(1,2,3)==meta;}
int main(){auto root=fs::temp_directory_path()/ ("opticraft-recovery-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);Region_File::Key a{1,2,3},b{2,3,4};Chunk_Block_Grid old,newer,third;old.fill(Block_Types::Stone);old.set_meta(1,2,3,7);newer.fill(Block_Types::Dirt);newer.set_meta(1,2,3,11);third.fill(Block_Types::Stone);third.set_meta(1,2,3,13);
 auto setup=[&](const fs::path& p){Region_File r(p);return r.write(a,old)&&r.write(b,old)&&r.write(a,newer);};
 auto header=root/"header.region";check(setup(header),"initial commits");check(match(header,a,Block_Types::Dirt,11),"latest commit survives reopen");auto h=latest(header);flip(header,h.pos);check(match(header,a,Block_Types::Stone,7),"previous revision after damaged newest header");check(match(header,b,Block_Types::Stone,7),"unchanged chunk survives header recovery");{Region_File r(header);check(r.write(a,third),"write after recovering older header");}check(match(header,a,Block_Types::Stone,13),"new commit survives reopen after recovery");
 auto index=root/"index.region";check(setup(index),"index fixture commits");h=latest(index);flip(index,h.index);check(match(index,a,Block_Types::Stone,7),"index checksum detects coordinate mutation and recovers previous revision");
 auto payload=root/"payload.region";{Region_File r(payload);check(r.write(a,newer),"payload fixture commit");}h=latest(payload);{std::ifstream f(payload,std::ios::binary);f.seekg(h.index+12);uint32_t sector=0;f.read(reinterpret_cast<char*>(&sector),4);if(h.version>=3){f.seekg(uint64_t(sector)*512+12);f.read(reinterpret_cast<char*>(&sector),4);}flip(payload,uint64_t(sector)*512+15);}{Region_File r(payload);Chunk_Block_Grid g;check(!r.read(a,g),"payload checksum rejects modified metadata");}
 auto repeat=root/"repeat.region";check(setup(repeat),"repeated commit fixture");{Region_File r(repeat);check(r.write(a,third),"commit after reopening retains previous extents");}h=latest(repeat);flip(repeat,h.pos);check(match(repeat,a,Block_Types::Dirt,11),"previous extents survive reopen and new commit");
 // Build a genuine v1 file without depending on the writer under test.
 auto legacy=root/"legacy.region";{
    std::array<char,1056> data{};std::memcpy(data.data(),"OPCR",4);
    store<uint32_t>(data.data()+4,1);store<uint32_t>(data.data()+8,512);
    store<uint64_t>(data.data()+12,1024);store<uint32_t>(data.data()+20,1);
    store<uint32_t>(data.data()+24,32);store<uint32_t>(data.data()+28,32);store<uint32_t>(data.data()+32,32);
    store<uint16_t>(data.data()+512,static_cast<uint16_t>(Block_Types::Stone));
    store<uint16_t>(data.data()+514,static_cast<uint16_t>(Chunk_Block_Grid::voxel_count));
    store<int32_t>(data.data()+1024,a.x);store<int32_t>(data.data()+1028,a.y);store<int32_t>(data.data()+1032,a.z);
    store<uint32_t>(data.data()+1036,1);store<uint32_t>(data.data()+1040,1);store<uint32_t>(data.data()+1044,4);store<uint32_t>(data.data()+1048,4);
    std::ofstream f(legacy,std::ios::binary);f.write(data.data(),data.size());
 }
 check(match(legacy,a,Block_Types::Stone,0),"legacy v1 fixture readable");
 {Region_File r(legacy);check(r.write(a,newer),"legacy v1 upgraded by normal write");}
 check(match(legacy,a,Block_Types::Dirt,11),"latest data after legacy migration");
 h=latest(legacy);flip(legacy,h.pos);check(match(legacy,a,Block_Types::Stone,0),"migration preserves original v1 fallback");
 // Real v1 payload from before metadata pairs were written in index order.
 auto legacy_meta=root/"legacy-meta.region";{
    constexpr unsigned count=128;
    constexpr uint32_t len=1+4+4+4+3*(count+1);
    std::array<char,1056> data{};std::memcpy(data.data(),"OPCR",4);
    store<uint32_t>(data.data()+4,1);store<uint32_t>(data.data()+8,512);
    store<uint64_t>(data.data()+12,1024);store<uint32_t>(data.data()+20,1);
    for(int i=24;i<=32;i+=4)store<uint32_t>(data.data()+i,32);
    data[512]=1;store<uint32_t>(data.data()+513,4);
    store<uint16_t>(data.data()+517,static_cast<uint16_t>(Block_Types::Stone));
    store<uint16_t>(data.data()+519,static_cast<uint16_t>(Chunk_Block_Grid::voxel_count));
    store<uint32_t>(data.data()+521,count+1);
    for(unsigned i=0;i<count;++i){
      store<uint16_t>(data.data()+525+3*i,uint16_t((20173u*i)&32767u));
      data[527+3*i]=static_cast<char>(i+1);
    }
    // This unsorted old record explicitly contains a zero at a distinct position.
    store<uint16_t>(data.data()+525+3*count,32767);
    store<int32_t>(data.data()+1024,a.x);store<int32_t>(data.data()+1028,a.y);store<int32_t>(data.data()+1032,a.z);
    store<uint32_t>(data.data()+1036,1);store<uint32_t>(data.data()+1040,1);
    store<uint32_t>(data.data()+1044,len);store<uint32_t>(data.data()+1048,5);
    std::ofstream f(legacy_meta,std::ios::binary);f.write(data.data(),data.size());
 }
 {Region_File r(legacy_meta);Chunk_Block_Grid g;bool valid=r.read(a,g);
  std::array<uint8_t,Chunk_Block_Grid::voxel_count> unpacked{},expected{};
  g.unpack_meta(unpacked.data());
  for(unsigned i=0;i<128;++i){
    const unsigned k=(20173u*i)&32767u;expected[k]=static_cast<uint8_t>(i+1);
    valid&=g.get_meta(k%32,k/1024,(k/32)%32)==i+1;
  }
  check(valid&&expected==unpacked,"unsorted legacy metadata reads identically through random access and unpack");
  const auto& entries=g.packed_meta_entries();
  bool sorted=entries.size()==128;
  for(size_t j=1;j<entries.size();++j)sorted&=Chunk_MetaWord::index(entries[j-1])<Chunk_MetaWord::index(entries[j]);
  check(sorted,"legacy metadata has canonical sorted order without a second index");
 }
 // State after edit-and-clear has the same region payload as a pristine grid.
 auto zero=root/"zero-meta.region";auto mixed=root/"mixed-zero-meta.region";
 auto materialize=[](Chunk_Block_Grid& g,unsigned n){
    g.fill(Block_Types::Stone);
    for(unsigned i=0;i<n;++i){
        g.set_meta_by_index(i,17);
        g.set_meta(i%32,i/1024,(i/32)%32,0);
    }
 };
 Chunk_Block_Grid cleared,pristine;materialize(cleared,4096);pristine.fill(Block_Types::Stone);
 {Region_File r(zero);
  check(r.write_if_changed(a,pristine),"zero fixture saves pristine state");
  const auto prev=latest(zero);const auto bytes=fs::file_size(zero);
  check(r.write_if_changed(a,cleared),"4096 zero entries accepted");
  std::cout<<"METRIC cleared_file_bytes "<<bytes<<" -> "<<fs::file_size(zero)<<'\n';
  check(latest(zero).gen==prev.gen&&fs::file_size(zero)==bytes,"zero entries do not write a new durable payload");
 }
 check(match(zero,a,Block_Types::Stone,0),"zero entries read back");
 cleared.set_meta(1,2,3,149);pristine.set_meta(1,2,3,149);
 {Region_File r(mixed);
  check(r.write_recovery_batch({a},{&pristine}),"mixed fixture saves GPU recovery");
  const auto prev=latest(mixed);const auto bytes=fs::file_size(mixed);
  const bool saved=r.write_recovery_batch({a},{&cleared});
  std::cout<<"METRIC recovery_file_bytes "<<bytes<<" -> "<<fs::file_size(mixed)<<'\n';
  check(saved&&latest(mixed).gen==prev.gen&&fs::file_size(mixed)==bytes,
        "mixed tombstones neither expand recovery nor write new sectors");
  Chunk_Block_Grid out;
  check(r.read_recovery_snapshot(a,out)&&out.get_meta(1,2,3)==149&&
          out.packed_meta_entries().size()==1,"mixed recovery contains only the live entry");
 }
 auto churn=root/"churn.region";bool all=true;uintmax_t size20=0;
 for(int i=0;i<100;++i){Region_File r(churn);all=all&&r.write(a,(i%2)?newer:old);if(i==19)size20=fs::file_size(churn);}
 check(all&&match(churn,a,Block_Types::Dirt,11),"100 reopen/commit cycles retain latest data");
 check(fs::file_size(churn)<=size20+1024,"recycled sectors bound file growth for fixed-size payloads");
 h=latest(churn);flip(churn,h.pos+48);check(match(churn,a,Block_Types::Stone,7),"previous revision retained after 100 commits and header CRC corruption");
#ifndef _WIN32
 auto crash=root/"process_exit.region";pid_t child=fork();
 if(child==0){Region_File r(crash);bool ok=r.write(a,old)&&r.write(a,newer);_exit(ok?0:1);}
 int status=0;check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"child commits and exits without destructors");
 check(match(crash,a,Block_Types::Dirt,11),"committed data survives abrupt process exit");
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 auto interrupted=root/"interrupted.region";{Region_File r(interrupted);check(r.write(a,old),"interrupted commit fixture");}
 child=fork();
 if(child==0){Region_File r(interrupted);sync_calls=0;crash_on_sync=1;r.write(a,newer);_exit(82);}
 status=0;check(child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81,"fault injection: process exits after syncing data/index, before publishing header");
 check(match(interrupted,a,Block_Types::Stone,7),"interrupted commit retains previous acknowledged revision");
 auto sync_failure=root/"sync_failure.region";{Region_File r(sync_failure);check(r.write(a,old),"sync error fixture");
 sync_calls=0;fail_on_sync=1;bool rejected=!r.write(a,newer);fail_on_sync=0;
 check(rejected,"failed data fsync reported to caller");
 check(match(sync_failure,a,Block_Types::Stone,7),"failed data fsync leaves committed revision unchanged");
 check(r.flush(),"retry after failed data fsync");
 check(match(sync_failure,a,Block_Types::Dirt,11),"retry publishes retained revision");
 sync_calls=0;fail_on_sync=2;rejected=!r.write(a,third);fail_on_sync=0;
 check(rejected,"failed header fsync reported to caller");
 check(r.flush(),"retry after failed header fsync");}
 check(match(sync_failure,a,Block_Types::Stone,13),"header retry survives reopen");
#endif
 fs::remove_all(root);std::cout<<"RESULT "<<total-failed<<"/"<<total<<" passed\n";return failed?1:0;}
