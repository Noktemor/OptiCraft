#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <iostream>
#include <thread>
#include <set>
using namespace Chunk_Residency;
using namespace std::chrono_literals;
int main(){
    auto sample=[](int x,int z){const uint32_t h=uint32_t(x)^uint32_t(z);return std::pair{59+int(h%31),uint16_t(h&2?3:5)};};
    auto base=build_far_horizon(-16,16,[](int,int){return 80;},[](int,int){return uint16_t(1);},63,7,{},sample);
    assert(base&&base->coveredColumns==250000&&!base->refined&&base->fineSamples.empty());
    size_t calls=0;
    const int fx=-12,fz=20;
    auto fine=refine_far_surface(base,fx,fz,[&](int x,int z){++calls;return sample(x,z);});
    assert(fine&&fine->refined&&fine->coarseSource==base&&fine->detailCenterX==fx&&fine->detailCenterZ==fz);
    assert(fine->coveredColumns==250000&&fine->cells.size()==base->cells.size()&&calls==fine->refinedSamples&&calls<=160000);
    size_t checked=0,retained=0,extended=0,ones=0;uint64_t area=0;
    for(size_t k=0;k<fine->cells.size();++k){
        const auto& c=fine->cells[k];const auto& old=base->cells[k];
        assert(c.x==old.x&&c.z==old.z&&c.w==old.w&&c.d==old.d);
        const int n=far_voxel_subdivisions(*fine,c),prior=far_voxel_subdivisions(*base,old);
        const int dist=far_horizon_distance(fx,fz,c.x,c.z,c.w,c.d);
        if(n>8)extended+=size_t(n)*n;
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto p=far_voxel_patch(*fine,c,i,j);area+=uint64_t(p.w)*p.d;
            if(p.w==1&&p.d==1)++ones;
            if(n==prior){const auto q=far_voxel_patch(*base,old,i,j);assert(p.x==q.x&&p.z==q.z&&p.top==q.top&&p.material==q.material&&p.water==q.water);++retained;continue;}
            auto [height,material]=sample(p.x+p.w/2,p.z+p.d/2);
            const int step=dist<16?1:dist<32?2:dist<64?4:dist<128?8:16;
            assert(p.water==(height<63)&&p.material==(p.water?7:material));
            assert(p.top==(p.water?63.875f:float(std::max(64,int(std::floor((height+1.f)/step+.5f))*step))));
            ++checked;
        }
    }
    assert(checked==calls&&extended==fine->fineSamples.size()&&ones&&retained&&area==uint64_t(500*32)*(500*32));
    assert(base->refinedSamples==0&&base->fineSamples.empty());
    Far_Voxel_Patch_Cache cache;cache.build(*fine);assert(!cache.patches.empty());
    std::array<Far_Voxel_Patch,1024> full{};for(int z=0;z<32;++z)for(int x=0;x<32;++x)full[z*32+x]={x,z,1,1,70.f,1,false};
    size_t merged=0;assert(far_voxel_greedy_tops(full,32,[&](auto p,int w,int d){merged+=p.w*p.d*w*d;})==1&&merged==1024);
    std::stop_source stop;stop.request_stop();assert(!refine_far_surface(base,fx,fz,sample,stop.get_token()));
    std::cout<<"refined "<<checked<<" retained "<<retained<<" fine buffer "<<extended<<" one-block patches "<<ones<<" footprint "<<area<<" PASS\n";
    const auto withWater=[&](int cx,int cz,int x,int z){
        const bool hydro=std::max(std::abs(int64_t(x)-int64_t(cx)*32),std::abs(int64_t(z)-int64_t(cz)*32))<512;
        return hydro&&((uint32_t(x)^uint32_t(z))&8u)?std::pair{93,uint16_t(7)}:sample(x,z);
    };
    const auto prior=refine_far_surface(base,fx,fz,[&](int x,int z){return withWater(fx,fz,x,z);});
    const int nx=fx+8,nz=fz-4;size_t freshCalls=0,directCalls=0;
    const auto reused=refine_far_surface(base,nx,nz,[&](int x,int z){++freshCalls;return withWater(nx,nz,x,z);},{},prior,true);
    const auto direct=refine_far_surface(base,nx,nz,[&](int x,int z){++directCalls;return withWater(nx,nz,x,z);});
    assert(reused&&direct&&reused->refinedSamples==directCalls&&freshCalls+reused->reusedSamples==directCalls);
    assert(!far_sample_reuse_enabled()||reused->reusedSamples>0);
    size_t equal=0;
    for(size_t k=0;k<reused->cells.size();++k){
        const auto& c=reused->cells[k];const auto& d=direct->cells[k];const int n=far_voxel_subdivisions(*reused,c);
        assert(n==far_voxel_subdivisions(*direct,d));
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto p=far_voxel_patch(*reused,c,i,j),q=far_voxel_patch(*direct,d,i,j);
            assert(p.x==q.x&&p.z==q.z&&p.top==q.top&&p.material==q.material&&p.water==q.water);++equal;
        }
    }
    const auto changedPolicy=refine_far_surface(base,nx,nz,sample,{},prior,false);
    assert(changedPolicy&&changedPolicy->reusedSamples==0);
    std::cout<<"recenter reuse "<<reused->reusedSamples<<" fresh "<<freshCalls<<" direct "<<directCalls<<" exact "<<equal<<" hydro boundary PASS\n";
    // A coarse patch can use a representative material without changing
    // one/two-block source samples or terrain/water heights.
    auto footprintSample=[](int,int,int span){return std::pair{75,uint16_t(span>=4?5:3)};};
    auto footprintBase=build_far_horizon(0,0,[](int,int){return 75;},[](int,int){return uint16_t(5);},63,7,{},footprintSample);
    auto footprintFine=refine_far_surface(footprintBase,0,0,footprintSample);
    assert(footprintFine);
    size_t exactFootprint=0;
    for(const auto& c:footprintFine->cells){
        const int n=far_voxel_subdivisions(*footprintFine,c);
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto p=far_voxel_patch(*footprintFine,c,i,j);
            assert(p.material==(std::max(p.w,p.d)>=4?5:3));assert(!p.water);
            ++exactFootprint;
        }
    }
    std::cout<<"footprint-aware source material "<<exactFootprint<<" patches PASS\n";
    auto tree=[](int x,int z,int step)->std::optional<Far_Horizon_Tree>{
        const uint32_t mix=uint32_t(x/step)*1664525u+uint32_t(z/step)*22695477u;
        if(mix%7u!=0)return {};
        return Far_Horizon_Tree{x+step/2,80,z+step/2,1,uint8_t(mix%8u)};
    };
    auto forest=build_far_horizon(-16,16,[](int,int){return 80;},[](int,int){return uint16_t(1);},63,7,{},sample,tree);
    assert(forest&&!forest->trees.empty());
    const int tx=8,tz=36; // move 24/20 columns, without a coarse reanchor
    size_t treeCalls=0;
    auto movedTrees=refine_far_surface(forest,tx,tz,sample,{}, {},true,160000,[&](int x,int z,int step){
        ++treeCalls;return tree(x,z,step);
    });
    assert(movedTrees&&movedTrees->extraTrees>0&&movedTrees->treeFreshQueries+movedTrees->woodlandFreshQueries==treeCalls&&movedTrees->treeFreshQueries<=4096&&movedTrees->woodlandFreshQueries<=6144);
    assert(movedTrees->trees.size()==forest->trees.size()+movedTrees->extraTrees+movedTrees->woodlandTrees&&movedTrees->extraTrees<=1536&&movedTrees->woodlandTrees<=1408);
    std::set<std::pair<int,int>> all;
    for(const auto& c:movedTrees->cells){
        assert(size_t(c.firstTree)+c.treeCount<=movedTrees->trees.size());
        for(size_t j=c.firstTree;j<size_t(c.firstTree)+c.treeCount;++j){
            const auto& t=movedTrees->trees[j];assert(t.x>=c.x*32&&t.x<(c.x+c.w)*32&&t.z>=c.z*32&&t.z<(c.z+c.d)*32);
            assert(all.emplace(t.x,t.z).second);
        }
    }
    for(const auto& t:forest->trees)assert(all.count({t.x,t.z}));
    size_t repeatCalls=0;
    const auto repeatTrees=refine_far_surface(forest,tx,tz,sample,{},movedTrees,true,160000,[&](int x,int z,int step){
        ++repeatCalls;return tree(x,z,step);
    });
    assert(repeatTrees&&repeatTrees->treeReusedCells>0&&repeatCalls<treeCalls);
    // A repeated request may spend previously freed query allowance on new
    // cells. Already-refined cells must keep their exact old extras.
    for(size_t k=0;k<movedTrees->cells.size();++k){
        const auto& a=movedTrees->cells[k],&b=repeatTrees->cells[k];
        if(!a.treeRefined)continue;
        assert(b.treeRefined&&a.treeCount==b.treeCount);
        for(size_t j=0;j<a.treeCount;++j){
            const auto& x=movedTrees->trees[a.firstTree+j],&y=repeatTrees->trees[b.firstTree+j];
            assert(x.x==y.x&&x.z==y.z&&x.y==y.y&&x.species==y.species&&x.variant==y.variant);
        }
    }
    const auto fastTrees=refine_far_surface(forest,tx,tz,sample,{}, {},true,96000,tree);
    assert(fastTrees&&fastTrees->treeFreshQueries<=1024&&fastTrees->extraTrees<=1536&&!fastTrees->woodlandFreshQueries);
    auto returnedTrees=refine_far_surface(forest,-16,16,sample,{},movedTrees,true,160000,tree);
    assert(returnedTrees&&returnedTrees->extraTrees==0&&returnedTrees->trees.size()==forest->trees.size()+returnedTrees->woodlandTrees);
    std::cout<<"recenter trees base "<<forest->trees.size()<<" extra "<<movedTrees->extraTrees<<" queries "<<treeCalls
             <<" repeat "<<repeatCalls<<" reused cells "<<repeatTrees->treeReusedCells<<" fast queries "<<fastTrees->treeFreshQueries<<" PASS\n";
    Far_Horizon_Lane lane;std::atomic<int> starts{0};std::atomic<bool> release{false};
    auto build=[](int x,int z,std::stop_token){auto f=std::make_shared<Far_Horizon_Frame>();f->centerX=x;f->centerZ=z;return f;};
    auto poll=[&](auto pred,int x,int z){for(int i=0;i<1000;++i){lane.update(x,z,build);if(pred())return;std::this_thread::sleep_for(1ms);}assert(false);};
    poll([&]{return bool(lane.snapshot());},0,0);auto coarse=lane.snapshot();
    auto refine=[&](auto source,auto previous,int x,int z,uint32_t budget,std::stop_token token){
        (void)previous;
        assert(source==coarse);++starts;
        while(!release.load()&&!token.stop_requested())std::this_thread::sleep_for(1ms);
        auto f=std::make_shared<Far_Horizon_Frame>(*source);f->refined=true;f->requestedSamples=budget;f->coarseSource=source;f->detailCenterX=x;f->detailCenterZ=z;return f;
    };
    lane.refine_once(5,0,refine);
    for(int i=0;i<100&&!starts.load();++i)std::this_thread::sleep_for(1ms);
    assert(starts==1&&lane.snapshot()==coarse);
    for(int i=0;i<10;++i){lane.update(5,0,build);assert(lane.snapshot()==coarse);}
    release=true;poll([&]{return lane.snapshot()->refined;},5,0);
    assert(lane.snapshot()->detailCenterX==4&&lane.snapshot()->coarseSource==coarse);
    lane.refine_once(6,0,refine);assert(starts==1);
    lane.refine_once(16,0,refine);poll([&]{return lane.snapshot()->detailCenterX==16;},16,0);assert(starts==2&&lane.snapshot()->coarseSource==coarse);
    Far_Fine_Demand_Controller controller;
    auto t=std::chrono::steady_clock::time_point{};
    auto demand=controller.observe(0.,0.,t,0);assert(demand.samples==160000);
    // 300 blocks/s in 5-block physics steps, with duplicate callbacks
    // between them. Stable fast demand must survive the repeated zeros.
    for(int i=1;i<=60;++i){
        t+=8ms;controller.observe(i*5.,0.,t,0);
        t+=8ms;demand=controller.observe(i*5.,0.,t,0);
        if(i>=32)assert(demand.samples==96000&&demand.recenter==16);
    }
    for(int i=0;i<40;++i){t+=16ms;demand=controller.observe(300.,0.,t,0);}
    assert(demand.samples==160000&&demand.recenter==8);
    t+=16ms;demand=controller.observe(900.,0.,t,0);assert(demand.samples==160000);
    std::cout<<"wall-time movement windows resist repeated zero callbacks and restore stationary quality PASS\n";
    assert(far_fine_demand(300.f*300.f).samples==96000&&far_fine_demand(300.f*300.f).recenter==16);
    assert(far_fine_demand(0.f).samples==160000&&far_fine_demand(0.f,3).samples==0);
    auto small=refine_far_surface(base,fx,fz,sample,{}, {},true,96000);
    assert(small&&small->requestedSamples==96000&&small->refinedSamples<=96000);
    lane.refine_once(20,0,refine,far_fine_demand(300.f*300.f));assert(starts==2);
    lane.refine_once(32,0,refine,far_fine_demand(300.f*300.f));
    // poll below must not request a new coarse center when inspecting this
    // high-speed fine upgrade; the coarse reanchor threshold is 32.
    poll([&]{return lane.snapshot()->requestedSamples==96000;},31,0);assert(starts==3);
    lane.refine_once(31,0,refine,far_fine_demand(0.f));
    poll([&]{return lane.snapshot()->requestedSamples==160000;},31,0);assert(starts==4);
    std::cout<<"high-speed hysteresis and 96k budget, stop restores 160k without moving PASS\n";
    poll([&]{return lane.snapshot()->centerX!=coarse->centerX;},40,0);assert(!lane.snapshot()->refined);
    std::cout<<"base-first, refinement recenter, immutable original and new overview PASS\n";
}
