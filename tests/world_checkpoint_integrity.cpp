#include "world/storage/World_Checkpoint.h"
#include <chrono>
#include <iostream>
#include <array>
#include <stdexcept>
namespace fs=std::filesystem;
static constexpr std::array files={"world.json","inventory.txt","wild_mobs.txt","chunks/Terra.region","chunks/Hell.region","chunks/Rift.region","nested/empty"};
static bool put(const fs::path& p,const std::string& s){return Atomic_File::replace(p,[&](auto& out){out<<s;});}
static std::string contents(const char* f,int r){return std::string_view(f)=="nested/empty"?"":std::to_string(r)+":"+f;}
static bool state(const fs::path& p,int r){for(auto f:files)if(!put(p/f,contents(f,r)))return false;fs::create_directories(p/"empty dir");return true;}
static bool matches(const fs::path& p,int r){for(auto f:files){std::ifstream in(p/f,std::ios::binary);if(!in)return false;std::string s{std::istreambuf_iterator<char>(in),{}};if(s!=contents(f,r))return false;}return fs::is_directory(p/"empty dir")&&!fs::exists(p/"unexpected");}
static bool fixture(const fs::path& p){World_Checkpoint tx;return state(p,1)&&tx.open(p)&&state(tx.working(),2)&&tx.commit();}
static bool recover(const fs::path& p,int r){World_Checkpoint tx;return tx.open(p)&&matches(tx.working(),r);}
static bool rejected(const fs::path& p){World_Checkpoint tx;return !tx.open(p);}
static fs::path slot(const fs::path& p,int i){return p/".world_tx"/(i?"b":"a");}
int main(){
 const auto base=fs::temp_directory_path()/("oc-integrity-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 int total=0,passed=0;auto check=[&](bool ok,const std::string& name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
 auto make=[&](const std::string& name){auto p=base/name;if(!fixture(p))throw std::runtime_error("fixture "+name);return p;};
 {auto p=make("clean");check(recover(p,2),"clean latest revision");check(World_Checkpoint::metadata(p)==slot(p,1)/"world.json","menu points to latest metadata");}
 for(auto f:files){if(std::string_view(f)=="nested/empty")continue;auto p=make("flip-"+std::to_string(total));auto path=slot(p,1)/f;std::fstream io(path,std::ios::in|std::ios::out|std::ios::binary);io.put('9');io.close();check(recover(p,1),std::string("same-length corruption ")+f);}
 {auto p=make("truncate");fs::resize_file(slot(p,1)/"chunks/Terra.region",1);check(recover(p,1),"truncated region falls back");}
 {auto p=make("append");std::ofstream(slot(p,1)/"inventory.txt",std::ios::app)<<"!";check(recover(p,1),"appended bytes fall back");}
 {auto p=make("missing");fs::remove(slot(p,1)/"wild_mobs.txt");check(recover(p,1),"missing file falls back");}
 {auto p=make("missing-empty");fs::remove(slot(p,1)/"nested/empty");check(recover(p,1),"missing empty file falls back");}
 {auto p=make("extra");put(slot(p,1)/"unexpected","x");check(recover(p,1),"extra file falls back");}
 {auto p=make("tmp");put(slot(p,1)/"unexpected.tmp","x");check(recover(p,1),"extra temporary file in committed slot falls back");}
 {auto p=make("rename");fs::rename(slot(p,1)/"inventory.txt",slot(p,1)/"renamed.txt");check(recover(p,1),"renamed file falls back");}
 {auto p=make("empty-dir");fs::remove(slot(p,1)/"empty dir");check(recover(p,1),"missing empty directory falls back");}
 {auto p=make("extra-dir");fs::create_directory(slot(p,1)/"unexpected");check(recover(p,1),"extra directory falls back");}
 {auto p=make("symlink");fs::remove(slot(p,1)/"inventory.txt");std::error_code ec;fs::create_symlink(slot(p,0)/"inventory.txt",slot(p,1)/"inventory.txt",ec);if(!ec)check(recover(p,1),"symlink rejected before load");}
 {auto p=make("metadata");put(slot(p,1)/"world.json","damaged");check(World_Checkpoint::metadata(p)==slot(p,0)/"world.json","menu falls back on damaged metadata");check(recover(p,1),"corrupt metadata falls back");}
 {auto p=make("both");put(slot(p,1)/"inventory.txt","bad");put(slot(p,0)/"inventory.txt","bad");check(rejected(p),"both invalid fail closed");}
 {auto p=make("unpublished");state(slot(p,0),3);put(slot(p,1)/"inventory.txt","bad");check(rejected(p),"unpublished complete peer is not a backup");}
 {auto p=make("peer-only");state(slot(p,0),3);check(recover(p,2),"invalid peer cannot displace valid active");}
 {auto p=make("rollback-recommit");put(slot(p,1)/"inventory.txt","bad");World_Checkpoint tx;bool ok=tx.open(p)&&matches(tx.working(),1);check(ok,"rollback before recommit");check(ok&&state(tx.working(),3)&&tx.commit(),"recommit after rollback");tx.close();check(recover(p,3),"new revision after rollback");put(slot(p,1)/"wild_mobs.txt","bad");check(recover(p,1),"recommit preserved verified fallback");}
 {auto p=make("legacy");fs::remove(p/".world_tx/current.backup");put(p/".world_tx/current","OPTICRAFT_WORLD_TX_1 1\n");World_Checkpoint tx;bool ok=tx.open(p)&&matches(tx.working(),2);check(ok,"v1 pointer opens");check(ok&&state(tx.working(),3)&&tx.commit(),"v1 commit");tx.close();put(slot(p,0)/"wild_mobs.txt","bad");check(recover(p,2),"upgraded v1 has verified backup");}
 {auto p=make("legacy-no-fallback");fs::remove(p/".world_tx/current.backup");put(p/".world_tx/current","OPTICRAFT_WORLD_TX_1 1\n");fs::remove(slot(p,1)/"world.json");check(rejected(p),"v1 cannot assume peer was published");}
 {auto p=base/"first";World_Checkpoint tx;check(state(p,1)&&tx.open(p),"first snapshot");tx.close();state(slot(p,1),2);put(slot(p,0)/"inventory.txt","bad");check(rejected(p),"first revision has no published fallback");}
 {auto p=make("pointer");put(p/".world_tx/current","OPTICRAFT_WORLD_TX_2 1 malformed\n");check(recover(p,2),"malformed pointer recovers from mirror");}
 {auto p=make("commit-corrupt");World_Checkpoint tx;bool ok=tx.open(p);put(slot(p,1)/"inventory.txt","bad");check(ok&&state(tx.working(),3)&&tx.commit(),"commit preserves verified peer if active corrupts in session");tx.close();put(slot(p,1)/"inventory.txt","bad");check(recover(p,1),"verified peer survived in-session corruption");}
 {auto p=make("source-tmp");World_Checkpoint tx;bool ok=tx.open(p)&&put(tx.working()/"unexpected.tmp","transient")&&state(tx.working(),3)&&tx.commit();tx.close();check(ok&&recover(p,3),"working temporary files excluded before digest");}
 {auto p=make("failed-recommit");put(slot(p,1)/"inventory.txt","bad");World_Checkpoint tx;bool ok=tx.open(p)&&state(tx.working(),3);std::error_code ec;fs::create_symlink(tx.working()/"world.json",tx.working()/"invalid-link",ec);if(!ec){check(ok&&!tx.commit(),"failed publication after rollback");tx.close();check(recover(p,1),"failed publication preserves verified fallback");}}
 fs::remove_all(base);std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
