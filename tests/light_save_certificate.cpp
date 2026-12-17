#include "world/storage/Chunk_IO.h"
#include "world/lighting/Light_Saved_Roofs.h"
#include <chrono>
#include <filesystem>
#include <iostream>
namespace C=Light_Save_Certificate;
namespace R=Resolved_Block_Light_Cache;
namespace S=Resolved_Sky_Light_Cache;
namespace fs=std::filesystem;
using Key=Region_File::Key;
using Result=Region_File::Resolved_Light_Result;
int main(){
    unsigned n=0,fail=0;auto check=[&](bool ok,const char* s){++n;fail+=!ok;if(!ok)std::cerr<<"FAIL "<<s<<'\n';};
    const auto& reg=Block_Registry::get_instance();
    const std::span<const bool> t(reg.sky_transparent_table(),reg.id_capacity());
    const std::span<const uint8_t> e(reg.light_emission_table(),reg.id_capacity());
    const C::Position center{-3,3,5};
    auto halo=std::make_shared<C::Halo>();halo->center=center;
    std::array<C::Position,R::D::count> neighbours;R::D::neighbours(center,neighbours);
    for(auto& layer:halo->layers){layer.blocks.fill(Block_Types::Air);layer.light.fill(0);layer.light.fill_sky(15);}
    auto& target=halo->layers[0];
    // Light from an opaque emitter one voxel inside a neighbour.
    const int srcx=-1,srcy=16,srcz=16;
    for(size_t i=0;i<halo->layers.size();++i){
        const auto p=i?neighbours[i-1]:center;auto& layer=halo->layers[i];
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            const int wx=(p[0]-center[0])*32+x,wy=(p[1]-center[1])*32+y,wz=(p[2]-center[2])*32+z;
            const int d=std::abs(wx-srcx)+std::abs(wy-srcy)+std::abs(wz-srcz);
            if(d==0){layer.blocks.set(x,y,z,static_cast<Block_Types>(3));layer.light.set_sky(x,y,z,0);}
            if(d<15)layer.light.set_block(x,y,z,uint8_t(15-d));
            // Shadow directly below the opaque emitter: side sky 14.
            if(wx==srcx&&wz==srcz&&wy<srcy)layer.light.set_sky(x,y,z,14);
        }
    }
    R::Digest air_digest;R::fingerprint(target.blocks,t,e,air_digest);
    halo->sky_complete=true;
    halo->upper_roofs.resize(S::dependency_count(center)-R::count);
    for(auto& roof:halo->upper_roofs){roof.tops.fill(-1);roof.optics=air_digest;}
    auto cert=C::certify(*halo,t,e);
    check(bool(cert.block)&&bool(cert.sky),"complete live block and sky certified without waves");
    R::Stamp bs;S::Stamp ss;std::span<const uint8_t> payload;
    R::Levels b{},s{};
    check(cert.block&&R::split(*cert.block,bs,payload)&&R::restore(*cert.block,bs,b)&&b[(16*32+16)*32]==14,"external contribution preserved");
    check(cert.sky&&S::split(*cert.sky,ss,payload)&&S::restore(*cert.sky,ss,s)&&s[0]==15,"final sky preserved");
    target.light.set_block(0,16,16,0);
    auto broken=C::certify(*halo,t,e);check(!broken.block&&bool(broken.sky),"incomplete live block rejected independently of sky");
    target.light.set_block(0,16,16,14);target.light.set_sky(0,0,0,0);
    broken=C::certify(*halo,t,e);check(bool(broken.block)&&!broken.sky,"incomplete live sky rejected independently of block");
    target.light.set_sky(0,0,0,15);
    // Compare certified field to independently computed durable solver.
    std::array<Chunk_Block_Grid,R::count> blocks;
    for(size_t i=0;i<R::count;++i)blocks[i]=halo->layers[i].blocks;
    R::Levels expected;R::solve(blocks,t,e,expected);check(b==expected,"block certificate equals existing solver");
    S::Solver sky_solver;sky_solver.reset(center);
    for(size_t i=0;i<S::dependency_count(center);++i){
        const auto p=S::key_at(center,i);auto it=std::find(neighbours.begin(),neighbours.end(),p);
        const auto& grid=p==center?blocks[0]:it!=neighbours.end()?blocks[size_t(it-neighbours.begin())+1]:blocks[0];
        if(!sky_solver.add(p,grid,t))return 2;
    }
    check(sky_solver.finish(expected)&&s==expected,"sky certificate equals existing solver");
    // Outer shell is outside the maximum nonzero path length; it cannot
    // counterfeit the target. A changed interior neighbour must reject.
    target.light.set_block(1,16,16,15);check(!C::certify(*halo,t,e).block,"impossible interior field rejected");target.light.set_block(1,16,16,13);
    auto root=fs::temp_directory_path()/("opticraft-live-cert-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root);
    auto path=root/"Terra.region";const Key key{center[0],center[1],center[2]};
    {
        auto region=Region_File::get(path);std::vector<Key> keys;std::vector<const Chunk_Block_Grid*> grids;
        for(size_t i=0;i<S::dependency_count(center);++i){auto p=S::key_at(center,i);auto it=std::find(neighbours.begin(),neighbours.end(),p);if(p==center)continue;
            keys.push_back({p[0],p[1],p[2]});grids.push_back(it==neighbours.end()?&blocks[0]:&blocks[size_t(it-neighbours.begin())+1]);}
        check(region->write_batch(keys,grids),"complete durable neighbourhood");
        Chunk_IO io(4);auto snap=std::make_shared<C::Snapshot>();snap->target=target.light;snap->halo=halo;
        check(io.enqueue_live_write(region,key,target.blocks,snap)&&io.drain(),"owner snapshot saved by async writer");
        check(region->resolve_saved_block_light(key,expected)==Result::Hit&&expected==b,"final block cache hit without build");
        check(region->resolve_saved_sky_light(key,expected,true)==Result::Hit&&expected==s,"final sky cache hit without build");
        // A cache-only job may attach fields to a saved, unmodified chunk.
        // Preserve a newer metadata edit and reject stale dependency stamps.
        auto meta=target.blocks;meta.set_meta(0,0,0,7);
        check(region->write(key,meta),"metadata written before optional light checkpoint");
        auto receipt=std::make_shared<C::Receipt>();
        check(receipt->channels.load()==C::pending,"new receipt is pending");
        check(io.enqueue_light_checkpoint(region,snap,receipt)&&io.drain(),"bounded optional checkpoint completes");
        check(receipt->channels.load()==(C::block_saved|C::sky_saved),"durable receipt acknowledges both channels, even if identical");
        Chunk_Block_Grid metadata_read;
        check(region->read(key,metadata_read)&&metadata_read.get_meta(0,0,0)==7,"checkpoint cannot replace authored metadata");
        check(region->resolve_saved_block_light(key,expected)==Result::Hit&&expected==b,"checkpoint leaves correct block field");
        // Remove the cached field by replacing optics, then restore the original
        // record and attach the previously computed exact field without solving.
        auto changed=target.blocks;changed.set(0,0,0,Block_Types::Stone);
        check(region->write(key,changed)&&region->resolve_saved_block_light(key,expected)==Result::Unavailable,"changed target rejects old certificate");
        receipt=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,snap,receipt)&&io.drain()&&region->resolve_saved_block_light(key,expected)==Result::Unavailable,"stale optional checkpoint cannot attach");
        check(receipt->channels.load()==0,"stale certificate is not acknowledged");
        check(region->write(key,meta)&&region->resolve_saved_block_light(key,expected)==Result::Unavailable,"target restored without final cache");
#ifndef OPTICRAFT_TEST_RESOLVED_LIGHT_BUILD
        check(region->resolve_saved_block_light(key,expected,true)==Result::Unavailable,"production storage cannot build block light even if requested");
        check(region->resolve_saved_sky_light(key,expected,true,true)==Result::Unavailable,"production storage cannot build sky light even if requested");
#endif
        receipt=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,snap,receipt)&&io.drain()&&region->resolve_saved_block_light(key,expected)==Result::Hit&&expected==b,"cache-only path persists existing final block field");
        check(receipt->channels.load()==(C::block_saved|C::sky_saved),"new durable fields acknowledged");
        auto block_only=std::make_shared<C::Halo>(*halo);block_only->sky_complete=false;
        auto partial=std::make_shared<C::Snapshot>();partial->halo=block_only;
        receipt=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,partial,receipt)&&io.drain(),"partial certificate accepted independently");
        check(receipt->channels.load()==C::block_saved,"partial receipt acknowledges only block light");
        check(region->resolve_saved_sky_light(key,expected,true)==Result::Hit&&expected==s,"cache-only path persists existing final sky field");
        check(region->read(key,metadata_read)&&metadata_read.get_meta(0,0,0)==7,"cache-only path retains metadata");
        // Wrong or incomplete local contribution cannot be persisted as an exact local field.
        Chunk_Block_Grid local;local.fill(Block_Types::Air);local.set(16,16,16,static_cast<Block_Types>(3));
        const Key localkey{70,3,70};auto bad=std::make_shared<C::Snapshot>();bad->target.fill(0);
        check(io.enqueue_live_write(region,localkey,local,bad)&&io.drain(),"invalid snapshot never prevents block save");
        Chunk_Block_Grid loaded;check(region->read(localkey,loaded)&&!loaded.initial_sky_cache(),"no hidden local wave on invalid live save");
        std::array<Block_ID,C::Levels{}.size()> ids;local.unpack(ids.data());R::C::solve(ids,t,e,expected);
        auto good=std::make_shared<C::Snapshot>();good->target.assign_local_block_levels(expected);
        check(io.enqueue_live_write(region,localkey,local,good)&&io.drain()&&region->read(localkey,loaded)&&bool(loaded.initial_sky_cache()),"already calculated local field persisted");
        R::C::Parts parts;R::Levels local_result;
        check(loaded.initial_sky_cache()&&R::C::split(*loaded.initial_sky_cache(),parts)&&R::C::restore_local(parts,loaded.palette(),t,e,local_result)&&local_result==expected,"exact local cache restored");
    }
    Region_File::forget_under(root);
    {auto region=Region_File::get(path);check(region->prepare_index()&&region->resolve_saved_block_light(key,expected)==Result::Hit&&expected==b,"block certificate survives reopen");
     check(region->resolve_saved_sky_light(key,expected,true)==Result::Hit&&expected==s,"sky certificate survives reopen");
     Chunk_Block_Grid changed;changed.fill(Block_Types::Air);check(region->write({center[0]-1,center[1],center[2]},changed)&&region->resolve_saved_block_light(key,expected)==Result::Unavailable&&region->resolve_saved_sky_light(key,expected,true)==Result::Unavailable,"optical edit invalidates both certified fields");}
    // Real sparse OPCR: only the center exists. No neighbour may be
    // silently treated as air if it acquires a durable record later.
    const Key single{25,4,-31};
    auto sparse=std::make_shared<C::Halo>();
    sparse->center={single.x,single.y,single.z};
    sparse->absent=(1u<<R::count)-2;
    sparse->layers[0].blocks.fill(Block_Types::Air);sparse->layers[0].light.fill(0);sparse->layers[0].light.fill_sky(15);
    sparse->upper_roofs.resize(S::dependency_count(sparse->center)-R::count);
    for(auto& roof:sparse->upper_roofs)roof.optics=Resolved_Light_Proof::no_record;
    sparse->sky_complete=true;
    auto single_snapshot=std::make_shared<C::Snapshot>();single_snapshot->halo=sparse;
    {
        auto region=Region_File::get(path);Chunk_IO io(8);
        check(region->write(single,sparse->layers[0].blocks),"single durable target");
        auto ack=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,single_snapshot,ack)&&io.drain()&&ack->channels.load()==3,"both channels saved without 26 neighbours or upper roofs");
        std::array<C::Position,2> sample{sparse->center,C::Position{single.x,32,single.z}};
        std::array<R::Digest,2> values;
        check(io.try_light_optics(region,sample,values)&&values[0]==air_digest&&values[1]==Resolved_Light_Proof::no_record,"committed index distinguishes air from absent");
        check(!io.try_light_optics(region,sample,std::span(values).first(1)),"invalid output size rejected");
    }
    Region_File::forget_under(root);
    {
        auto region=Region_File::get(path);Chunk_IO io(8);
        check(region->prepare_index(),"sparse world reopened");
        std::vector<uint32_t> stages;std::vector<R::Snapshot> blk,sky;
        io.read_batch(region,{single},stages,&blk,&sky);
        check(stages[0]!=Chunk_IO::kNone&&blk[0]&&sky[0],"single batch returns both fields");
        if(stages[0]!=Chunk_IO::kNone)io.release_stage(stages[0]);
        Region_File::Resolved_Light_Input bi{blk[0],air_digest},si{sky[0],air_digest};
        Region_File::Resolved_Light_Read_Stats stats;
        check(region->resolve_saved_block_light(single,expected,false,&stats,nullptr,&bi)==Result::Hit&&expected[0]==0&&stats.payload_reads==0,"sparse block hit with no extra reads");
        check(region->resolve_saved_sky_light(single,expected,true,false,&stats,nullptr,&si)==Result::Hit&&expected[0]==15&&stats.payload_reads==0,"sparse sky hit with no extra reads");
        check(region->resolve_saved_sky_light(single,expected,true)==Result::Hit&&expected.back()==15,"standalone sparse restore");
        Chunk_Block_Grid roof;roof.fill(Block_Types::Stone);
        const Key high{single.x,22,single.z};
        check(region->write(high,roof)&&region->resolve_saved_sky_light(single,expected,true)==Result::Unavailable,"previously absent roof now blocks stale field");
        auto cold=Light_Saved_Roofs::read(*region,sparse->center,t,e);
        check(cold&&cold->layers.size()==1&&cold->layers.front().tops[0]==31,"standalone roof recovered before first light solve");
        check(region->resolve_saved_block_light(single,expected)==Result::Hit,"distant roof leaves block hit intact");
        auto ack=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,single_snapshot,ack)&&io.drain()&&ack->channels.load()==C::block_saved,"offscreen roof checked against actual field");
        auto shaded=std::make_shared<C::Halo>(*sparse);shaded->layers[0].light.fill(0);
        auto dark=std::make_shared<C::Snapshot>();dark->halo=shaded;
        ack=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,dark,ack)&&io.drain()&&ack->channels.load()==3,"offscreen upper roof recovered without resident copy");
        check(region->resolve_saved_sky_light(single,expected,true)==Result::Hit&&expected[3]==0,"unloaded roof certificate can be read");
        const Key near{single.x+1,single.y,single.z};
        check(region->write(near,roof)&&region->resolve_saved_block_light(single,expected)==Result::Unavailable,"new material invalidates explicit hole");
        ack=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,dark,ack)&&io.drain()&&ack->channels.load()==3,"writer can verify unloaded opaque neighbour");
        check(region->resolve_saved_block_light(single,expected)==Result::Hit,"external opaque witness persists");
        Chunk_Block_Grid torch;torch.fill(Block_Types::Air);torch.set(0,1,1,static_cast<Block_Types>(3));
        check(region->write(near,torch)&&region->resolve_saved_block_light(single,expected)==Result::Unavailable,"new external source invalidates dark field");
        ack=std::make_shared<C::Receipt>();
        check(io.enqueue_light_checkpoint(region,dark,ack)&&io.drain()&&!(ack->channels.load()&C::block_saved),"missing external light cannot certify a stale field");
        Chunk_Block_Grid mixed;mixed.fill(Block_Types::Air);mixed.set(5,7,6,Block_Types::Stone);
        check(region->write(high,mixed),"replace a solid roof with one opaque block");
        for(int pass=0;pass<2;++pass){
            cold=Light_Saved_Roofs::read(*region,sparse->center,t,e);
            check(cold&&cold->layers.size()==1&&cold->layers.front().tops[6*32+5]==7&&
                  cold->layers.front().tops[0]==-1,"mixed roof height from payload and worker cache");
        }

    }
    for(const int cy:{Config::world_min_chunk_y,Config::world_max_chunk_y-1,Config::world_max_chunk_y}){
        auto edge=std::make_shared<C::Halo>(*sparse);edge->center={single.x,cy,single.z};
        edge->upper_roofs.resize(size_t(std::max(0,Config::world_max_chunk_y-cy-1))*9);
        for(auto& roof:edge->upper_roofs)roof.optics=Resolved_Light_Proof::no_record;
        auto encoded=C::certify(*edge,t,e);
        check(encoded.block&&encoded.sky,"clipped halo at vertical world boundary");
        S::Stamp stamp;
        check(encoded.sky&&S::split(*encoded.sky,stamp,payload)&&S::restore(*encoded.sky,stamp,expected)&&expected[0]==15&&expected.back()==(cy==Config::world_max_chunk_y?0:15),"partial top has zero padding and valid sky");
    }
    Region_File::forget_under(root);fs::remove_all(root);std::cout<<"RESULT "<<n-fail<<'/'<<n<<" passed\n";return fail!=0;
}
