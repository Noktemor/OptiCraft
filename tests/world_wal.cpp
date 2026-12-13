#include "world/storage/World_Wal.h"
#include "world/storage/World_Checkpoint.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
#include <sys/wait.h>
static int calls=0,fail_at=0,crash_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){++calls;if(calls==fail_at){errno=EIO;return -1;}int r=__real_fsync(fd);if(r==0&&calls==crash_at)_exit(81);return r;}
#endif
namespace fs=std::filesystem;
using R=World_Wal::Result;
static const World_Wal::Digest base{123,456};
static const std::string first("inventory\0chunk",15),second("mob\0drop",8);
static bool same(const World_Wal& w,std::vector<std::string> expected){return w.read_all()==std::optional{expected};}
static void flip(const fs::path& p,std::streamoff at){std::fstream f(p,std::ios::in|std::ios::out|std::ios::binary);f.seekg(at);char b;f.get(b);f.seekp(at);f.put(b^1);f.close();if(!f)throw std::runtime_error("flip");}
int main(){
 const auto dir=fs::temp_directory_path()/("oc-wal-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directory(dir);
 struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{dir};
 int passed=0,total=0;auto check=[&](bool ok,std::string name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 auto setup=[&](const fs::path& p,World_Wal& w){if(!w.create(p,base)||w.append(first)!=R::Committed)throw std::runtime_error("setup");};
 {World_Wal w;auto p=dir/"main";check(!w.open(p,base),"missing journal not silently created");check(w.create(p,base),"explicit create");check(same(w,{}),"empty journal");check(w.append("")==R::Rejected,"empty transaction rejected");check(w.append(first)==R::Committed,"first binary batch");check(w.append(second)==R::Committed,"second binary batch");check(w.count()==2&&same(w,{first,second}),"ordered binary replay");check(fs::file_size(p/"txn-1.bin")==first.size()+40,"record overhead 40 bytes");check(fs::file_size(p/"head")==56,"head size 56 bytes");w.close();check(!w.open(p,{123,457}),"wrong checkpoint rejected");check(w.open(p,base)&&same(w,{first,second}),"reopen exact prefix");check(!w.create(p,base),"cannot recreate live journal");w.close();check(!w.create(p,base),"cannot recreate existing journal");}
 {World_Wal w;auto p=dir/"orphan";setup(p,w);std::ofstream(p/"txn-2.bin")<<"unpublished";std::ofstream(p/"head.tmp")<<"partial";w.close();check(w.open(p,base)&&same(w,{first}),"orphan and temporary ignored");check(w.append(second)==R::Committed&&same(w,{first,second}),"orphan safely replaced");}
 for(int k=0;k<6;++k){World_Wal w;auto p=dir/("corrupt-"+std::to_string(k));setup(p,w);if(w.append(second)!=R::Committed)throw std::runtime_error("append");switch(k){case 0:flip(p/"head",8);break;case 1:flip(p/"txn-2.bin",32);break;case 2:fs::resize_file(p/"txn-2.bin",40);break;case 3:fs::remove(p/"txn-1.bin");break;case 4:fs::copy_file(p/"txn-1.bin",p/"txn-2.bin",fs::copy_options::overwrite_existing);break;case 5:fs::remove(p/"head");break;}check(!w.read_all(),"no partial replay after corruption "+std::to_string(k));w.close();check(!w.open(p,base),"fail closed on reopen "+std::to_string(k));}
 {World_Wal w;auto p=dir/"live-head";setup(p,w);fs::remove(p/"head");check(w.append(second)==R::Uncertain&&!fs::exists(p/"head")&&!fs::exists(p/"txn-2.bin"),"lost head is not silently recreated during append");}
 {World_Checkpoint checkpoint;const auto p=dir/"checkpoint";fs::create_directory(p);std::ofstream(p/"world.json")<<"revision 1";if(!checkpoint.open(p))throw std::runtime_error("checkpoint open");const auto d1=Checkpoint_Integrity::snapshot(checkpoint.working());if(!d1)throw std::runtime_error("digest");World_Wal w;check(w.create(dir/"real-base",*d1)&&w.append(first)==R::Committed,"bind journal to real checkpoint digest");w.close();std::ofstream(checkpoint.working()/"world.json",std::ios::trunc)<<"revision 2";if(!checkpoint.commit())throw std::runtime_error("checkpoint commit");const auto d2=Checkpoint_Integrity::snapshot(checkpoint.working());check(d2&&*d2!=*d1&&!w.open(dir/"real-base",*d2),"new checkpoint cannot replay old journal");check(w.open(dir/"real-base",*d1)&&same(w,{first}),"original checkpoint digest still accepted");}
 {World_Wal w;auto p=dir/"bounded";setup(p,w);std::string too_big(World_Wal::max_payload+1,'x');check(w.append(too_big)==R::Rejected&&same(w,{first}),"oversized batch rejected without mutation");}
#ifndef _WIN32
 {World_Wal w;auto p=dir/"link";setup(p,w);auto victim=dir/"victim";std::ofstream(victim)<<"safe";fs::create_symlink(victim,p/"txn-2.bin.tmp");check(w.append(second)==R::Uncertain,"temporary symlink rejected");std::ifstream in(victim);std::string s;in>>s;check(s=="safe","symlink target unchanged");check(w.append(second)==R::Rejected,"uncertain state disables append");fs::remove(p/"txn-2.bin.tmp");check(w.open(p,base)&&same(w,{first})&&w.append(second)==R::Committed,"recover and retry after rejection");}
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 {World_Wal w;setup(dir/"count",w);calls=0;check(w.append(second)==R::Committed&&calls==4,"four fsync boundaries per append");}
 for(int crash=0;crash<2;++crash)for(int point=1;point<=4;++point){World_Wal w;auto p=dir/("fault-"+std::to_string(crash)+"-"+std::to_string(point));setup(p,w);w.close();const auto pid=fork();if(pid==0){World_Wal x;if(!x.open(p,base))_exit(90);calls=0;if(crash)crash_at=point;else fail_at=point;auto r=x.append(second);_exit(r==R::Uncertain&&x.append(second)==R::Rejected?82:91);}int status=0;waitpid(pid,&status,0);check(WIFEXITED(status)&&WEXITSTATUS(status)==(crash?81:82),"fault reached "+std::to_string(crash)+":"+std::to_string(point));check(w.open(p,base),"reopen after fault");const auto expected=point<4?std::vector<std::string>{first}:std::vector<std::string>{first,second};check(same(w,expected),"exact published prefix after fault");check(w.append("next")==R::Committed,"continue after fault");auto v=expected;v.push_back("next");check(same(w,v),"no duplicated replay after continuing");}
#endif
 std::cout<<"WAL "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
