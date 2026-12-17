#include "world/storage/Chunk_IO.h"
#include <atomic>
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
#include <cerrno>
static std::atomic<bool> hold_sync{false},entered_sync{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(hold_sync.load()){entered_sync=true;while(hold_sync.load())std::this_thread::yield();}return __real_fsync(fd);}
#endif
#include <chrono>
#include <filesystem>
#include <iostream>
#include <queue>
#include <random>
namespace R=Resolved_Block_Light_Cache;
namespace fs=std::filesystem;
using Key=Region_File::Key;
using Result=Region_File::Resolved_Light_Result;
int main(){
    unsigned n=0,fail=0;auto check=[&](bool ok,const char* name){++n;fail+=!ok;if(!ok)std::cerr<<"FAIL "<<name<<'\n';};
    auto root=fs::temp_directory_path()/("oc-resolved-light-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);auto path=root/"Terra.region";
    const auto& registry=Block_Registry::get_instance();
    const std::span<const bool> t(registry.sky_transparent_table(),registry.id_capacity());
    const std::span<const uint8_t> e(registry.light_emission_table(),registry.id_capacity());
    Key center{-8,3,-5};std::array<R::D::Position,R::D::count> coords;
    check(R::D::neighbours({center.x,center.y,center.z},coords),"negative coordinate halo");
    Chunk_Block_Grid air,stone,dirt;air.fill(Block_Types::Air);stone.fill(Block_Types::Stone);dirt.fill(Block_Types::Dirt);
    R::Digest a,b;check(R::fingerprint(stone,t,e,a)&&R::fingerprint(dirt,t,e,b)&&a==b,"uniform optical equivalence");
    check(a==R::opaque_zero_digest(),"canonical blocked digest equals fully opaque non-emitting grid");
    check(R::fingerprint(air,t,e,b)&&b!=R::opaque_zero_digest(),"transparent grid cannot be classified as blocked");
    auto mixed=stone;mixed.set(1,2,3,Block_Types::Dirt);check(R::fingerprint(mixed,t,e,b)&&a==b,"mixed palette same optical constant");
    mixed.set(1,2,3,Block_Types::Air);check(R::fingerprint(mixed,t,e,b)&&a!=b,"transparency changes digest");
    auto source=air;source.set(31,16,16,Block_Types::Cobblestone);
    // Legacy local cache and new resolved field must coexist in one record.
    R::Levels zero{};
    auto local=R::C::encode_local({},air.palette(),t,e,zero);
    air.set_initial_sky_cache(local);
    R::Stamp codec_stamp;codec_stamp.center={center.x,center.y,center.z};
    auto encoded=R::encode(codec_stamp,air,t,e,zero);
    R::Levels decoded;decoded.fill(99);
    check(encoded&&R::restore(*encoded,codec_stamp,decoded)&&decoded==zero,"resolved codec roundtrip");
    decoded.fill(99);const auto before=decoded;
    check(!R::restore(std::span<const uint8_t>(*encoded).first(R::stamp_size-1),codec_stamp,decoded)&&decoded==before,"truncated codec does not mutate output");
    auto wrong_stamp=codec_stamp;wrong_stamp.optics[1][0]=1;
    check(!R::restore(*encoded,wrong_stamp,decoded)&&decoded==before,"stale optical stamp does not mutate output");
    Key left{center.x-1,center.y,center.z};
    auto corner=air;corner.set(31,31,31,Block_Types::Cobblestone);
    Key diagonal{center.x-1,center.y-1,center.z-1};
    R::Levels out;out.fill(99);const auto untouched=out;
    auto idx=[](int x,int y,int z){return (y*32+z)*32+x;};
    {
        auto region=Region_File::get(path);
        check(region->resolve_saved_block_light(center,out,true)==Result::Unavailable&&out==untouched,"unopened conservative miss");
        check(region->write(center,air),"center saved");
        Region_File::Resolved_Light_Read_Stats missing_stats;R::Stamp missing_proof;missing_proof.center={-19,-19,-19};const auto proof_before=missing_proof;
        check(region->resolve_saved_block_light(center,out,true,&missing_stats,&missing_proof)==Result::Unavailable&&out==untouched&&missing_proof==proof_before&&missing_stats.payload_reads==0,"missing halo conservative miss before payload IO");
        std::vector<Key> keys;for(auto p:coords)keys.push_back({p[0],p[1],p[2]});
        check(region->write_batch(keys,std::vector<const Chunk_Block_Grid*>(keys.size(),&air)),"committed halo");
        check(region->write(left,source)&&region->write(diagonal,corner),"external emitters");
        check(region->resolve_saved_block_light(center,out)==Result::Unavailable&&out==untouched,"read-only miss never builds");
        R::Stamp built_proof;
        {Chunk_IO io(4);check(io.read_resolved_block_light(region,center,out,&built_proof,true)==Result::Built,"disk worker builds durable final field");}
        check(built_proof.center==R::D::Position{center.x,center.y,center.z}&&built_proof.optics[0]!=R::Digest{},"successful build returns optical proof");
        bool exact=true;
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            int ref=std::max({0,15-(x+1+std::abs(y-16)+std::abs(z-16)),15-(x+y+z+3)});
            exact&=out[idx(x,y,z)]==ref;
        }
        check(exact,"full target field equals analytical Manhattan distances");
        const auto expected=out;out.fill(0);
        Region_File::Resolved_Light_Read_Stats stats;
        check(region->resolve_saved_block_light(center,out,true,&stats)==Result::Hit&&out==expected,"second request is hit not build");
        check(stats.payload_reads==1&&stats.index_hits==26,"warm index hit reads only center payload");
        {Chunk_IO io(4);
         R::Stamp io_proof;
         check(io.read_resolved_block_light(region,center,out,&io_proof)==Result::Hit&&out==expected&&io_proof==built_proof,"IO validated durable hit with matching proof");
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
         hold_sync=true;entered_sync=false;
         auto metadata=source;metadata.set_meta(31,16,16,8);
         bool queued=io.enqueue_write(region,left,metadata);
         auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
         while(!entered_sync.load()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
         check(queued&&entered_sync.load()&&io.read_resolved_block_light(region,center,out,&io_proof,true)==Result::Unavailable&&out==expected&&io_proof==built_proof,"pending halo write rejects before disk lock without changing proof");
         hold_sync=false;
         check(io.drain()&&io.read_resolved_block_light(region,center,out)==Result::Hit,"IO validates after durable equivalent edit");
#endif
        }
        source.set_meta(31,16,16,7);check(region->write(left,source)&&region->resolve_saved_block_light(center,out)==Result::Hit,"neighbour metadata does not invalidate");
        air.set_meta(3,3,3,6);check(region->write(center,air)&&region->resolve_saved_block_light(center,out)==Result::Hit,"center metadata preserves optional cache");
        check(region->write({100,1,100},stone)&&region->resolve_saved_block_light(center,out)==Result::Hit,"distant edit does not invalidate");
    }
    Region_File::forget_under(root);
    {
        auto region=Region_File::get(path);Region_File::Resolved_Light_Read_Stats stats;
        check(region->prepare_index()&&region->resolve_saved_block_light(center,out,false,&stats)==Result::Hit,"reopen keeps resolved field");
        check(stats.payload_reads==1&&stats.index_hits==26,"cold reopen uses persisted index optics without halo payload reads");
        const auto stable=out;
        std::vector<double> times;for(int i=0;i<51;++i){auto start=std::chrono::steady_clock::now();if(region->resolve_saved_block_light(center,out)!=Result::Hit)return 2;times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());}
        std::sort(times.begin(),times.end());std::cout<<"BENCH indexed_hit_median_us="<<times[times.size()/2]<<" payload_reads="<<stats.payload_reads<<" index_hits="<<stats.index_hits<<'\n';
        check(out==stable,"repeated indexed hits retain exact light");
        Chunk_Block_Grid loaded;check(region->read(center,loaded)&&loaded.get_meta(3,3,3)==6,"normal loader sees authored blocks/meta");
        check(loaded.initial_sky_cache()&&*loaded.initial_sky_cache()==*local,"old local cache survives format 7 round trip");
        // Real IO batch, including missing and ordinary entries. The final
        // snapshot is a separate transient output, not resident grid state.
        Region_File::Resolved_Light_Input input;
        {
            Chunk_IO io(4);std::vector<uint32_t> stages;std::vector<R::Snapshot> snapshots;
            io.read_batch(region,{left,{12345,3,12345},center},stages,&snapshots);
            check(stages.size()==3&&stages[0]!=Chunk_IO::kNone&&stages[1]==Chunk_IO::kNone&&stages[2]!=Chunk_IO::kNone&&
                  snapshots.size()==3&&!snapshots[0]&&!snapshots[1]&&bool(snapshots[2]),"batch snapshots align with input order and misses");
            if(stages[2]==Chunk_IO::kNone||!snapshots[2])return 2;
            input.snapshot=snapshots[2];
            check(R::fingerprint(io.stage(stages[2]),t,e,input.optical),"fingerprint actual loaded blocks");
            for(auto stage:stages)if(stage!=Chunk_IO::kNone)io.release_stage(stage);
            R::Stamp proof;
            check(io.read_resolved_block_light(region,center,out,&proof,false,&input)==Result::Hit&&out==stable,"IO reuses batch snapshot");
            check(region->resolve_saved_block_light(center,out,false,&stats,&proof,&input)==Result::Hit&&out==stable&&stats.payload_reads==0&&stats.index_hits==27,"prepared hit zero extra payload reads");
            auto wrong=input;wrong.optical[0]^=1;
            check(region->resolve_saved_block_light(center,out,true,&stats,&proof,&wrong)==Result::Unavailable&&out==stable&&stats.payload_reads==0,"changed center proof rejected before reads even with build allowed");
            Region_File::Resolved_Light_Input empty{{},input.optical};
            check(region->resolve_saved_block_light(center,out,false,&stats,&proof,&empty)==Result::Unavailable&&stats.payload_reads==0,"no snapshot and no build does no disk work");
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
            hold_sync=true;entered_sync=false;
            auto pending=air;pending.set_meta(4,4,4,9);
            bool queued=io.enqueue_write(region,center,pending);
            auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
            while(!entered_sync.load()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
            if(queued&&entered_sync.load()){
                io.read_batch(region,{center},stages,&snapshots);
                check(stages[0]!=Chunk_IO::kNone&&!snapshots[0]&&io.stage(stages[0]).get_meta(4,4,4)==9,"pending batch returns current blocks without durable snapshot");
                if(stages[0]!=Chunk_IO::kNone)io.release_stage(stages[0]);
                check(io.read_resolved_block_light(region,center,out,&proof,false,&input)==Result::Unavailable,"pending center rejects prepared snapshot without waiting on region");
            }else check(false,"pending test reached fsync");
            hold_sync=false;check(io.drain(),"pending equivalent write commits");
            check(io.read_resolved_block_light(region,center,out,&proof,false,&input)==Result::Hit&&out==stable,"old prepared snapshot reusable after equivalent durable write");
#endif
            auto modified=source;modified.set(31,16,16,Block_Types::Stone);
            check(region->write(left,modified)&&region->resolve_saved_block_light(center,out,false,&stats,&proof,&input)==Result::Unavailable&&out==stable&&stats.payload_reads==0,"stale neighbor rejects prepared snapshot without payload read");
            check(region->write(left,source)&&region->resolve_saved_block_light(center,out,false,&stats,&proof,&input)==Result::Hit&&out==stable,"restored optics permits prepared hit");
            // Compare only the validation/decoding phase after the initial batch read.
            std::vector<double> warm;for(int i=0;i<51;++i){auto start=std::chrono::steady_clock::now();if(region->resolve_saved_block_light(center,out,false,nullptr,nullptr,&input)!=Result::Hit)return 2;warm.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());}
            std::sort(warm.begin(),warm.end());std::cout<<"BENCH prepared_hit_median_us="<<warm[warm.size()/2]<<" payload_reads=0 index_hits=27\n";
        }
        // Both center and halo optical edits must invalidate; equivalent substitutions must not.
        auto obstacle=air;obstacle.set(0,16,16,Block_Types::Stone);
        check(region->write(center,obstacle)&&region->resolve_saved_block_light(center,out)==Result::Unavailable,"center opacity invalidates");
        check(region->resolve_saved_block_light(center,out,true)==Result::Built&&out[idx(0,16,16)]==0,"opaque obstacle rebuilt");
        obstacle.set(0,16,16,Block_Types::Dirt);
        check(region->write(center,obstacle)&&region->resolve_saved_block_light(center,out)==Result::Hit,"center stone to dirt preserves field");
        check(region->write(diagonal,air)&&region->resolve_saved_block_light(center,out)==Result::Unavailable,"diagonal source removed invalidates");
        check(region->resolve_saved_block_light(center,out,true)==Result::Built&&out[idx(0,0,0)]==0,"diagonal removal rebuilt");
        source.set(31,16,16,Block_Types::Stone);
        check(region->write(left,source)&&region->resolve_saved_block_light(center,out)==Result::Unavailable,"external emission changes invalidate");
        check(region->resolve_saved_block_light(center,out,true)==Result::Built&&std::ranges::all_of(out,[](uint8_t v){return v==0;}),"no sources zero final field");
        source.set(31,16,16,Block_Types::Dirt);
        check(region->write(left,source)&&region->resolve_saved_block_light(center,out)==Result::Hit,"external equivalent optical edit retains field");
        check(region->write_recovery_batch({center},{&obstacle})&&region->recovery_snapshot_cached(center),"GPU recovery record prepared");
        {Chunk_IO io(4);auto unchanged=out;
         check(io.read_resolved_block_light(region,center,out,nullptr,true)==Result::Unavailable&&out==unchanged&&region->recovery_snapshot_cached(center),"optional cache warming preserves GPU recovery provenance");}
        region->invalidate_recovery_snapshot(center);
        check(region->resolve_saved_block_light(center,out,true)==Result::Unavailable,"revoked admission still retains durable recovery record until authored save");
    }
    // Test the cropped solver against independent scalar BFS over full 96^3.
    std::mt19937 rng(813);constexpr int N=96;auto at=[](int x,int y,int z){return (y*N+z)*N+x;};
    std::array<Chunk_Block_Grid,R::count> grids;
    for(int scenario=0;scenario<5;++scenario){
        for(auto& g:grids){g.fill(Block_Types::Air);for(int j=0;j<180;++j)g.set(rng()%32,rng()%32,rng()%32,Block_Types::Stone);for(int j=0;j<4;++j)g.set(rng()%32,rng()%32,rng()%32,Block_Types::Cobblestone);}
        std::vector<uint8_t> optics(N*N*N),ref(N*N*N);std::queue<int> q;
        auto place=[&](const Chunk_Block_Grid& g,int ox,int oy,int oz){for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){int i=at(ox+x,oy+y,oz+z);auto id=static_cast<Block_ID>(g.get(x,y,z));optics[i]=t[id];ref[i]=e[id];if(ref[i])q.push(i);}};
        place(grids[0],32,32,32);size_t k=1;for(int y=0;y<3;++y)for(int z=0;z<3;++z)for(int x=0;x<3;++x)if(x!=1||y!=1||z!=1)place(grids[k++],x*32,y*32,z*32);
        while(!q.empty()){int i=q.front();q.pop();int x=i%N,y=i/(N*N),z=(i/N)%N;if(ref[i]<=1)continue;const auto visit=[&](int j){if(optics[j]&&ref[j]<ref[i]-1){ref[j]=ref[i]-1;q.push(j);}};if(x)visit(i-1);if(x+1<N)visit(i+1);if(z)visit(i-N);if(z+1<N)visit(i+N);if(y)visit(i-N*N);if(y+1<N)visit(i+N*N);}
        R::solve(grids,t,e,out);bool same=true;for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)same&=out[idx(x,y,z)]==ref[at(x+32,y+32,z+32)];check(same,"cropped DOD solver vs full scalar BFS");
    }
    Region_File::forget_under(root);fs::remove_all(root);std::cout<<"RESULT "<<n-fail<<'/'<<n<<" passed\n";return fail!=0;
}
