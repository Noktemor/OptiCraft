#include "world/storage/Chunk_IO.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
namespace fs=std::filesystem;
static bool conditional(Region_File& r,const std::vector<Region_File::Key>& keys,const std::vector<const Chunk_Block_Grid*>& data){
#ifdef OC_BEFORE
    return r.write_batch(keys,data);
#else
    return r.write_procedural_batch(keys,data);
#endif
}
int main(){
    const auto root=fs::temp_directory_path()/("oc-procedural-precedence-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);
    int n=0,pass=0;auto check=[&](bool ok,const char* msg){++n;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
    Chunk_Block_Grid generated,edited;generated.fill(Block_Types::Stone);generated.set_meta(1,1,1,3);edited.fill(Block_Types::Dirt);edited.set_meta(1,1,1,9);
    const Region_File::Key k{1,0,1}, k2{2,0,1}, k3{3,0,1};
    auto equals=[&](Region_File& r,Region_File::Key key,int meta){Chunk_Block_Grid out;return r.read(key,out)&&out.get_meta(1,1,1)==meta;};
    auto pending_equals=[&](Chunk_IO& io,const std::shared_ptr<Region_File>& r,int meta){std::vector<uint32_t> stages;io.read_batch(r,{k},stages);if(stages.size()!=1||stages[0]==Chunk_IO::kNone)return false;auto v=io.stage(stages[0]).get_meta(1,1,1);io.release_stage(stages[0]);return v==meta;};
    {
        auto r=std::make_shared<Region_File>(root/"saved.region");Chunk_IO io(4);
        check(io.enqueue_write(r,k,edited)&&io.drain(),"required edit saved");
        check(!io.enqueue_procedural_write(r,k,generated),"late generator denied on saved key");
        check(io.drain()&&equals(*r,k,9),"late generator cannot overwrite saved edit");
        check(io.enqueue_procedural_write(r,k2,generated)&&io.drain(),"new procedural cache accepted");
        check(equals(*r,k2,3),"new procedural snapshot stored");
        check(io.enqueue_write(r,k2,edited)&&io.drain()&&equals(*r,k2,9),"required edit replaces procedural cache");
        check(r->write_recovery_batch({k3},{&edited}),"GPU recovery snapshot prepared");
        check(conditional(*r,{k,k3},{&generated,&generated}),"conditional batch completes on existing keys");
        check(equals(*r,k,9),"conditional batch protects edit under disk lock");
        check(equals(*r,k3,9)&&r->recovery_snapshot_cached(k3),"conditional batch protects GPU provenance");
    }
    {
        const auto path=root/"blocked";{std::ofstream(path)<<"blocked";}
        auto r=std::make_shared<Region_File>(path/"world.region");Chunk_IO io(1);
        check(io.enqueue_write(r,k,edited),"required edit admitted before storage failure");
        check(!io.drain(),"required failure retains snapshot");
        check(!io.enqueue_procedural_write(r,k,generated),"late procedural write cannot coalesce failed required edit");
        check(pending_equals(io,r,9),"pending read retains edited state");
        fs::remove(path);fs::create_directory(path);
        check(io.drain()&&equals(*r,k,9),"retry preserves required state");
    }
    {
        const auto path=root/"blocked2";{std::ofstream(path)<<"blocked";}
        auto r=std::make_shared<Region_File>(path/"world.region");Chunk_IO io(1);
        check(io.enqueue_procedural_write(r,k,generated),"procedural request admitted before failure");
        check(!io.drain(),"failed optional write retained conservatively");
        check(io.enqueue_write(r,k,edited),"required edit promotes failed procedural entry in one stage");
        check(pending_equals(io,r,9),"promoted snapshot is latest");
        fs::remove(path);fs::create_directory(path);
        check(io.drain()&&equals(*r,k,9),"promoted snapshot saved");
    }
    {
        auto path=root/"cold.region";{Region_File seed(path);check(seed.write(k,edited),"seed cold region");}
        auto r=std::make_shared<Region_File>(path);Chunk_IO io(4);
        check(r->cached_presence(k)==Region_File::Presence::Unknown,"cold index unknown at enqueue");
        check(io.enqueue_procedural_write(r,k,generated)&&io.drain(),"cold procedural request completes");
        check(equals(*r,k,9),"disk-side absence check protects cold saved edit");
        check(conditional(*r,{k,k2,k2},{&generated,&generated,&edited}),"mixed and duplicate conditional keys accepted");
        check(equals(*r,k,9)&&equals(*r,k2,3),"only first absent entry inserted");
    }
    {
        auto r=std::make_shared<Region_File>(root/"concurrent.region");Chunk_IO io(8);
        for(int i=0;i<32;++i){const Region_File::Key key{i,0,0};bool required=false;std::thread a([&]{io.enqueue_procedural_write(r,key,generated);});std::thread b([&]{required=io.enqueue_write(r,key,edited);});a.join();b.join();check(required&&io.drain()&&equals(*r,key,9),"concurrent generator and edit: edit wins");}
    }
    fs::remove_all(root);std::cout<<pass<<'/'<<n<<" checks\n";return pass!=n;
}
