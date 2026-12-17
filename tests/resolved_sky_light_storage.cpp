#include "world/storage/Chunk_IO.h"
#include "world/lighting/Light_Live_Sky_Proof.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <queue>
#include <random>
#include <atomic>
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
static std::atomic<bool> hold_sync{false},entered_sync{false};
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(hold_sync.load()){entered_sync=true;while(hold_sync.load())std::this_thread::yield();}return __real_fsync(fd);}
#endif
namespace S=Resolved_Sky_Light_Cache;
namespace R=Resolved_Block_Light_Cache;
using Key=Region_File::Key;using Result=Region_File::Resolved_Light_Result;
int main(){
    unsigned n=0,fail=0;auto check=[&](bool v,const char* label){++n;if(!v){++fail;std::cerr<<"FAIL "<<label<<'\n';}};
    const auto& reg=Block_Registry::get_instance();const std::span<const bool> t(reg.sky_transparent_table(),reg.id_capacity());
    Chunk_Block_Grid air,stone;air.fill(Block_Types::Air);stone.fill(Block_Types::Stone);
    const S::Position pos{-4,Config::world_max_chunk_y-2,-7};const auto count=S::dependency_count(pos);
    const Key center{pos[0],pos[1],pos[2]},roof{pos[0],Config::world_max_chunk_y,pos[2]};
    auto index=[](int x,int y,int z){return (y*32+z)*32+x;};
    auto solver=std::make_unique<S::Solver>();S::Levels out;out.fill(99);const auto untouched=out;
    solver->reset(pos);check(!solver->finish(out)&&out==untouched,"incomplete input rejected");
    check(!solver->add(pos,air,t),"wrong input order rejected");
    for(size_t i=0;i<count;++i)check(solver->add(S::key_at(pos,i),air,t),"complete air dependency");
    check(solver->finish(out)&&std::all_of(out.begin(),out.end(),[](auto v){return v==15;}),"all open sky");
    check(Light_Live_Sky_Proof::saturated(air,t,out),"real solver open sky admits column-only proof");
    // Independent scalar world flood, including high roofs and partial top chunk.
    std::mt19937 rng(4812);
    constexpr int X=S::sx,Z=S::sz,Y=S::sy;
    for(int scenario=0;scenario<4;++scenario){
        std::vector<uint8_t> open(X*Y*Z),expected(open.size());std::array<int,X*Z> tops;tops.fill(Config::world_min_y-1);
        solver->reset(pos);
        for(size_t i=0;i<count;++i){auto p=S::key_at(pos,i);Chunk_Block_Grid g=air;
            if(scenario==0&&p[1]==Config::world_max_chunk_y)g=stone;
            if(scenario>=1){for(int j=0;j<300;++j){int x=rng()%32,y=rng()%32,z=rng()%32;g.set(x,y,z,Block_Types::Stone);}
                if(p[1]==Config::world_max_chunk_y&&p[0]==pos[0]&&p[2]==pos[2])g.set(16,0,16,Block_Types::Stone);
            }
            check(solver->add(p,g,t),"oracle dependency accepted");
            int ox=S::r+(p[0]-pos[0])*32,oy=S::r+(p[1]-pos[1])*32,oz=S::r+(p[2]-pos[2])*32;
            for(int y=0;y<32&&p[1]*32+y<=Config::world_max_y;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
                const int xx=ox+x,yy=oy+y,zz=oz+z;if(xx<0||xx>=X||zz<0||zz>=Z)continue;
                bool pass=t[static_cast<Block_ID>(g.get(x,y,z))];if(!pass)tops[zz*X+xx]=std::max(tops[zz*X+xx],p[1]*32+y);
                if(yy>=0&&yy<Y)open[(yy*Z+zz)*X+xx]=pass;
            }
        }
        std::queue<int> q;for(int y=0;y<Y;++y)for(int z=0;z<Z;++z)for(int x=0;x<X;++x){int i=(y*Z+z)*X+x;
            if(open[i]&&pos[1]*32+y-S::r>tops[z*X+x]){expected[i]=15;q.push(i);}}
        while(!q.empty()){int i=q.front();q.pop();int x=i%X,z=i/X%Z,y=i/(X*Z);const int dx[]={1,-1,0,0,0,0},dy[]={0,0,1,-1,0,0},dz[]={0,0,0,0,1,-1};
            for(int d=0;d<6;++d){int a=x+dx[d],b=y+dy[d],c=z+dz[d];if(a<0||a>=X||b<0||b>=Y||c<0||c>=Z)continue;int j=(b*Z+c)*X+a;int v=(expected[i]==15&&dy[d]==-1)?15:expected[i]-1;
                if(open[j]&&v>expected[j]){expected[j]=v;q.push(j);}}}
        bool equal=solver->finish(out);for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)equal&=out[index(x,y,z)]==expected[((y+S::r)*Z+z+S::r)*X+x+S::r];
        check(equal,"full field equals independent scalar flood");
    }
    // Partial top chunk: voxels above world_max_y are not opaque roofs and are not illuminated.
    const S::Position top{pos[0],Config::world_max_chunk_y,pos[2]};auto invalid_roof=air;invalid_roof.set(16,1,16,Block_Types::Stone);
    solver->reset(top);for(size_t i=0;i<S::dependency_count(top);++i){auto p=S::key_at(top,i);solver->add(p,p==top?invalid_roof:air,t);}
    check(solver->finish(out)&&out[index(16,0,16)]==15&&out[index(16,1,16)]==0,"partial top world boundary");
    check(Light_Live_Sky_Proof::saturated(invalid_roof,t,out,{},Light_Live_Sky_Proof::world_cells(top)),"real solver partial world top admits saturation");
    auto root=std::filesystem::temp_directory_path()/("oc-sky12-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));std::filesystem::create_directories(root);auto path=root/"Terra.region";
    {
        auto region=Region_File::get(path);out.fill(99);check(region->write(center,air),"write center");
        Region_File::Resolved_Light_Read_Stats stats;check(region->resolve_saved_sky_light(center,out,true,true,&stats)==Result::Unavailable&&out==untouched&&stats.payload_reads==0,"missing dependencies reject before payload reads");
        std::vector<Key> keys;for(size_t i=0;i<count;++i){auto p=S::key_at(pos,i);keys.push_back({p[0],p[1],p[2]});}
        check(region->write_batch(keys,std::vector<const Chunk_Block_Grid*>(keys.size(),&air)),"save complete vertical dependencies");
        check(region->resolve_saved_sky_light(center,out,false,true)==Result::Unavailable&&out==untouched,"no sky dimension rejected");
        auto roof_block=air;roof_block.set(16,0,16,Block_Types::Stone);check(region->write(roof,roof_block),"save distant roof");
        S::Stamp proof;{Chunk_IO io(4);check(io.read_resolved_sky_light(region,center,out,true,&proof,true)==Result::Built,"build and commit resolved sky via IO");}
        check(out[index(16,16,16)]==14&&out[index(15,16,16)]==15&&proof.optics.size()==count,"distant roof shadows correct column");
        check(!Light_Live_Sky_Proof::saturated(air,t,out),"real solver shaded sky rejects column-only proof");
        const auto expected=out;check(region->resolve_saved_sky_light(center,out,true,false,&stats)==Result::Hit&&out==expected&&stats.payload_reads==1&&stats.index_hits==count-1,"one payload indexed hit");
        {Chunk_IO io(4);std::vector<uint32_t> stages;std::vector<S::Snapshot> sky;std::vector<Resolved_Block_Light_Cache::Snapshot> block;
            io.read_batch(region,{center},stages,&block,&sky);
            check(stages.size()==1&&stages[0]!=Chunk_IO::kNone&&sky.size()==1&&bool(sky[0]),"batch extracts final sky with blocks");
            Region_File::Resolved_Light_Input input{sky[0],proof.optics[size_t(Config::world_max_chunk_y-center.y)*9+4]};
            S::Levels warm;warm.fill(99);
            check(region->resolve_saved_sky_light(center,warm,true,false,&stats,nullptr,&input)==Result::Hit&&warm==expected&&stats.payload_reads==0&&stats.index_hits==count,"batch proof no extra payload reads");
            warm.fill(99);check(io.read_resolved_sky_light(region,center,warm,true,nullptr,false,&input)==Result::Hit&&warm==expected,"IO single read sky hit");
            input.optical[0]^=1;warm.fill(99);check(region->resolve_saved_sky_light(center,warm,true,false,&stats,nullptr,&input)==Result::Unavailable&&warm==untouched&&stats.payload_reads==0,"stale target proof rejected");
            if(stages[0]!=Chunk_IO::kNone)io.release_stage(stages[0]);
        }
        const auto encoded=S::encode(proof,expected);check(bool(encoded),"encode final sky");
        if(encoded){
            S::Levels decode;decode.fill(99);
            check(S::restore(*encoded,proof,decode)&&decode==expected,"codec roundtrip");
            decode.fill(99);auto wrong=proof;wrong.optics[0][0]^=1;
            check(!S::restore(*encoded,wrong,decode)&&decode==untouched,"stale stamp leaves output untouched");
            for(size_t len:{size_t(0),size_t(19),size_t(20)+count*16,encoded->size()-1})
                check(!S::restore(std::span<const uint8_t>(*encoded).first(len),proof,decode)&&decode==untouched,"truncated codec rejected");
        }
#ifdef OPTICRAFT_TEST_WRAP_FSYNC
        {Chunk_IO io(4);hold_sync=true;entered_sync=false;auto edit=roof_block;edit.set_meta(16,0,16,1);
            const bool queued=io.enqueue_write(region,roof,edit);
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
            while(!entered_sync.load()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
            auto probe=out;const auto before=proof;
            const bool rejected=queued&&entered_sync.load()&&io.read_resolved_sky_light(region,center,probe,true,&proof,true)==Result::Unavailable;
            hold_sync=false;
            check(rejected&&probe==expected&&proof==before,"pending far roof write rejected without waiting on fsync");
            check(io.drain()&&io.read_resolved_sky_light(region,center,probe,true)==Result::Hit&&probe==expected,"durable equivalent roof write preserves field");
        }
#endif
        auto changed=air;changed.set_meta(2,3,4,7);check(region->write(center,changed)&&region->resolve_saved_sky_light(center,out,true)==Result::Hit&&out==expected,"metadata save retains sky");
        check(region->resolve_saved_block_light(center,out,true)==Result::Built,"block cache coexists");
        check(region->resolve_saved_sky_light(center,out,true)==Result::Hit&&out==expected,"block cache build retains sky");
        check(region->resolve_saved_block_light(center,out)==Result::Hit,"format 8 retains block cache");
        roof_block.set_meta(16,0,16,2);check(region->write(roof,roof_block)&&region->resolve_saved_sky_light(center,out,true)==Result::Hit,"roof metadata preserves sky");
    }
    Region_File::forget_under(root);
    {
        auto region=Region_File::get(path);Region_File::Resolved_Light_Read_Stats stats;
        check(region->prepare_index()&&region->resolve_saved_sky_light(center,out,true,false,&stats)==Result::Hit&&out[index(16,16,16)]==14&&stats.payload_reads==1&&stats.index_hits==count-1,"reopen index-only dependencies");
        check(region->resolve_saved_block_light(center,out)==Result::Hit,"reopen block cache");
        std::vector<S::Snapshot> stale_sky;Chunk_Block_Grid target;std::vector<uint8_t> ok;
        region->read_batch({center},{&target},ok,nullptr,&stale_sky);
        S::Digest digest;const auto& reg=Block_Registry::get_instance();
        check(ok.size()==1&&ok[0]&&stale_sky[0]&&Resolved_Block_Light_Cache::fingerprint(target,{reg.sky_transparent_table(),reg.id_capacity()},{reg.light_emission_table(),reg.id_capacity()},digest),"read old sky proof before roof edit");
        Region_File::Resolved_Light_Input stale_input{stale_sky[0],digest};
        check(region->write(roof,air),"remove distant roof");out.fill(99);
        check(region->resolve_saved_sky_light(center,out,true,false,&stats,nullptr,&stale_input)==Result::Unavailable&&out==untouched&&stats.payload_reads==0,"warm batch proof rejects changed distant roof without reads");
        check(region->resolve_saved_sky_light(center,out,true)==Result::Unavailable&&out==untouched,"distant roof edit invalidates sky");
        check(region->resolve_saved_sky_light(center,out,true,true)==Result::Built&&std::all_of(out.begin(),out.end(),[](auto v){return v==15;}),"rebuild after roof removal");
        check(region->resolve_saved_block_light(center,out)==Result::Hit,"sky rebuild retains block cache");
    }
    Region_File::forget_under(root);std::filesystem::remove_all(root);
    std::cout<<"resolved sky checks "<<n-fail<<"/"<<n<<"; dependency count "<<count<<'\n';return fail?1:0;
}
