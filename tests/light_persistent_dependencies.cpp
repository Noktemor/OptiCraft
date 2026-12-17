#include "world/storage/Chunk_IO.h"
#include "world/lighting/Light_Cache_Reuse.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <random>
#include <atomic>
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
#include <cerrno>
static std::atomic<bool> fail_sync{false};
static std::atomic<bool> hold_sync{false},entered_sync{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(hold_sync.load()){entered_sync=true;while(hold_sync.load())std::this_thread::yield();}if(fail_sync){errno=EIO;return -1;}return __real_fsync(fd);}
#endif
namespace fs=std::filesystem;
namespace D=Block_Light_Dependency;
namespace C=Local_Block_Light_Cache;
using Key=Region_File::Key;
int main(){
    unsigned n=0,fail=0;auto check=[&](bool ok,const char* name){++n;fail+=!ok;if(!ok)std::cerr<<"FAIL "<<name<<'\n';};
    auto root=fs::temp_directory_path()/("oc-light-deps-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    const auto& registry=Block_Registry::get_instance();
    std::span<const bool> t(registry.sky_transparent_table(),registry.id_capacity());
    std::span<const uint8_t> e(registry.light_emission_table(),registry.id_capacity());
    Chunk_Block_Grid old;old.fill(Block_Types::Air);old.set(16,16,16,Block_Types::Cobblestone);old.set(4,5,6,Block_Types::Stone);
    Chunk_Light_Grid sky;sky.fill_sky(15);
    Initial_Sky_Cache::Context ctx{{17,6,0,2,0,1,2,3},"test"};
    auto direct=Initial_Sky_Cache::encode(ctx,old.palette(),t,sky);
    std::array<Block_ID,C::count> flat;old.unpack(flat.data());C::Levels levels;C::solve(flat,t,e,levels);
    auto cached=C::encode_local(direct,old.palette(),t,e,levels);old.set_initial_sky_cache(cached);
    check(bool(cached)&&bool(direct),"fixture caches");
    auto changed=old;changed.set(4,5,6,Block_Types::Dirt);changed.set_meta(4,5,6,3);
    check(!changed.initial_sky_cache(),"block mutation drops unvalidated cache");
    check(Light_Cache_Reuse::difference(old,changed,t,e)==0,"opaque equivalent edit");
    auto reuse=Light_Cache_Reuse::reuse(old,changed,t,e);C::Parts parts;C::Levels restored;
    check(reuse.local&&C::split(*reuse.local,parts)&&C::restore_local(parts,changed.palette(),t,e,restored)&&restored==levels,"local reuse across new palette ID");
    Chunk_Light_Grid sky_restored;
    check(reuse.sky&&Initial_Sky_Cache::restore(*reuse.sky,ctx,changed.palette(),t,sky_restored)&&sky_restored.get_sky(0,0,0)==15,"sky context and palette rebound");
    auto exact=Light_Cache_Reuse::reuse(old,old,t,e);check(exact.local==cached,"identical snapshot reuses immutable bytes");
    auto emission=old;emission.set(16,16,16,Block_Types::Stone);
    auto no_emitter=Light_Cache_Reuse::reuse(old,emission,t,e);
    check(no_emitter.sky&&!no_emitter.local,"emission-only invalidation preserves direct sky");
    auto opened=old;opened.set(4,5,6,Block_Types::Air);
    auto invalid=Light_Cache_Reuse::reuse(old,opened,t,e);check(!invalid.sky&&!invalid.local,"transparency invalidates both");
    auto moved=old;moved.set(16,16,16,Block_Types::Air);moved.set(17,16,16,Block_Types::Cobblestone);
    check(Light_Cache_Reuse::difference(old,moved,t,e)!=0,"same palette different cells rejected");
    auto unknown=old;unknown.set(0,0,0,static_cast<Block_Types>(999));check(Light_Cache_Reuse::difference(old,unknown,t,e)==255,"unknown optical ID conservative miss");
    std::array<bool,6> modified{true,false,false,false,false,true};
    auto bad=Light_Cache_Reuse::reuse(old,old,modified,e);check(!bad.local&&!bad.sky,"optical rule change invalidates old cache");
    // Randomized exact comparison, including compressed palette words.
    std::mt19937 rng(741);
    for(int k=0;k<80;++k){
        Chunk_Block_Grid a,b;a.fill(Block_Types::Air);
        for(int j=0;j<100;++j)a.set(rng()%32,rng()%32,rng()%32,static_cast<Block_Types>(rng()%6));
        b=a;for(int j=0;j<k%8;++j)b.set(rng()%32,rng()%32,rng()%32,static_cast<Block_Types>(rng()%6));
        if(k%2)a.compress_readmostly();if(k%3)b.compress_readmostly();
        uint8_t ref=0;for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            auto i=static_cast<Block_ID>(a.get(x,y,z)),j=static_cast<Block_ID>(b.get(x,y,z));
            ref|=uint8_t((uint8_t(t[i]!=t[j])<<4)|(e[i]^e[j]));
        }
        auto got=Light_Cache_Reuse::difference(a,b,t,e);
        check(bool(ref&16)==bool(got&16)&&bool(ref&15)==bool(got&15),"exact optical delta vs scalar");
    }
    auto path=root/"Terra.region";Key center{-7,2,-9};std::array<D::Position,D::count> coords;D::Stamp stamp,other;
    check(D::neighbours({center.x,center.y,center.z},coords),"negative neighbourhood");
    check(!D::neighbours({INT32_MAX,0,0},coords),"coordinate overflow rejected");
    D::neighbours({center.x,center.y,center.z},coords);
    Chunk_Block_Grid stone;stone.fill(Block_Types::Stone);
    {auto region=Region_File::get(path);check(!region->capture_block_light_dependencies(center,stamp),"unopened region cannot certify");
     check(region->write(center,old),"write original cached record");
     Chunk_Block_Grid candidate;check(region->read_light_cache_candidate(center,candidate)&&bool(candidate.initial_sky_cache()),"only cached records are candidates");
     check(!region->capture_block_light_dependencies(center,stamp),"missing neighbours cannot certify");
     {Chunk_IO io(4);check(io.enqueue_write(region,center,changed)&&io.drain(),"authored equivalent edit saved through IO");}
     Chunk_Block_Grid loaded;check(region->read(center,loaded)&&loaded.initial_sky_cache()&&C::split(*loaded.initial_sky_cache(),parts)&&!parts.sky.empty()&&C::restore_local(parts,loaded.palette(),t,e,restored)&&restored==levels,"IO retained both cached fields and local levels");
     check(loaded.get(4,5,6)==Block_Types::Dirt&&loaded.get_meta(4,5,6)==3,"authored content not replaced by previous snapshot");
     std::vector<Key> keys;for(auto p:coords)keys.push_back({p[0],p[1],p[2]});
     check(region->write_batch(keys,std::vector<const Chunk_Block_Grid*>(keys.size(),&stone)),"all dependency records committed");
     check(region->capture_block_light_dependencies(center,stamp),"capture committed dependency stamp");
     {Chunk_IO io(4);check(io.capture_block_light_dependencies(region,center,other)&&other==stamp,"IO proof without pending writes");
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
      hold_sync=true;entered_sync=false;
      const bool enqueued=io.enqueue_write(region,center,stone);
      const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
      while(!entered_sync.load()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
      const bool entered=entered_sync.load();
      // If fsync is pinned, the pending check must return before trying disk lock.
      check(enqueued&&entered&&!io.capture_block_light_dependencies(region,center,other),"pending center write rejects proof before disk lock");
      hold_sync=false;check(io.drain()&&io.capture_block_light_dependencies(region,center,other)&&other==stamp,"IO proof restored after commit");
#endif
     }
     auto bytes=D::encode(stamp);check(bytes.size()==D::wire_size&&D::decode(bytes,other)&&other==stamp,"stamp codec roundtrip");
     for(size_t i=0;i<bytes.size();++i)check(!D::decode(std::span<const uint8_t>(bytes).first(i),other)&&other==stamp,"truncated stamp leaves output unchanged");
     bytes[0]^=1;check(!D::decode(bytes,other),"unknown stamp version/magic rejected");
     check(region->write({100,2,100},stone)&&region->capture_block_light_dependencies(center,other)&&other==stamp,"unrelated commit does not invalidate");
     check(region->write(center,stone)&&region->capture_block_light_dependencies(center,other)&&other==stamp,"center record excluded from dependency stamp");
     check(!region->read_light_cache_candidate(center,candidate),"non-cache records skip optional payload read");
    }
    Region_File::forget_under(root);
    {auto region=Region_File::get(path);check(region->prepare_index()&&region->capture_block_light_dependencies(center,other)&&other==stamp,"stamp survives close and reopen");
     auto diagonal=coords.back();Key key{diagonal[0],diagonal[1],diagonal[2]};
     check(region->write(key,old)&&region->capture_block_light_dependencies(center,other)&&other!=stamp,"diagonal edit invalidates persisted stamp");
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
     fail_sync=true;const bool wrote=region->write(key,stone);fail_sync=false;
     check(!wrote&&!region->capture_block_light_dependencies(center,other),"failed commit cannot certify stamp");
     check(region->flush()&&region->capture_block_light_dependencies(center,other),"successful commit re-enables stamps");
#endif
    }
    Region_File::forget_under(root);fs::remove_all(root);std::cout<<"RESULT "<<n-fail<<'/'<<n<<" passed\n";return fail!=0;
}
