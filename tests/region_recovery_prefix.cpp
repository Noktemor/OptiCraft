#include "world/storage/Region_File.h"
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cerrno>
#include <unistd.h>
#include <sys/wait.h>
namespace fs=std::filesystem;
using Key=Region_File::Key;
static int total=0,failed=0,syncs=0,fail_at=0,crash_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){
    ++syncs;if(syncs==fail_at){errno=EIO;return -1;}
    int result=__real_fsync(fd);if(result==0&&syncs==crash_at)_exit(81);return result;
}
static void check(bool ok,const char* s){++total;failed+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<s<<'\n';}
template<class T>static T read(std::ifstream& f,uint64_t p){T v{};f.seekg(p);f.read(reinterpret_cast<char*>(&v),sizeof(v));return v;}
struct Record{uint64_t header;uint32_t first,sectors,bytes;};
static Record record(const fs::path& p){
    std::ifstream f(p,std::ios::binary);
    const uint64_t h=read<uint64_t>(f,36)>read<uint64_t>(f,292)?0:256;
    const uint64_t root=read<uint64_t>(f,h+12);
    const uint64_t page=uint64_t(read<uint32_t>(f,root+12))*512;
    return {h,read<uint32_t>(f,page+12),read<uint32_t>(f,page+16),read<uint32_t>(f,page+20)};
}
static void flip(const fs::path& p,uint64_t at){
    std::fstream f(p,std::ios::binary|std::ios::in|std::ios::out);char v{};
    f.seekg(at);f.read(&v,1);v^=1;f.seekp(at);f.write(&v,1);
}
static bool equal(Region_File& r,Key k,const Chunk_Block_Grid& expected){
    Chunk_Block_Grid g;if(!r.read(k,g))return false;
    for(int z=0;z<32;++z)for(int y=0;y<32;++y)for(int x=0;x<32;++x)
        if(g.get(x,y,z)!=expected.get(x,y,z)||g.get_meta(x,y,z)!=expected.get_meta(x,y,z))return false;
    return true;
}
int main(){
    const char* arg=std::getenv("OPTICRAFT_ORGASM_RECOVERY_PREFIX");
    const bool enabled=!arg||std::strcmp(arg,"0")!=0;
    auto dir=fs::temp_directory_path()/("opticraft-prefix-"+std::to_string(getpid()));fs::create_directories(dir);
    Key k{0,0,0};Chunk_Block_Grid stone,dense,crossing,changed;
    stone.fill(Block_Types::Stone);
    dense.fill(Block_Types::Stone);
    for(int z=0;z<32;++z)for(int y=0;y<32;++y)for(int x=0;x<32;++x)
        if((x+y+z)%2)dense.set(x,y,z,Block_Types::Dirt);
    dense.set_meta(1,2,3,7);changed=dense;changed.set(0,0,0,Block_Types::Dirt);
    crossing=stone;for(int i=0;i<165;++i)crossing.set_meta(i%32,(i/32)%32,0,7);
    for(int variant=0;variant<3;++variant){
        const auto& g=variant==0?stone:variant==1?dense:crossing;
        auto p=dir/("variant-"+std::to_string(variant));
        {Region_File r(p);check(r.write_recovery_batch({k},{&g})&&r.recovery_snapshot_cached(k),"recovery snapshot committed");}
        auto old=record(p);{
            Region_File r(p);check(r.prepare_index()&&r.recovery_snapshot_cached(k),"recovery admitted after reopen");
            check(r.write_if_changed(k,g)&&!r.recovery_snapshot_cached(k),"normal save revokes recovery");
        }
        auto current=record(p);
        if(enabled&&variant<2)check(old.first==current.first&&old.sectors==current.sectors&&old.bytes==current.bytes+16,"immutable payload reused; only logical suffix removed");
        else check(old.first!=current.first,"ordinary copy-on-write fallback");
        {Region_File r(p);check(r.prepare_index()&&!r.recovery_snapshot_cached(k)&&equal(r,k,g),"exact CPU record after reopen with two roots");
         check(r.write_if_changed(k,g),"identical retry");}
        check(record(p).header==current.header&&record(p).first==current.first,"identical retry does not publish new root");
        // Force fallback to the prior header, whose complete marker remains intact.
        flip(p,current.header);
        {Region_File r(p);check(r.prepare_index()&&r.recovery_snapshot_cached(k)&&equal(r,k,g),"previous root still has exact recovery marker and data");
         check(r.write_if_changed(k,g),"revocation after rollback");check(r.write_if_changed(k,changed),"changed content creates ordinary record");
         check(r.write_if_changed({1,0,0},stone),"next allocation after shared-root retirement");}
        {Region_File r(p);check(equal(r,k,changed)&&equal(r,{1,0,0},stone),"no live extent reused after subsequent commits");}
    }
    for(int phase=1;phase<=2;++phase){
        auto p=dir/("fault-"+std::to_string(phase));
        {Region_File r(p);check(r.write_recovery_batch({k},{&dense}),"failure fixture");
         fail_at=syncs+phase;check(!r.write_if_changed(k,dense),"failed index durability reported");
         fail_at=0;check(!r.recovery_snapshot_cached(k),"no runtime recovery admission");
         check(r.write_if_changed(k,dense),"failed commit retried");}
        {Region_File r(p);check(r.prepare_index()&&!r.recovery_snapshot_cached(k)&&equal(r,k,dense),"retry durable and exact");}
    }
    auto interrupted=dir/"interrupted";
    {Region_File r(interrupted);check(r.write_recovery_batch({k},{&dense}),"crash fixture");}
    auto pid=fork();if(pid==0){Region_File r(interrupted);crash_at=syncs+1;r.write_if_changed(k,dense);_exit(82);}
    int status=0;check(pid>0&&waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==81,"crash before root publication");
    {Region_File r(interrupted);check(r.prepare_index()&&r.recovery_snapshot_cached(k)&&equal(r,k,dense),"crash intact prior recovery");check(r.write_if_changed(k,dense),"retry after crash");}
    auto damage=dir/"damage";{Region_File r(damage);check(r.write_recovery_batch({k},{&dense}),"corruption fixture");}
    auto corrupt=record(damage);flip(damage,uint64_t(corrupt.first)*512+9);
    {Region_File r(damage);check(r.prepare_index()&&r.write_if_changed(k,dense),"corrupt prefix repaired by fresh write");}
    check(record(damage).first!=corrupt.first,"corrupt extent not reused");
    {Region_File r(damage);check(equal(r,k,dense),"repaired record exact");}
    auto pinned_dir=dir/"pinned";fs::create_directories(pinned_dir);
    auto pinned_path=pinned_dir/"Terra.region";auto live=Region_File::get(pinned_path);
    check(live&&live->write_recovery_batch({k},{&dense}),"pinned snapshot fixture");
    Checkpoint_Region_Sources pinned;
    check(Region_File::capture_checkpoint_under(pinned_dir,[&](Checkpoint_Region_Sources sources){pinned=std::move(sources);return true;}),"snapshot header and extents pinned");
    check(live->write_if_changed(k,dense)&&live->write_if_changed(k,changed)&&live->write_if_changed({1,0,0},stone),"live writes after pinned revocation");
    auto snapshot_path=dir/"pinned-copy";std::vector<char> copy_buffer(8192);
    check(pinned.at("Terra.region").copy_to(snapshot_path,copy_buffer),"pinned snapshot copied after live writes");
    pinned.clear();{Region_File r(snapshot_path);check(r.prepare_index()&&r.recovery_snapshot_cached(k)&&equal(r,k,dense),"pinned snapshot preserves full original marker and blocks");}
    check(equal(*live,k,changed),"live record remains current");
    live.reset();Region_File::forget_under(pinned_dir);
    std::vector<double> time;uint64_t extra=0;
    for(int sample=0;sample<6;++sample){
        auto p=dir/("bench-"+std::to_string(sample));std::vector<Key> keys;for(int i=0;i<64;++i)keys.push_back({i%8,i/8,0});
        std::vector<const Chunk_Block_Grid*> grids(keys.size(),&dense);
        Region_File r(p);check(r.write_recovery_batch(keys,grids),"batch source");
        const auto initial=fs::file_size(p);auto start=std::chrono::steady_clock::now();
        check(r.write_batch_if_changed(keys,grids),"batched normal save");
        time.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        extra+=fs::file_size(p)-initial;check(equal(r,keys[0],dense)&&equal(r,keys.back(),dense),"batch exact");
    }
    std::sort(time.begin(),time.end());
    std::cout<<"BENCH mode="<<enabled<<" median_ms="<<(time[2]+time[3])/2<<" extra_file_bytes_per_batch="<<extra/6<<" batch=64\n";
    fs::remove_all(dir);std::cout<<"RESULT "<<total-failed<<'/'<<total<<"\n";return failed!=0;
}
