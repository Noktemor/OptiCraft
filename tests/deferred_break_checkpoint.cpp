#include "world/blocks/Deferred_Break_Effects.h"
#include "world/storage/World_Checkpoint.h"
#include "world/storage/Atomic_File.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <filesystem>
namespace fs=std::filesystem;
using J=Deferred_Break_Effects;
static bool write(const fs::path& p,int rev){
 J terra,hell,rift;terra.admit({31,rev,0},0,true);hell.admit({-32,rev,0},1,false);rift.admit({0,rev,31},6,false);
 auto save=[&](const char* name,const J& j){return Atomic_File::replace(p/name,[&](std::ostream& out){j.save(out);});};
 return save("deferred_breaks.txt",terra)&&save("deferred_breaks_nether.txt",hell)&&save("deferred_breaks_end.txt",rift)&&Atomic_File::replace(p/"world.json",[&](std::ostream& out){out<<rev;})&&Atomic_File::replace(p/"inventory.txt",[&](std::ostream& out){out<<rev;});
}
static bool matches(const fs::path& p,int rev){
 auto read=[&](const char* name,glm::ivec3 pos,int index,bool drops){J j;std::ifstream in(p/name);if(!j.load(in)||j.size()!=1)return false;bool ok=false;j.retry([&](auto v,int i,bool d){ok=v==pos&&i==index&&d==drops;return J::Result::Done;});return ok;};
 int world=0,inv=0;std::ifstream(p/"world.json")>>world;std::ifstream(p/"inventory.txt")>>inv;
 return world==rev&&inv==rev&&read("deferred_breaks.txt",{31,rev,0},0,true)&&read("deferred_breaks_nether.txt",{-32,rev,0},1,false)&&read("deferred_breaks_end.txt",{0,rev,31},6,false);
}
int main(){const auto root=fs::temp_directory_path()/("opticraft-deferred-break-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);int total=0,pass=0;auto check=[&](bool ok,const char* label){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};World_Checkpoint tx;
 check(write(root,1),"three dimension legacy fixture");check(tx.open(root)&&matches(tx.working(),1),"initial journal publication");check(write(tx.working(),2),"mutate all journals in work");tx.close();check(tx.open(root)&&matches(tx.working(),1),"unpublished changes discarded");check(write(tx.working(),2)&&tx.commit(),"complete snapshot published");tx.close();check(tx.open(root)&&matches(tx.working(),2),"three separate journals restored");check(write(tx.working(),3),"stage failed publication");std::error_code ec;fs::create_symlink(tx.working()/"inventory.txt",tx.working()/"invalid",ec);if(!ec){check(!tx.commit(),"invalid file cancels publication");fs::remove(tx.working()/"invalid",ec);}tx.close();check(tx.open(root)&&matches(tx.working(),2),"previous complete snapshot preserved");tx.close();fs::remove_all(root);std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
