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
static bool put(const fs::path& p,const std::string& s){return Atomic_File::replace(p,[&](auto& out){out.write(s.data(),s.size());});}
static std::string read(const fs::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static const std::string large(128*1024,'a'), changed(128*1024,'b');
static fs::path slot(const fs::path& p,int i){return p/".world_tx"/(i?"b":"a");}
static bool setup(const fs::path& p,World_Checkpoint& tx){return put(p/"world.json","1")&&put(p/"nested/deep/Terra.region",large)&&put(p/"inventory.txt","1")&&tx.open(p)&&put(tx.working()/"world.json","2")&&tx.commit();}
int main(int argc,char** argv){
 const auto base=fs::temp_directory_path()/("oc-reuse-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 if(argc>1&&(std::string_view(argv[1])=="--bench"||std::string_view(argv[1])=="--bench-changed")){
  const bool mutate=std::string_view(argv[1])=="--bench-changed";
  World_Checkpoint tx;auto p=base/"bench";std::string data(128*1024*1024,'x');for(size_t i=0;i<data.size();i+=4096)data[i]=static_cast<char>(i/4096);if(!put(p/"world.json","1")||!put(p/"chunks/Terra.region",data)||!tx.open(p)||!tx.commit())return 2;
  std::array<double,5> ms{};for(int i=0;i<5;++i){if(!put(tx.working()/"world.json",std::to_string(i+2)))return 2;if(mutate){std::fstream out(tx.working()/"chunks/Terra.region",std::ios::binary|std::ios::in|std::ios::out);out.seekp(-1,std::ios::end);out.put(static_cast<char>('a'+i));out.close();if(!out||!Durable_File::sync(tx.working()/"chunks/Terra.region"))return 2;}auto t=std::chrono::steady_clock::now();if(!tx.commit())return 2;ms[i]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();}
  std::sort(ms.begin(),ms.end());std::cout<<"median_ms="<<ms[2]<<" samples=";for(auto m:ms)std::cout<<m<<',';std::cout<<'\n';tx.close();fs::remove_all(base);return 0;
 }
 int total=0,passed=0;auto check=[&](bool ok,const std::string& s){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<s<<'\n';};
 auto prep=[&](const std::string& name,World_Checkpoint& tx){auto p=base/name;if(!setup(p,tx))throw std::runtime_error(name);return p;};
 {World_Checkpoint tx;auto p=prep("reuse",tx);auto f=slot(p,0)/"nested/deep/Terra.region";auto stamp=fs::last_write_time(f)-std::chrono::hours(24);fs::last_write_time(f,stamp);fs::last_write_time(tx.working()/"nested/deep/Terra.region",stamp);check(put(tx.working()/"world.json","3")&&tx.commit(),"commit unchanged region");check(fs::last_write_time(f)==stamp,"unchanged large file retained without rewriting");check(read(f)==large,"retained bytes correct");check(put(tx.working()/"nested/deep/Terra.region",changed)&&read(f)==large,"working mutation cannot affect committed slot");}
 {World_Checkpoint tx;auto p=prep("changed",tx);auto f=slot(p,0)/"nested/deep/Terra.region";auto stamp=fs::last_write_time(f);check(put(tx.working()/"nested/deep/Terra.region",changed),"change equal size");fs::last_write_time(tx.working()/"nested/deep/Terra.region",stamp);check(tx.commit()&&read(f)==changed,"same size and timestamp change copied");}
 {World_Checkpoint tx;auto p=prep("stale",tx);auto dest=slot(p,0);check(put(dest/"stale/extra","bad")&&put(dest/"extra.tmp","tmp")&&put(tx.working()/"skip.tmp","tmp"),"stale entries fixture");fs::remove(tx.working()/"inventory.txt");fs::create_directory(tx.working()/"empty");check(tx.commit(),"reconcile stale tree");check(!fs::exists(dest/"stale")&&!fs::exists(dest/"extra.tmp")&&!fs::exists(dest/"skip.tmp")&&!fs::exists(dest/"inventory.txt")&&fs::is_directory(dest/"empty"),"exact destination tree");}
 {World_Checkpoint tx;auto p=prep("types",tx);auto dest=slot(p,0);fs::remove_all(dest/"nested");check(put(dest/"nested","file")&&put(tx.working()/"other","new"),"type fixture");fs::create_directory(dest/"other");check(tx.commit()&&read(dest/"nested/deep/Terra.region")==large&&read(dest/"other")=="new","directory/file type changes reconciled");}
#ifndef _WIN32
 {World_Checkpoint tx;auto p=prep("links",tx);auto dest=slot(p,0)/"nested/deep/Terra.region";fs::remove(dest);fs::create_hard_link(tx.working()/"nested/deep/Terra.region",dest);check(tx.commit()&&fs::hard_link_count(dest)==1&&!fs::equivalent(dest,tx.working()/"nested/deep/Terra.region"),"hardlinked destination replaced");}
 {World_Checkpoint tx;auto p=prep("symlink",tx);auto dest=slot(p,0)/"nested";fs::remove_all(dest);fs::create_directory_symlink(tx.working()/"nested",dest);check(tx.commit()&&!fs::is_symlink(dest)&&read(dest/"deep/Terra.region")==large,"symlink directory replaced without following");}
 {World_Checkpoint tx;auto p=prep("badsource",tx);fs::create_symlink(tx.working()/"world.json",tx.working()/"bad");check(!tx.commit(),"source link rejected");tx.close();check(tx.open(p)&&read(tx.working()/"world.json")=="2","previous active preserved after rejection");}
#endif
 std::cout<<"FUNCTIONAL "<<passed<<'/'<<total<<'\n';
#if defined(OPTICRAFT_TEST_WRAP_FSYNC) && !defined(_WIN32)
 auto change=[](World_Checkpoint& tx){return put(tx.working()/"world.json","3")&&put(tx.working()/"inventory.txt","3");};
 auto coherent=[](const fs::path& p){World_Checkpoint tx;if(!tx.open(p))return false;auto w=tx.working();auto r=read(w/"world.json"),inv=read(w/"inventory.txt");return read(w/"nested/deep/Terra.region")==large&&((r=="2"&&inv=="1")||(r=="3"&&inv=="3"));};
 int points=0;{World_Checkpoint tx;auto p=prep("probe",tx);if(!change(tx))return 2;calls=0;check(tx.commit(),"measure sync points");points=calls;std::cout<<"SYNC_POINTS "<<points<<'\n';}
 for(int i=1;i<=points;++i){
  auto p=base/("crash"+std::to_string(i));{World_Checkpoint tx;if(!setup(p,tx))return 2;}
  pid_t child=fork();if(child==0){World_Checkpoint tx;if(!tx.open(p)||!change(tx))_exit(2);calls=0;crash_at=i;tx.commit();_exit(3);}int status=0;bool stopped=child>0&&waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==81;
  check(stopped&&coherent(p),"crash coherence "+std::to_string(i));
  World_Checkpoint tx;auto q=prep("error"+std::to_string(i),tx);if(!change(tx))return 2;calls=0;fail_at=i;bool ok=tx.commit();fail_at=0;tx.close();check(!ok&&coherent(q),"EIO coherence "+std::to_string(i));
 }
#endif
 fs::remove_all(base);std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
