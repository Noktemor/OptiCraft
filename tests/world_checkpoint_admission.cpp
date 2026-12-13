#include "world/storage/World_Checkpoint.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <array>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
static int sync_calls=0, fail_at=0, crash_at=0;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    ++sync_calls;
    if(sync_calls==fail_at){errno=EIO;return -1;}
    int result=__real_fsync(fd);
    if(result==0 && sync_calls==crash_at) _exit(81);
    return result;
}
#endif
namespace fs=std::filesystem;
static constexpr std::array names={"world.json","inventory.txt","wild_mobs.txt","dropped_items.txt","copper_logic_nether.txt","chunks/Terra.region","chunks/Hell.region","chunks/Rift.region"};
static bool put(const fs::path& p,int rev){return Atomic_File::replace(p,[&](std::ostream& out){out<<rev;});}
static bool write(const fs::path& p,int rev){for(auto n:names)if(!put(p/n,rev))return false;return true;}
static bool matches(const fs::path& p,int rev){for(auto n:names){int v=0;if(!(std::ifstream(p/n)>>v)||v!=rev)return false;}return true;}
static bool setup(const fs::path& root, World_Checkpoint& tx){return write(root,1)&&tx.open(root)&&matches(tx.working(),1);}
static bool recover(const fs::path& root,int rev=0){World_Checkpoint tx;if(!tx.open(root))return false;return rev?matches(tx.working(),rev):(matches(tx.working(),1)||matches(tx.working(),2));}
int main(){
 const auto base=fs::temp_directory_path()/ ("oc-tx-admission-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 int total=0,passed=0;auto check=[&](bool ok,const std::string& label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 const auto target=base/"atomic"/"inventory.txt";check(put(target,1),"atomic fixture");
 bool threw=false,ok=true;try{ok=Atomic_File::replace(target,[](std::ostream& out){out<<2;throw std::runtime_error("serializer");});}catch(...){threw=true;}
 check(!threw&&!ok,"serializer exception becomes failure");int old=0;std::ifstream(target)>>old;check(old==1,"old file survives serializer exception");
 ok=true;threw=false;try{ok=Atomic_File::replace(target,[](std::ostream& out){out<<2;throw std::bad_alloc();});}catch(...){threw=true;}
 check(!threw&&!ok,"allocation exception becomes failure");check(put(target,3),"subsequent write succeeds");
 check(!Atomic_File::replace(target,[](std::ostream& out){out.setstate(std::ios::failbit);}),"stream failure rejected");old=0;std::ifstream(target)>>old;check(old==3,"stream failure preserves target");
 for(int mode=0;mode<3;++mode){auto root=base/("invalid-"+std::to_string(mode));World_Checkpoint tx;check(setup(root,tx),"metadata fixture "+std::to_string(mode));check(write(tx.working(),2),"stage new revision");auto meta=tx.working()/"world.json";fs::remove(meta);if(mode==1){std::ofstream empty(meta);}else if(mode==2){fs::create_directory(meta);}check(!tx.commit(),"reject missing/empty/nonregular metadata "+std::to_string(mode));tx.close();check(recover(root,1),"old complete revision retained "+std::to_string(mode));}
 {auto root=base/"retry";World_Checkpoint tx;check(setup(root,tx),"retry fixture");fs::remove(tx.working()/"world.json");check(!tx.commit(),"incomplete publication refused");check(write(tx.working(),2)&&tx.commit(),"repair and retry same session");tx.close();check(recover(root,2),"retry new revision retained");}
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 int points=0;{World_Checkpoint tx;auto root=base/"probe";check(setup(root,tx)&&write(tx.working(),2),"fault probe fixture");sync_calls=0;ok=tx.commit();points=sync_calls;check(ok&&points>0,"count commit sync points");}
 int crashes=0,errors=0;
 for(int i=1;i<=points;++i){
   auto root=base/("crash-"+std::to_string(i));{World_Checkpoint tx;if(!setup(root,tx)||!write(tx.working(),2))continue;}
   pid_t child=fork();if(child==0){World_Checkpoint tx;if(!tx.open(root)||!write(tx.working(),2))_exit(2);sync_calls=0;crash_at=i;tx.commit();_exit(3);}int status=0;
   bool pass=child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81&&recover(root);crashes+=pass;check(pass,"process exit at sync "+std::to_string(i));
   auto err=base/("error-"+std::to_string(i));World_Checkpoint tx;if(!setup(err,tx)||!write(tx.working(),2))continue;sync_calls=0;fail_at=i;ok=tx.commit();fail_at=0;tx.close();pass=!ok&&recover(err);errors+=pass;check(pass,"fsync EIO at sync "+std::to_string(i));
 }
 std::cout<<"FAULT_SWEEP points="<<points<<" crash_coherent="<<crashes<<" error_coherent="<<errors<<'\n';check(crashes==points&&errors==points,"complete fault sweep");
#endif
 fs::remove_all(base);std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
