#include "world/storage/World_Checkpoint.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <sstream>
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
static bool put(const fs::path& p,const std::string& s){return Atomic_File::replace(p,[&](auto& out){out<<s;});}
static std::string read(const fs::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static bool state(const fs::path& p,int r){return put(p/"world.json",std::to_string(r))&&put(p/"inventory.txt",std::to_string(r))&&put(p/"chunks/Terra.region",std::to_string(r));}
static bool matches(const fs::path& p,int r){auto s=std::to_string(r);return read(p/"world.json")==s&&read(p/"inventory.txt")==s&&read(p/"chunks/Terra.region")==s;}
static fs::path txdir(const fs::path& p){return p/".world_tx";}
static fs::path primary(const fs::path& p){return txdir(p)/"current";}
static fs::path backup(const fs::path& p){return txdir(p)/"current.backup";}
static bool mirrored(const fs::path& p){auto s=read(primary(p));return s.starts_with("OPTICRAFT_WORLD_TX_3 ")&&s==read(backup(p));}
static bool first(const fs::path& p){World_Checkpoint tx;return state(p,1)&&tx.open(p)&&matches(tx.working(),1);}
static bool next(const fs::path& p,int r){World_Checkpoint tx;return tx.open(p)&&state(tx.working(),r)&&tx.commit();}
static bool recover(const fs::path& p,int r=0){World_Checkpoint tx;return tx.open(p)&&(r?matches(tx.working(),r):(matches(tx.working(),1)||matches(tx.working(),2)));}
// After losing current, the survivor must be a real replicated record and
// the restored data must match its named slot, not a remigrated legacy tree.
static bool recover_mirror(const fs::path& p){
    std::istringstream in(read(backup(p)));std::string magic;int active=-1;
    if(!(in>>magic>>active)||magic!="OPTICRAFT_WORLD_TX_3"||(active!=0&&active!=1))return false;
    int rev=0;if(!(std::ifstream(txdir(p)/(active?"b":"a")/"world.json")>>rev)||(rev!=1&&rev!=2))return false;
    return recover(p,rev)&&mirrored(p);
}
static bool reject(const fs::path& p){World_Checkpoint tx;return !tx.open(p);}
int main(){
 const auto base=fs::temp_directory_path()/("oc-pointer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 int total=0,passed=0;auto check=[&](bool ok,const std::string& name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 auto make=[&](const std::string& name){auto p=base/name;if(!first(p)||!next(p,2))throw std::runtime_error("fixture "+name);return p;};
 {auto p=make("clean");check(mirrored(p),"successful commit duplicates checksummed pointer");check(recover(p,2),"latest revision readable");}
 {auto p=make("missing");fs::remove(primary(p));check(World_Checkpoint::metadata(p)==txdir(p)/"b/world.json","menu uses surviving pointer");check(recover(p,2),"missing primary restores latest");check(mirrored(p),"primary repaired on open");}
 {auto p=make("malformed");put(primary(p),"broken");check(recover(p,2),"malformed primary restores latest");check(mirrored(p),"malformed primary repaired");}
 {auto p=make("slot-flip");auto s=read(primary(p));auto at=s.find(' ');s.at(at+1)='0';put(primary(p),s);check(recover(p,2),"valid-looking slot bit change rejected by pointer checksum");}
 {auto p=make("digest-flip");auto s=read(primary(p));auto at=s.find(' ',s.find(' ')+1)+1;s.at(at)=s.at(at)=='0'?'1':'0';put(primary(p),s);check(recover(p,2),"valid-looking digest mutation recovers from backup");}
 {auto p=make("oversize");put(primary(p),std::string(4096,'x'));check(recover(p,2)&&mirrored(p),"oversized damaged primary is repaired");}
 {auto p=make("backup-only-damaged");put(backup(p),"broken");check(recover(p,2),"corrupted mirror does not displace primary");check(mirrored(p),"corrupted mirror repaired");}
 {auto p=make("backup-missing");fs::remove(backup(p));check(recover(p,2),"missing mirror does not displace primary");check(mirrored(p),"missing mirror repaired");}
 {auto p=make("both-missing");fs::remove(primary(p));fs::remove(backup(p));check(World_Checkpoint::metadata(p).empty(),"menu rejects both pointers lost");check(reject(p),"both missing fail closed rather than import stale legacy");check(matches(p,1),"original legacy data left untouched");}
 {auto p=make("both-broken");put(primary(p),"broken");put(backup(p),"broken");check(reject(p),"both corrupt fail closed");}
 {auto p=make("backup-broken");fs::remove(primary(p));put(backup(p),"OPTICRAFT_WORLD_TX_3 1 0000000000000000 0000000000000000 - - 0000000000000000\n");check(reject(p),"invalid surviving checksum cannot publish snapshot");}
 {auto p=make("rollback");fs::remove(primary(p));put(txdir(p)/"b/inventory.txt","damaged");check(recover(p,1),"backup permits verified previous snapshot after active corruption");check(next(p,3)&&mirrored(p)&&recover(p,3),"recommit following mirror recovery and rollback");}
 {auto p=make("unpublished");fs::remove(primary(p));state(txdir(p)/"a",3);put(txdir(p)/"b/inventory.txt","damaged");check(reject(p),"mirror never authorizes overwritten unpublished peer");}
 {auto p=base/"stale";check(first(p),"stale mirror fixture");auto old=read(primary(p));check(next(p,2),"new primary published");put(backup(p),old);check(recover(p,2),"valid newer primary wins over stale mirror");check(mirrored(p),"stale mirror repaired");fs::remove(primary(p));check(recover(p,2),"repaired mirror now recovers new revision");}
 {auto p=base/"only-old";check(first(p),"stale-only fixture");auto old=read(primary(p));check(next(p,2),"publish newer state");put(backup(p),old);fs::remove(primary(p));check(recover(p,1),"stale surviving mirror recovers only its published revision");}
 {auto p=make("in-session");World_Checkpoint tx;bool ok=tx.open(p);fs::remove(primary(p));check(ok&&state(tx.working(),3)&&tx.commit(),"commit repairs missing primary before recycling slot");tx.close();fs::remove(primary(p));check(recover(p,3),"new mirrored revision survives deletion");}
 {auto p=make("v1");fs::remove(backup(p));put(primary(p),"OPTICRAFT_WORLD_TX_1 1\n");check(recover(p,2),"TX1 opens");check(mirrored(p),"TX1 upgraded on open");fs::remove(primary(p));check(recover(p,2),"upgraded TX1 has mirror");}
 {auto p=make("v2");std::istringstream in(read(primary(p)));std::string magic,a,b,c,d,e;in>>magic>>a>>b>>c>>d>>e;fs::remove(backup(p));put(primary(p),"OPTICRAFT_WORLD_TX_2 "+a+" "+b+" "+c+" "+d+" "+e+"\n");check(recover(p,2),"TX2 opens");check(mirrored(p),"TX2 upgraded on open");fs::remove(primary(p));check(recover(p,2),"upgraded TX2 has mirror");}
 std::cout<<"FUNCTIONAL "<<passed<<'/'<<total<<'\n';
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 int points=0;{auto p=base/"probe";World_Checkpoint tx;bool ok=first(p)&&tx.open(p)&&state(tx.working(),2);sync_calls=0;ok=ok&&tx.commit();points=sync_calls;check(ok&&points>0,"count publication sync boundaries");}
 int crash_ok=0,error_ok=0;
 for(int i=1;i<=points;++i){
   auto p=base/("crash-"+std::to_string(i));if(!first(p))throw std::runtime_error("crash fixture");
   pid_t child=fork();if(child==0){World_Checkpoint tx;if(!tx.open(p)||!state(tx.working(),2))_exit(2);sync_calls=0;crash_at=i;tx.commit();_exit(3);}int status=0;
   bool stopped=child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81;
   fs::remove(primary(p));bool ok=stopped&&recover_mirror(p);crash_ok+=ok;check(ok,"crash then primary loss at sync "+std::to_string(i));
   auto q=base/("error-"+std::to_string(i));World_Checkpoint tx;if(!first(q)||!tx.open(q)||!state(tx.working(),2))throw std::runtime_error("error fixture");
   sync_calls=0;fail_at=i;bool committed=tx.commit();fail_at=0;tx.close();fs::remove(primary(q));ok=!committed&&recover_mirror(q);error_ok+=ok;check(ok,"EIO then primary loss at sync "+std::to_string(i));
 }
 std::cout<<"FAULT_SWEEP points="<<points<<" crash_coherent="<<crash_ok<<" error_coherent="<<error_ok<<'\n';check(crash_ok==points&&error_ok==points,"all publication boundaries survive subsequent primary loss");
 // Recovery itself must not destroy the last valid record on failed repair.
 for(int i=1;i<=2;++i){auto p=make("repair-error-"+std::to_string(i));auto survivor=read(backup(p));fs::remove(primary(p));World_Checkpoint tx;sync_calls=0;fail_at=1+i;bool ok=tx.open(p);fail_at=0;tx.close();check(!ok&&read(backup(p))==survivor&&recover(p,2),"failed pointer repair preserves surviving mirror "+std::to_string(i));}
#endif
 fs::remove_all(base);std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
