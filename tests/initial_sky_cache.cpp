#include "world/storage/Chunk_IO.h"
#include "world/storage/World_File.h"
#include "world/lighting/Initial_Sky_Cache.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <iterator>

namespace fs=std::filesystem;
using namespace Initial_Sky_Cache;
static int total=0,failed=0;
static void check(bool good,const char* msg){++total;failed+=!good;if(!good)std::cerr<<"FAIL "<<msg<<'\n';}
static auto file_bytes(const fs::path& p){std::ifstream in(p,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(in),{});}
static bool equal_grid(const Chunk_Light_Grid& a,const Chunk_Light_Grid& b){
    for(int y=0;y<Config::chunk_height;++y)for(int z=0;z<Config::chunk_size;++z)
        for(int x=0;x<Config::chunk_size;++x)if(a.get(x,y,z)!=b.get(x,y,z))return false;
    return true;
}
int main(){
    const Context ctx{{123,6,0,2,0x100,-1u,3,19},"Classic"};
    std::array<bool,6> optics{true,false,false,true,false,false};
    const std::array<uint16_t,3> palette{3,0,1};
    Chunk_Light_Grid mixed;
    std::array<uint32_t,Config::chunk_size*Config::chunk_size> cutoffs{};
    for(size_t i=0;i<cutoffs.size();++i)cutoffs[i]=i%(Config::chunk_height+1);
    mixed.set_initial_direct_sky(cutoffs,0);
    const auto snap=encode(ctx,palette,optics,mixed);
    Chunk_Light_Grid out;
    check(snap&&restore(*snap,ctx,palette,optics,out)&&equal_grid(mixed,out),"roundtrip cutoff");
    for(size_t i=0;i<ctx.words.size();++i){auto mismatch=ctx;++mismatch.words[i];check(!restore(*snap,mismatch,palette,optics,out)&&equal_grid(mixed,out),"context mismatch");}
    auto wrong=ctx;wrong.preset="Islands";check(!restore(*snap,wrong,palette,optics,out),"preset mismatch");
    auto changed=optics;changed[1]=true;check(!restore(*snap,ctx,palette,changed,out),"changed optical property");
    std::array<uint16_t,2> subset{1,0};check(restore(*snap,ctx,subset,optics,out),"palette reordered and compacted");
    std::array<uint16_t,2> unknown{1,2};check(!restore(*snap,ctx,unknown,optics,out),"unknown palette member");
    Chunk_Light_Grid nonseed;nonseed.fill(1);check(!encode(ctx,palette,optics,nonseed),"block light cannot masquerade as initial seed");
    nonseed.fill(0);nonseed.fill_sky(14);check(!encode(ctx,palette,optics,nonseed),"lateral sky cannot masquerade as seed");
    for(size_t n=0;n<snap->size();++n)check(!restore(std::span<const uint8_t>(*snap).first(n),ctx,palette,optics,out)&&equal_grid(mixed,out),"truncated seed leaves output unchanged");
    for(int v:{0,240}){Chunk_Light_Grid u;u.fill_sky(uint8_t(v>>4));auto s=encode(ctx,palette,optics,u);check(s&&restore(*s,ctx,palette,optics,out)&&equal_grid(u,out),"uniform seed");}
    auto root=fs::temp_directory_path()/("opticraft-initial-sky-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    const Region_File::Key key{-1,3,19}, oldkey{-1,4,19}, recoverykey{-1,5,19};
    Chunk_Block_Grid blocks;blocks.fill(Block_Types::Air);blocks.set(1,2,3,Block_Types::Dirt);blocks.set_meta(1,2,3,9);
    auto diskseed=encode(ctx,blocks.palette(),optics,mixed);check(bool(diskseed),"disk seed constructed");
    const auto path=root/"Terra.region";
    {auto region=Region_File::get(path);Chunk_IO io(4);
     check(io.enqueue_procedural_write(region,key,blocks,diskseed)&&io.drain(),"async procedural write with seed");
     check(region->write(oldkey,blocks),"old record format written");
     check(region->write_recovery_batch({recoverykey},{&blocks}),"GPU recovery format unaffected");
     check(region->recovery_snapshot_cached(recoverykey)&&!region->recovery_snapshot_cached(key),"seed does not grant recovery admission");
     std::vector<uint32_t> stages;io.read_batch(region,{key,oldkey},stages);
     check(stages.size()==2&&stages[0]!=Chunk_IO::kNone&&stages[1]!=Chunk_IO::kNone,"batch read");
     if(stages.size()==2&&stages[0]!=Chunk_IO::kNone&&stages[1]!=Chunk_IO::kNone){
         auto& g=io.stage(stages[0]);auto& old=io.stage(stages[1]);
         check(g.initial_sky_cache()&&*g.initial_sky_cache()==*diskseed&&g.get_meta(1,2,3)==9,"seed and metadata in same stage");
         check(!old.initial_sky_cache(),"legacy cache miss");
         auto copy=g;auto taken=copy.take_initial_sky_cache();check(taken&&!copy.initial_sky_cache(),"consume optional stage payload");
         g.set(1,2,3,g.get(1,2,3));check(bool(g.initial_sky_cache()),"no-op edit preserves seed");
         g.set(1,2,3,Block_Types::Air);check(!g.initial_sky_cache(),"changed voxel discards seed");
         io.release_stage(stages[0]);io.release_stage(stages[1]);
     }
    }
    Region_File::forget_under(root);
    {auto region=Region_File::get(path);Chunk_Block_Grid g;
     check(region->read(key,g)&&g.initial_sky_cache()&&restore(*g.initial_sky_cache(),ctx,g.palette(),optics,out)&&equal_grid(mixed,out),"reopen and restore real persisted seed");
     check(region->recovery_snapshot_cached(recoverykey)&&!region->recovery_snapshot_cached(key),"reopen recovery separation");
     auto bytes=file_bytes(path);check(region->write_if_changed(key,g)&&file_bytes(path)==bytes,"identical snapshot no disk rewrite");
     check(region->read(oldkey,g)&&!g.initial_sky_cache(),"reused output clears stale seed");
     check(region->read(key,g)&&g.initial_sky_cache(),"reload seed before edit");
     g.set(2,2,2,Block_Types::Stone);check(region->write(key,g),"edit commits without stale seed");
     check(region->read(key,g)&&!g.initial_sky_cache()&&g.get(2,2,2)==Block_Types::Stone,"edited blocks win");
     check(region->write_procedural_batch({key},{&blocks}),"insert-only path ignores existing record");
     check(region->read(key,g)&&g.get(2,2,2)==Block_Types::Stone&&!g.initial_sky_cache(),"no stale procedural override");
     auto invalid=std::make_shared<Bytes>(*diskseed);invalid->pop_back();blocks.set_initial_sky_cache(invalid);
     check(region->write(key,blocks)&&region->read(key,g)&&g.initial_sky_cache()&&g.get_meta(1,2,3)==9,"valid blocks survive malformed optional payload");
     check(!restore(*g.initial_sky_cache(),ctx,g.palette(),optics,out),"malformed optional payload is cache miss");
     // Cache bound to known IDs; unknown blocks are sanitized on read.
     auto bad=blocks;bad.set(0,0,0,static_cast<Block_Types>(60000));bad.set_initial_sky_cache(diskseed);
     check(region->write(key,bad)&&region->read(key,g)&&!g.initial_sky_cache()&&g.get(0,0,0)==Block_Types::Air,"sanitized IDs discard cache");
     check(region->write(key,blocks),"fixture for full-record corruption");
    }
    Region_File::forget_under(root);
    // Locate the newest optional payload by scanning for the marker. Corrupt all
    // copies so neither a reused nor a COW extent can accidentally pass the CRC.
    {auto bytes=file_bytes(path);size_t matches=0;
     for(size_t i=0;i+magic.size()<bytes.size();++i)if(std::equal(magic.begin(),magic.end(),bytes.begin()+i,[](uint8_t a,char b){return a==uint8_t(b);})){bytes[i+magic.size()]^=1;++matches;}
     check(matches>0,"found CRC-covered seed bytes");std::ofstream f(path,std::ios::binary|std::ios::trunc);f.write(bytes.data(),bytes.size());}
    {Region_File region(path);Chunk_Block_Grid g;check(!region.read(key,g),"CRC rejects corrupted block+seed record");check(region.read(oldkey,g),"other records remain readable");}
    Region_File::forget_under(root);fs::remove_all(root);
    std::cout<<"RESULT "<<total-failed<<'/'<<total<<" passed\n";return failed?1:0;
}
