#include "world/storage/Chunk_IO.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
namespace fs=std::filesystem;
int main(){
 const auto root=fs::temp_directory_path()/("oc-read-precedence-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);
 int n=0,pass=0;auto check=[&](bool ok,const char* label){++n;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
 Chunk_Block_Grid gen,edit,update;gen.fill(Block_Types::Stone);gen.set_meta(1,1,1,3);edit.fill(Block_Types::Dirt);edit.set_meta(1,1,1,9);update.fill(Block_Types::Dirt);update.set_meta(1,1,1,11);
 const Region_File::Key a{1,0,0},b{2,0,0},c{3,0,0};
 auto reads=[&](Chunk_IO& io,const std::shared_ptr<Region_File>& r,const std::vector<Region_File::Key>& keys,const std::vector<int>& expected){std::vector<uint32_t> stages;io.read_batch(r,keys,stages);bool ok=stages.size()==expected.size();for(size_t i=0;i<stages.size();++i){auto s=stages[i];if(s==Chunk_IO::kNone)ok&=expected[i]==-1;else{ok&=expected[i]>=0&&io.stage(s).get_meta(1,1,1)==expected[i];io.release_stage(s);}}return ok;};
 {
 const auto prepared=root/"prepared";fs::create_directory(prepared);{Region_File seed(prepared/"world.region");check(seed.write(a,edit),"seed CPU edit");check(seed.write_recovery_batch({b},{&update}),"seed GPU data");}
 const auto blocked=root/"blocked";{std::ofstream(blocked)<<"blocked";}auto r=std::make_shared<Region_File>(blocked/"world.region");Chunk_IO io(4);
 check(io.enqueue_procedural_write(r,a,gen)&&io.enqueue_procedural_write(r,b,gen)&&io.enqueue_procedural_write(r,c,gen),"cold candidates admitted");
 check(!io.drain(),"failed cache retained");check(reads(io,r,{a,b,c},{-1,-1,-1}),"unavailable storage does not expose cache");check(!io.confirm_unsaved(r,c),"pending not absence proof");
 fs::remove(blocked);fs::rename(prepared,blocked);
 check(reads(io,r,{a,b,a},{9,11,9}),"saved CPU and GPU data outrank pending cache");
 check(io.enqueue_write(r,a,update),"required edit supersedes candidate");check(reads(io,r,{a,b},{11,11}),"required pending edit and GPU disk data returned");check(io.drain(),"writes finish");check(reads(io,r,{a,b,c},{11,11,3}),"committed cache is readable");check(r->recovery_snapshot_cached(b),"GPU provenance preserved");
 }
 {
 auto r=std::make_shared<Region_File>(root/"required.region");Chunk_IO io(2);check(io.enqueue_write(r,a,edit),"required write admitted");check(reads(io,r,{a,a},{9,9}),"required stage readable");check(io.drain(),"required drain");
 for(int i=0;i<16;++i){bool w=false,rd=false;std::thread writer([&]{w=io.enqueue_write(r,a,update);});std::thread reader([&]{std::vector<uint32_t> s;io.read_batch(r,{a},s);if(s.size()==1&&s[0]!=Chunk_IO::kNone){auto v=io.stage(s[0]).get_meta(1,1,1);rd=v==9||v==11;io.release_stage(s[0]);}});writer.join();reader.join();check(w&&rd&&io.drain()&&reads(io,r,{a},{11}),"concurrent read/write then authoritative read");if(!io.enqueue_write(r,a,edit)||!io.drain())return 2;}
 check(reads(io,r,{c},{-1})&&io.confirm_unsaved(r,c),"confirmed missing permits generation");
 }
 fs::remove_all(root);std::cout<<pass<<'/'<<n<<" checks\n";return pass!=n;
}
