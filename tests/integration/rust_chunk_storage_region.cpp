// Production-linked whole OPCR comparison; only a new disposable path may be
// written. Run the same executable in separate Rust-on/off processes.
#include "world/storage/Region_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>
namespace fs=std::filesystem;
using B=Block_Types;
using Clock=std::chrono::steady_clock;
constexpr size_t n=192,count=Chunk_Block_Grid::voxel_count;
static void check(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
static double ms(Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();}
static uint64_t mix(uint64_t x){x^=x>>30;x*=0xbf58476d1ce4e5b9ull;x^=x>>27;x*=0x94d049bb133111ebull;return x^(x>>31);}
static Region_File::Key key(size_t i){return {int(i%17)-8,int(i%5)-2,int(i/17)-6};}
static void make(Chunk_Block_Grid& grid,size_t i,bool updated){
    constexpr std::array<B,12> ids{B::Air,B::Stone,B::Dirt,B::Grass,B::Sand,B::Gravel,
        B::Oak_Log,B::Snow_Block,B::Iron_Ore,B::Carved_Pumpkin,B::Chipped_Anvil,B::Chorus_Plant};
    std::array<Block_ID,count> flat{};
    for(size_t k=0;k<count;++k){
        size_t j=0;
        switch(i%6){
            case 0:j=i%ids.size();break;
            case 1:j=(k/1024+i)%4;break;
            case 2:j=(k/31+i)%ids.size();break;
            case 3:j=mix(i*count+k)%ids.size();break;
            case 4:j=(k/257+i)%2?1:9;break;
            case 5:j=(k%31==0?k%ids.size():2);break;
        }
        if(updated&&k%127==0)j=(j+1)%ids.size();
        flat[k]=static_cast<Block_ID>(ids[j]);
    }
    grid.assign_flat(flat.data());
    if(i%4!=0){
        grid.set_meta_by_index(0,uint8_t(i%250+1));
        grid.set_meta_by_index(512,uint8_t(updated?19:11));
        grid.set_meta_by_index(count-1,uint8_t(i%253+1));
    }
    grid.compact();
}
int main(int argc,char** argv)try{
    check(argc==3,"usage: fixture write|read /tmp/new-or-existing.region");
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[2]);const std::string_view mode(argv[1]);
    check(mode=="write"||mode=="read","mode");
    if(mode=="write"){
        check(!fs::exists(path),"refuse existing file");
        std::vector<Chunk_Block_Grid> grids(n);
        std::vector<Region_File::Key> keys;std::vector<const Chunk_Block_Grid*> input;
        for(size_t i=0;i<n;++i){make(grids[i],i,false);keys.push_back(key(i));input.push_back(&grids[i]);}
        const auto a=Clock::now();
        {Region_File r(path);check(r.write_batch(keys,input),"initial batch");
         std::cout<<"write_ms "<<ms(a)<<" chunks "<<n<<"\n";
         std::vector<Region_File::Key> edits;std::vector<const Chunk_Block_Grid*> edited;
         for(size_t i=0;i<n;i+=7){make(grids[i],i,true);edits.push_back(key(i));edited.push_back(&grids[i]);}
         const auto b=Clock::now();check(r.write_batch(edits,edited),"COW edits");
         std::cout<<"edit_ms "<<ms(b)<<" chunks "<<edits.size()<<"\n";
        }
        std::cout<<"bytes "<<fs::file_size(path)<<"\n";
    }
    check(fs::is_regular_file(path),"region exists");
    std::vector<Region_File::Key> keys;std::vector<Chunk_Block_Grid> actual(n);
    std::vector<Chunk_Block_Grid*> output;for(size_t i=0;i<n;++i){keys.push_back(key(i));output.push_back(&actual[i]);}
    std::vector<uint8_t> ok;const auto read_start=Clock::now();
    {Region_File r(path);check(r.read_batch(keys,output,ok),"read batch");}
    std::cout<<"read_ms "<<ms(read_start)<<" chunks "<<n<<"\n";
    std::array<Block_ID,count> expected_ids{},actual_ids{};
    std::array<uint8_t,count> expected_meta{},actual_meta{};
    uint64_t hash=0x123456789abcdef0ull;
    for(size_t i=0;i<n;++i){
        check(i<ok.size()&&ok[i],"all records read");
        Chunk_Block_Grid exp;make(exp,i,i%7==0);
        exp.unpack(expected_ids.data());actual[i].unpack(actual_ids.data());
        exp.unpack_meta(expected_meta.data());actual[i].unpack_meta(actual_meta.data());
        check(expected_ids==actual_ids&&expected_meta==actual_meta,"complete field + metadata exact");
        for(size_t k=0;k<count;++k)hash=mix(hash^uint64_t(actual_ids[k])^(uint64_t(actual_meta[k])<<16));
    }
    std::cout<<"PASS "<<n<<" chunks, "<<n*count<<" IDs + metadata hash "<<std::hex<<hash<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
