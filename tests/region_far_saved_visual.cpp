#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Orgasm_Far_Saved_Producer.h"
#include "world/storage/Chunk_IO.h"
#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include <filesystem>
#include <iostream>
#include <vector>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;
using namespace Chunk_Residency;
using Key=Region_File::Key;
static size_t total=0,failed=0;
static void check(bool v,const char* s){++total;failed+=!v;std::cout<<(v?"PASS ":"FAIL ")<<s<<'\n';}
static Chunk_Block_Grid generated(World_Generator& g,Key k){
    Chunk c(k.x,k.y,k.z,g);auto prep=g.prepare_chunk_column(k.x,k.z,{k.y});g.generate_prepared_chunk(prep,0,c);c.finish_generation(false,true);return c.get_blocks();
}
static bool tower_fixture(const fs::path& root,World_Generator& g){
    fs::create_directories(root);World_Settings st;st.name="ORGASM Saved Tower";st.dimension="overworld";st.seed=31337;
    st.generation_algorithm=9;st.game_mode="creative";st.has_player_position=true;st.player_x=16;st.player_y=130;st.player_z=16;st.day_time=.25f;
    if(!World_File(root/"world.json").save(st))return false;
    World_Checkpoint checkpoint;if(!checkpoint.open(root))return false;const auto work=checkpoint.working();
    World_File file(work/"world.json");auto region=file.open_region("Classic");if(!region)return false;
    constexpr int cx=0,cz=-7; // tower 200 blocks in front of camera
    int base=0;for(int z=8;z<20;++z)for(int x=10;x<22;++x)base=std::max(base,g.get_height(cx*32+x,cz*32+z)+1);
    const int top=std::min(base+70,190);
    size_t count=0;
    for(int cy=base/32;cy<=(top-1)/32;++cy){
        auto grid=generated(g,{cx,cy,cz});
        for(int y=0;y<32;++y)for(int z=8;z<20;++z)for(int x=10;x<22;++x){
            const int wy=cy*32+y;if(wy<base||wy>=top)continue;
            if(x==10||x==21||z==8||z==19||wy>=top-3||wy<base+2){
                grid.set(x,y,z,((wy-base)%12<2)?Block_Types::Dark_Prismarine:Block_Types::Quartz_Block);++count;
            }
        }
        if(!region->write({cx,cy,cz},grid))return false;
    }
    auto image=load_far_saved(region,g,0,4,0,2);
    if(!image||!image->boxes)return false;
    std::cout<<"FIXTURE base "<<base<<" top "<<top<<" voxels "<<count<<" sections "<<image->sections.size()<<" boxes "<<image->boxes<<"\n";
    if(!file.checkpoint([&]{return checkpoint.commit();}))return false;
    Region_File::forget_under(work);checkpoint.close();return true;
}
int main(int argc,char** argv){
    if(!Atlas_Registry::get_instance().load_all("assets/atlases",false))return 99;
    (void)Block_Registry::get_instance();
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);
    if(argc==3&&std::string(argv[1])=="--fixture")return tower_fixture(argv[2],g)?0:98;
    // Exact hollow volume with two materials, no air or unobserved fill.
    Chunk_Block_Grid grid;grid.fill(Block_Types::Air);
    for(int y=4;y<30;++y)for(int z=3;z<11;++z)for(int x=1;x<8;++x)
        if(x==1||x==7||z==3||z==10||y==29)grid.set(x,y,z,y<12?Block_Types::Stone:Block_Types::Quartz_Block);
    Visual_Record record{0,5,-7,0,0,0,0};std::vector<Far_Saved_Box> boxes;
    check(extract_saved_boxes(grid,record,[](int,int){return 0;},[](Block_ID id,int){return id!=0;},boxes,256),"hollow extraction accepted");
    std::array<Block_ID,32768> reproduced{},expected{};grid.unpack(expected.data());
    bool disjoint=true;
    for(auto& b:boxes)for(int y=b.y;y<b.Y;++y)for(int z=b.z;z<b.Z;++z)for(int x=b.x;x<b.X;++x){
        const auto i=(y*32+z)*32+x;disjoint&=reproduced[i]==0;reproduced[i]=b.material;
    }
    check(disjoint&&reproduced==expected,"greedy boxes exactly reproduce occupied voxels");
    std::vector<Far_Saved_Box> refused;
    check(!extract_saved_boxes(grid,record,[](int,int){return 0;},[](Block_ID id,int){return id!=0;},refused,1)&&refused.empty(),"whole section omitted under cap");
    const auto path=fs::temp_directory_path()/("opt_saved_silhouette_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".region");
    auto region=std::make_shared<Region_File>(path);
    Key a{0,5,-7},p{1,5,-7},near{0,5,-1};
    check(region->write(a,grid)&&region->write_procedural_batch({p},{&grid})&&region->write(near,grid),"authored, procedural, near fixtures");
    auto frame=load_far_saved(region,g,0,5,0,2);
    check(frame&&frame->sections.size()==1&&frame->sections[0].x==a.x&&frame->sections[0].z==a.z&&frame->boxes==boxes.size(),"only far saved full cubes emitted");
    if(frame){
        check(!frame->visibleRecords.load()&&region->try_visual_records(frame->records)==Visual_Validation::Match,"worker cannot mark visible; exact record matches");
        check(region->write({50,5,50},grid)&&region->try_visual_records(frame->records)==Visual_Validation::Match,"unrelated root commit preserves recorded proof");
        Chunk_IO io(16);
        uint64_t authorProof=0;check(io.try_visual_records(region,frame->records,&authorProof)==Visual_Validation::Match&&authorProof,"owner pending gate passes exact record and captures authored epoch");
        auto edited=grid;edited.set(1,4,3,Block_Types::Dirt);
        check(io.enqueue_write(region,a,edited),"pending authored revision queued");
        check(io.try_visual_records(region,frame->records,&authorProof)!=Visual_Validation::Match,"pending/staged edit withdraws even with prior authored epoch");
    }
    // Independent identities: an edit in one visible saved section must not
    // revoke a different landmark, including while the write is queued.
    Key b{0,6,-7};
    check(region->write(b,grid),"second independent saved landmark");
    auto paired=load_far_saved(region,g,0,5,0,2);
    check(paired&&paired->records.size()==2,"two immutable record identities");
    if(paired&&paired->records.size()==2){
        uint64_t A=0,B=0;
        for(size_t i=0;i<paired->records.size();++i){
            const auto& r=paired->records[i];
            if(r.x==a.x&&r.y==a.y&&r.z==a.z)A=uint64_t{1}<<i;
            if(r.x==b.x&&r.y==b.y&&r.z==b.z)B=uint64_t{1}<<i;
        }
        check(A&&B&&A!=B,"independent coordinates map to distinct bits");
        check(region->try_visual_records_mask(paired->records)==3,"both committed identities valid");
        std::vector<Visual_Record> limit(64,paired->records[0]);
        check(region->try_visual_records_mask(limit)==UINT64_MAX,"64-bit boundary");
        limit.push_back(paired->records[0]);
        check(!region->try_visual_records_mask(limit),"oversize repeatedly fails closed");
        std::vector<Visual_Record> mixed(8,paired->records[0]);
        mixed[1].sector^=1;mixed[2].bytes^=1;mixed[3].format^=1;
        mixed[4].checksum^=1;mixed[5].x=9999;mixed[6].y=9999;
        check(region->try_visual_records_mask(mixed)==0x81,"all physical identity fields and keys independently checked");
        check(region->try_visual_records_mask({})==0,"empty proof has no visible bit");
        Chunk_IO io(16);uint64_t epoch=0,queueMask=0;
        auto mask=io.try_visual_records_mask(region,paired->records,epoch,queueMask);
        check(mask==3&&epoch&&queueMask==3,"both queue identities valid");
        auto changed=grid;changed.set(1,4,3,Block_Types::Dirt);changed.set(2,4,3,Block_Types::Quartz_Block);
        check(io.enqueue_write(region,a,changed),"edit only A");
        bool safe=true,retained=false;
        for(int i=0;i<256;++i){
            mask=io.try_visual_records_mask(region,paired->records,epoch,queueMask);
            if(mask){safe&=!(*mask&A);retained|=bool(*mask&B);}
            std::this_thread::yield();
        }
        check(safe,"no old A proof after authored enqueue");
        check(io.drain(),"authored change drains");
        mask=io.try_visual_records_mask(region,paired->records,epoch,queueMask);
        check(mask==B&&region->try_visual_records_mask(paired->records)==B,"changed A withdrawn, unrelated B retained");
        check(retained||mask==B,"other landmark remains independently provable");
        check(mask&&!paired->has_record(*mask,a.x,a.y,a.z)&&paired->has_record(*mask,b.x,b.y,b.z),
            "positive geometry and negative cuts use same record proof");
        check(region->try_visual_records(paired->records)==Visual_Validation::Changed,"legacy all-or-none check remains conservative");
        auto replacement=load_far_saved(region,g,0,5,0,2);
        uint64_t newEpoch=0,newQueue=0;
        check(replacement&&io.try_visual_records_mask(region,replacement->records,newEpoch,newQueue)==3,
            "new immutable frame revalidates both landmarks");
    }
    region.reset();
    {Region_File reopened(path);Chunk_Block_Grid got;check(reopened.read(a,got)&&got.get(1,4,3)==Block_Types::Dirt,"new authored blocks durable on reopen");}
    fs::remove(path);std::cout<<"RESULT "<<total-failed<<"/"<<total<<"\n";return failed?1:0;
}
