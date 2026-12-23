#include "world/chunks/Orgasm_Surface_Lane.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <set>
#include <tuple>

int main(){
    using namespace Chunk_Residency;using namespace std::chrono_literals;
    assert(section_y(-33)==-2&&section_y(-32)==-1&&section_y(-1)==-1&&section_y(0)==0&&section_y(32)==1);
    assert(surface_mask(0,0,[](int,int){return -85;},63)==layer(1));
    assert(surface_mask(-1,-1,[](int x,int z){return x+z+100;},-256)==(layer(1)|layer(2)|layer(3)));
    assert(surface_mask(0,0,[](int,int){return -33;},-256)==layer(-2));
    Surface_Columns columns{-8,12,40};std::set<std::pair<int,int>> xy;
    for(size_t i=0;i<columns.size();++i){
        const auto [x,z]=columns.at(i);
        const int ring=std::max(std::abs(x+8),std::abs(z-12));
        assert(ring>=0&&ring<=40&&xy.emplace(x,z).second);
    }
    assert(xy.size()==81*81);
    // Camera-relative preview order is a permutation of the canonical
    // ring. It never changes the exact ordinary priority traversal.
    constexpr int dx[8]={-1,0,1,1,1,0,-1,-1},dz[8]={-1,-1,-1,0,1,1,1,0};
    for(int dir=0;dir<8;++dir){
        assert(surface_view_octant(float(dx[dir]),float(dz[dir]))==dir);
        std::set<std::pair<int,int>> seen;
        for(size_t i=0;i<columns.size();++i){
            auto pos=columns.facing_at(i,dir),canon=columns.at(i);
            int ring=std::max(std::abs(pos.first+8),std::abs(pos.second-12));
            assert(ring==std::max(std::abs(canon.first+8),std::abs(canon.second-12)));
            assert(seen.insert(pos).second&&xy.contains(pos));
            if(i==size_t(2*ring-1)*size_t(2*ring-1)&&ring)
                assert((pos==std::pair{-8+dx[dir]*ring,12+dz[dir]*ring}));
        }
        assert(seen==xy);
    }
    for(int dir=0;dir<8;++dir){
        assert(surface_facing_rank(-8+dx[dir]*8,12+dz[dir]*8,1,-8,12,dir)==2);
        assert(surface_facing_rank(-8-dx[dir]*8,12-dz[dir]*8,1,-8,12,dir)==0);
        assert(surface_facing_rank(-8+dx[dir]*8,12+dz[dir]*8,2,-8,12,dir)==2);
    }
    assert(surface_facing_rank(1,3,1,0,0,3)==1);
    assert(surface_facing_rank(1,1,1,0,0,3)==2);
    assert(surface_facing_rank(INT32_MAX,INT32_MIN,2,INT32_MIN,INT32_MAX,3)==2);
    assert(surface_facing_rank(0,0,1,0,0,-1)==-1);
    assert(surface_view_octant(0.f,0.f,3)==3);
    assert(surface_view_octant(.5f,-1.f,1)==1); // hysteresis near octant boundary
    assert(surface_view_octant(1.f,0.f,1)==3);
    assert(visual_priority(20,true)==20&&visual_priority(1500,true)==1024&&visual_priority(1500,false)==1500);
    std::atomic<int> computed=0;
    Surface_Lane lane([&](int,int){++computed;return layer(4)|layer(5);});
    auto column=[](size_t i){return Surface_Lane::Key{int(i),-7};};
    auto eligible=[](auto){return true;};
    std::set<std::tuple<int,int,int>> got;
    for(int tick=0;tick<2000&&got.size()<128;++tick){
        lane.pump(64,column,eligible);
        Surface_Lane::Candidate p;
        while(lane.peek(layer(4)|layer(5),p)){
            assert(got.emplace(p.x,p.y,p.z).second);
            if(p.y==4)assert(got.contains({p.x,5,p.z})); // top first
            lane.consume();
        }
        std::this_thread::sleep_for(1ms);
    }
    assert(got.size()==128&&computed==64);
    lane.restart();got.clear();
    for(int tick=0;tick<100&&got.size()<64;++tick){
        lane.pump(64,column,eligible);Surface_Lane::Candidate p;
        while(lane.peek(layer(4),p)){assert(p.y==4);assert(got.emplace(p.x,p.y,p.z).second);lane.consume();}
    }
    // Some full-set hash collisions may require recomputing; no duplicate
    // result or destructive reuse of the authoritative data is possible.
    for(int tick=0;tick<2000&&got.size()<64;++tick){
        lane.pump(64,column,eligible);Surface_Lane::Candidate p;
        while(lane.peek(layer(4),p)){assert(p.y==4&&got.emplace(p.x,p.y,p.z).second);lane.consume();}
        std::this_thread::sleep_for(1ms);
    }
    assert(got.size()==64&&computed<=128);
    // Changing proxy demand with a warm priority cache must not invalidate
    // or recompute the priority hint. The independent cursor also works
    // without resetting the main view cursor.
    std::atomic<int> priorityCalls=0,proxyCalls=0,upgradeCalls=0;
    Surface_Lane demand(Surface_Lane::ComputeDemand([&](int x,int z,Surface_Lane::WorkKind kind){
        SurfaceHint h;
        if(kind!=Surface_Lane::WorkKind::PreviewOnly){++priorityCalls;h.priority=layer(3);}
        if(kind!=Surface_Lane::WorkKind::Priority){
            ++proxyCalls;if(kind==Surface_Lane::WorkKind::PreviewOnly)++upgradeCalls;
            SurfaceTile t;t.x=x;t.z=z;h.preview=t;
        }
        return h;
    }));
    auto pair=[](size_t i){return Surface_Lane::Key{int(i),8};};
    auto never=[](auto){return false;};auto always=[](auto){return true;};
    const auto drain=[&]{Surface_Lane::Candidate p;while(demand.peek(layer(3),p))demand.consume();};
    for(int tick=0;tick<2000&&(!demand.priority_mask(pair(0))||!demand.priority_mask(pair(1)));++tick){
        demand.pump(2,pair,eligible,never,false);drain();std::this_thread::sleep_for(1ms);
    }
    assert(priorityCalls==2&&proxyCalls==0&&!demand.preview(pair(0))&&!demand.preview(pair(1)));
    for(int tick=0;tick<2000&&(!demand.preview(pair(0))||!demand.preview(pair(1)));++tick){
        demand.pump(2,pair,eligible,always,true);drain();
        assert(demand.priority_mask(pair(0))==layer(3)&&demand.priority_mask(pair(1))==layer(3));
        std::this_thread::sleep_for(1ms);
    }
    assert(demand.preview(pair(0))&&demand.preview(pair(1))&&priorityCalls==2&&proxyCalls==2&&upgradeCalls==2);
    for(int tick=0;tick<20;++tick){demand.pump(2,pair,eligible,always,true);drain();}
    assert(priorityCalls==2&&proxyCalls==2);
    std::cout<<"priority-only -> preview upgrade preserves cached priority, 2+2 independent jobs PASS\n";
    // A new outer column can have a proxy before its exact priority mask.
    // No additional worker, duplicate preview, or replacement of that mask.
    std::atomic<int> farPriority=0,farPreview=0;
    Surface_Lane early(Surface_Lane::ComputeDemand([&](int x,int z,Surface_Lane::WorkKind kind){
        SurfaceHint h;
        if(kind!=Surface_Lane::WorkKind::PreviewOnly){h.priority=layer(2);if(x==225)++farPriority;}
        if(kind!=Surface_Lane::WorkKind::Priority){SurfaceTile t;t.x=x;t.z=z;h.preview=t;if(x==225)++farPreview;}
        return h;
    }));
    auto row=[](size_t i){return Surface_Lane::Key{int(i),19};};
    auto far=[](auto k){return k.x>=225;};
    const auto earlyPump=[&]{early.pump(257,row,eligible,far,true,225);
        Surface_Lane::Candidate p;while(early.peek(layer(2),p))early.consume();};
    for(int tick=0;tick<1000&&!early.preview(row(225));++tick){earlyPump();std::this_thread::sleep_for(1ms);}
    assert(early.preview(row(225))&&!early.priority_mask(row(225))&&early.scanned_columns()<225);
    assert(farPriority==0&&farPreview==1);
    for(int tick=0;tick<2000&&!early.priority_mask(row(225));++tick){earlyPump();std::this_thread::sleep_for(1ms);}
    assert(early.preview(row(225))&&early.priority_mask(row(225))==layer(2));
    assert(farPriority==1&&farPreview==1);
    early.restart();for(int tick=0;tick<20;++tick)earlyPump();
    assert(early.preview(row(225))&&early.priority_mask(row(225))==layer(2));
    std::cout<<"fresh far proxy before ordinary priority; single computation per channel PASS\n";
    // Preview-column ordering independent from ordinary callback; turn
    // resets only the preview cursor and retains previous immutable data.
    Surface_Lane oriented(Surface_Lane::ComputeDemand([](int x,int z,Surface_Lane::WorkKind kind){
        SurfaceHint h;if(kind!=Surface_Lane::WorkKind::PreviewOnly)h.priority=layer(2);
        if(kind!=Surface_Lane::WorkKind::Priority){SurfaceTile t;t.x=x;t.z=z;h.preview=t;}return h;
    }));
    Surface_Columns world{0,0,12};int heading=3;
    auto normal=[&](size_t i){auto [x,z]=world.at(i);return Surface_Lane::Key{x,z};};
    auto orientedCol=[&](size_t i){auto [x,z]=world.facing_at(i,heading);return Surface_Lane::Key{x,z};};
    auto outer=[](auto k){return std::max(std::abs(k.x),std::abs(k.z))>=8;};
    auto opump=[&]{oriented.pump(world.size(),normal,eligible,outer,true,225,orientedCol);
        Surface_Lane::Candidate c;while(oriented.peek(layer(2),c))oriented.consume();};
    for(int i=0;i<2000&&!oriented.preview({8,0});++i){opump();std::this_thread::sleep_for(1ms);}
    assert(oriented.preview({8,0})&&oriented.scanned_columns()<225&&!oriented.priority_mask({8,0}));
    for(int i=0;i<12;++i)assert(oriented.preferFirstPublication());
    assert(!oriented.preferFirstPublication());
    heading=7;oriented.restartPreview();
    assert(oriented.preferFirstPublication());
    for(int i=0;i<2000&&!oriented.preview({-8,0});++i){opump();std::this_thread::sleep_for(1ms);}
    assert(oriented.preview({8,0})&&oriented.preview({-8,0})&&oriented.priority_mask({0,0})==layer(2));
    std::cout<<"camera relative permutation and view-turn independent cursor PASS\n";
    // A complete radius-24 view has 2401 priority keys. Former one-way
    // collision victims prevented even one complete 4x4+halo footprint.
    auto wide=std::make_unique<Surface_Lane>(Surface_Lane::ComputeDemand([](int x,int z,Surface_Lane::WorkKind kind){
        SurfaceHint h;if(kind!=Surface_Lane::WorkKind::PreviewOnly)h.priority=layer(2);
        if(kind!=Surface_Lane::WorkKind::Priority){SurfaceTile t;t.x=x;t.z=z;h.preview=t;}return h;
    }));
    Surface_Columns outerWorld{0,0,24};
    auto all=[](auto){return true;};
    auto outerKey=[&](size_t i){auto [x,z]=outerWorld.at(i);return Surface_Lane::Key{x,z};};
    const auto missing=[&](){
        size_t n=0;for(size_t i=0;i<outerWorld.size();++i){
            auto k=outerKey(i);n+=!(wide->preview(k)&&wide->priority_mask(k)==layer(2));
        }return n;
    };
    for(int i=0;i<10000;++i){
        wide->pump(outerWorld.size(),outerKey,all,all,true);
        Surface_Lane::Candidate c;while(wide->peek(layer(2),c))wide->consume();
        if(wide->scanned_columns()==outerWorld.size()&&!missing())break;
        std::this_thread::sleep_for(1ms);
    }
    assert(!missing());
    auto lookup=[&](int x,int z){return wide->preview({x,z});};
    assert(aggregate_super_surface_region(20,-4,lookup)&&aggregate_super_surface_region(-20,4,lookup));
    std::cout<<"2401 simultaneous priority+preview keys, both wide footprints PASS\n";
    for(int radius:{16,24,48})for(int octant=0;octant<8;++octant){
        Surface_Columns view{-57,83,radius};
        auto order=wide_region_order(view,octant,8,true);
        assert(order.count&&order.limit(true)<=16);
        assert(order.limit(true,radius,true)<=surface_tile_budget(radius,true)/4);
        assert(order.limit(true,radius,false)==order.limit(true));
        std::set<std::pair<int,int>> unique;
        int previous=0;
        for(size_t i=0;i<order.count;++i){
            auto q=order.region[i];
            assert(q.x%4==0&&q.z%4==0&&unique.emplace(q.x,q.z).second);
            assert(q.near>=wide_near(radius,8,true)&&q.near>=previous);previous=q.near;
            assert(surface_facing_rank(q.x,q.z,4,view.x,view.z,octant)==2);
            assert(q.x-1>=view.x-radius&&q.x+4<=view.x+radius&&q.z-1>=view.z-radius&&q.z+4<=view.z+radius);
        }
    }
    assert(wide_region_order({0,0,16},3,8,false).count==0);
    for(int radius:{32,40,48})for(int octant=0;octant<8;++octant){
        Surface_Columns v{-57,83,radius};auto o=wide_region_order(v,octant,8,true,8);
        for(size_t i=0;i<o.count;++i){const auto& q=o.region[i];
            assert(q.x%8==0&&q.z%8==0&&q.near>=macro_near(radius,8));
            assert(surface_facing_rank(q.x,q.z,8,v.x,v.z,octant)==2);
            assert(q.x-1>=v.x-radius&&q.x+8<=v.x+radius&&q.z-1>=v.z-radius&&q.z+8<=v.z+radius);
        }
    }
    for(int r:{24,32,48})for(int oct=0;oct<8;++oct){
        Surface_Columns v{-57,83,r};auto bridge=wide_region_order(v,oct,4,true,2,true);
        assert(bridge.count);
        std::set<std::pair<int,int>> uniq;
        for(size_t i=0;i<bridge.count;++i){
            const auto& q=bridge.region[i];
            assert(q.x%2==0&&q.z%2==0&&uniq.emplace(q.x,q.z).second);
            assert(q.near>=4&&q.near+1<wide_near(r,4,true,true));
            assert(surface_facing_rank(q.x,q.z,2,v.x,v.z,oct)==2);
        }
    }
    for(int oct=0;oct<8;++oct){
        Surface_Columns v{-57,83,32};const auto front=wide_region_order(v,oct,4,true,8);
        const auto all=wide_region_order(v,oct,4,true,8,false,true);
        assert(all.count>front.count&&all.count<=64);
        std::set<std::pair<int,int>> keys;int previous=2;
        for(size_t i=0;i<all.count;++i){
            const auto& q=all.region[i];assert(q.facing<=previous&&q.facing>=0);
            previous=q.facing;assert(keys.emplace(q.x,q.z).second&&q.near>=macro_near(32,4,true));
            assert(q.x%8==0&&q.z%8==0&&q.x-1>=v.x-v.r&&q.x+8<=v.x+v.r&&q.z-1>=v.z-v.r&&q.z+8<=v.z+v.r);
        }
    }
    static_assert(masked_wide_min_columns(4)==12&&masked_wide_min_columns(8)==48);
    static_assert(wide_near(32,4,true,true)==10&&parent_near(32,4,true,true)==7);
    static_assert(wide_near(32,8,true,true)==10&&parent_near(32,8,true,true)==9);
    static_assert(wide_near(16,4,true,true)==wide_near(16,4,true));
    static_assert(macro_near(32,4)==18&&macro_near(32,4,true)==12);
    auto midOrder=wide_region_order({-57,83,32},1,4,true,4,true);
    assert(midOrder.count&&midOrder.region[0].near>=10&&midOrder.region[0].near<16);
    assert(wide_region_order({-57,83,32},1,8,true,8).count>0);
    assert(!wide_region_order({-57,83,24},1,8,true,8).count);
    static_assert(visual_bridge_floor(8,16,SurfaceProxyMode::Auto,true,true)==4);
    static_assert(visual_bridge_floor(8,16,SurfaceProxyMode::Auto,false,true)==8);
    static_assert(visual_bridge_floor(8,16,SurfaceProxyMode::Auto,true,false)==8);
    static_assert(visual_bridge_floor(8,12,SurfaceProxyMode::Auto,true,true)==8);
    static_assert(visual_bridge_floor(4,16,SurfaceProxyMode::Force,true,true)==4);
    static_assert(visual_bridge_floor(999,16,SurfaceProxyMode::Auto,true,true)==999);

    std::cout<<"wide front bands: 24 negative-origin directional windows, aligned non-overlapping and halo in range PASS\n";

    std::cout<<"surface hints, deep water, negative Y, bounded queue, cached view restart and clipping PASS (computations "<<computed<<")\n";
}
