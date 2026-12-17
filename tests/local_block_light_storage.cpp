#include "world/storage/Chunk_IO.h"
#include "world/lighting/Local_Block_Light_Cache.h"
#include <filesystem>
#include <chrono>
#include <iostream>
#include <fstream>
#include <iterator>
namespace fs=std::filesystem;
using namespace Local_Block_Light_Cache;
int main(){
    int n=0,fail=0;auto check=[&](bool ok,const char* s){++n;fail+=!ok;if(!ok)std::cerr<<"FAIL "<<s<<'\n';};
    auto root=fs::temp_directory_path()/("opticraft-local-light-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);auto path=root/"Terra.region";Region_File::Key key{1,2,-3};
    auto& r=Block_Registry::get_instance();const std::span<const bool> t(r.sky_transparent_table(),r.id_capacity());const std::span<const uint8_t> e(r.light_emission_table(),r.id_capacity());
    Chunk_Block_Grid blocks;blocks.fill(Block_Types::Air);blocks.set(31,16,16,static_cast<Block_Types>(3));blocks.set_meta(31,16,16,9);
    check(e[3]==15,"fixture emission");
    auto index=[](size_t x,size_t y,size_t z){return (y*32+z)*32+x;};
    // Only the owner computes the field; storage receives it as data.
    const auto computed=[&](const Chunk_Block_Grid& g){
        std::array<Block_ID,count> flat;g.unpack(flat.data());Levels levels;solve(flat,t,e,levels);
        auto snapshot=std::make_shared<Light_Save_Certificate::Snapshot>();snapshot->target.assign_local_block_levels(levels);return snapshot;
    };
    {auto region=Region_File::get(path);Chunk_IO io(4);
     check(io.enqueue_write(region,key,blocks)&&io.drain(),"generic write succeeds without a light calculation");
     Chunk_Block_Grid raw;check(region->read(key,raw)&&!raw.initial_sky_cache(),"generic write does not silently compute local light");
     check(io.enqueue_live_write(region,key,blocks,computed(blocks))&&io.drain(),"author write with certified owner cache");
     check(!blocks.initial_sky_cache(),"source blocks not mutated by writer");
     auto bytes=[&]{std::ifstream f(path,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(f),{});};
     const auto before=bytes();check(io.enqueue_write(region,key,blocks)&&io.drain()&&before==bytes(),"identical authored blocks and light do not rewrite OPCR");}
    Region_File::forget_under(root);
    {auto region=Region_File::get(path);Chunk_Block_Grid loaded;Parts p;Levels l;
     check(region->read(key,loaded)&&loaded.initial_sky_cache(),"cache survived reopen");
     check(loaded.initial_sky_cache()&&split(*loaded.initial_sky_cache(),p)&&restore_local(p,loaded.palette(),t,e,l)&&l[index(30,16,16)]==14&&l[index(31,16,16)]==15&&loaded.get_meta(31,16,16)==9,"restored local field and metadata");
     loaded.set(31,16,16,Block_Types::Air);check(!loaded.initial_sky_cache(),"removing emitter invalidates same-record cache");
     {Chunk_IO io(4);check(io.enqueue_write(region,key,loaded)&&io.drain(),"save emitter removal");}
     check(region->read(key,loaded)&&!loaded.initial_sky_cache(),"old local light not restored after removal");
     blocks.set(31,16,16,Block_Types::Air);blocks.set(0,16,16,static_cast<Block_Types>(3));
     {Chunk_IO io(4);check(io.enqueue_live_write(region,key,blocks,computed(blocks))&&io.drain(),"move emitter and save the already computed field");}
     check(region->read(key,loaded)&&loaded.initial_sky_cache()&&split(*loaded.initial_sky_cache(),p)&&restore_local(p,loaded.palette(),t,e,l)&&l[index(0,16,16)]==15&&l[index(31,16,16)]==0,"new local cache reflects move");}
    Region_File::forget_under(root);fs::remove_all(root);std::cout<<"RESULT "<<n-fail<<'/'<<n<<" passed\n";return fail!=0;
}
