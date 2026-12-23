#include <tuple>
#include "world/chunks/Orgasm_Far_Horizon.h"
#include "world/chunks/Orgasm_Far_Voxel.h"
#include "world/chunks/Orgasm_Far_Section_Mask.h"
#include "rendering/vulkan/entities/ItemQuadIndexPlan.h"
#include "rendering/vulkan/entities/ItemImmutableVersionPool.h"
#include "rendering/vulkan/entities/FarItemQuad.h"
#include "rendering/vulkan/entities/FarQuadIndexPlan.h"
#include "world/chunks/Orgasm_Visual_Surface.h"
#include <cassert>
#include <iostream>
#include <map>
#include <bit>
int main(){
    using Chunk_Residency::SurfaceProxyMode;
    using Chunk_Residency::surface_proxy_min_distance;
    static_assert(surface_proxy_min_distance(SurfaceProxyMode::Off,48)>48);
    static_assert(surface_proxy_min_distance(SurfaceProxyMode::Auto,11)>11);
    static_assert(surface_proxy_min_distance(SurfaceProxyMode::Auto,12)==8);
    static_assert(surface_proxy_min_distance(SurfaceProxyMode::Force,4)==4);
    static_assert(surface_proxy_min_distance(SurfaceProxyMode::Force,3)>3);
    using namespace Chunk_Residency;
    auto height=[](int x,int z){return (x+z)/16+64;};
    auto material=[](int,int,int){return uint16_t(3);};
    for(int x=-5;x<=5;++x)for(int z=-5;z<=5;++z){
        auto t=sample_surface_tile(x,z,height,material,63,7);
        auto east=sample_surface_tile(x+1,z,height,material,63,7);
        auto south=sample_surface_tile(x,z+1,height,material,63,7);
        for(int j=0;j<2;++j){
            assert(t.cells[j*2+1].neighbor[1]==east.cells[j*2].top);
            assert(east.cells[j*2].neighbor[0]==t.cells[j*2+1].top);
        }
        for(int i=0;i<2;++i){
            assert(t.cells[2+i].neighbor[3]==south.cells[i].top);
            assert(south.cells[i].neighbor[2]==t.cells[2+i].top);
        }
    }
    const auto water=sample_surface_tile(-1,-1,[](int,int){return -61;},material,63,7);
    for(auto c:water.cells)assert(c.water&&c.top==64&&c.material==7);
    SurfaceFrame first,second;first.tiles.resize(128);second.tiles.resize(128);
    first.acknowledge(0);first.acknowledge(63);first.acknowledge(64);first.acknowledge(127);first.acknowledge(128);
    const auto bits=first.acknowledgements();
    assert(bits[0]==((uint64_t{1}<<63)|1u)&&bits[1]==bits[0]);
    assert(SurfaceFrame::acknowledged(bits,0)&&SurfaceFrame::acknowledged(bits,63)&&SurfaceFrame::acknowledged(bits,64)&&SurfaceFrame::acknowledged(bits,127));
    assert(!SurfaceFrame::acknowledged(bits,65)&&!SurfaceFrame::acknowledged(bits,128));
    assert((second.acknowledgements()==SurfaceFrame::AckWords{}));
    second.tiles.resize(64);second.acknowledge(64);
    assert((second.acknowledgements()==SurfaceFrame::AckWords{}));
    SurfaceFrame third;third.tiles.resize(192);
    third.acknowledge(128);third.acknowledge(191);third.acknowledge(192);
    const auto thirdBits=third.acknowledgements();
    assert(thirdBits[0]==0&&thirdBits[1]==0&&thirdBits[2]==((uint64_t{1}<<63)|1u));
    assert(SurfaceFrame::acknowledged(thirdBits,128)&&SurfaceFrame::acknowledged(thirdBits,191));
    assert(!SurfaceFrame::acknowledged(thirdBits,127)&&!SurfaceFrame::acknowledged(thirdBits,192));
    static_assert(surface_tile_budget(16,true,true)==64&&surface_tile_budget(24,true,true)==96&&
                  surface_tile_budget(32,true,true)==192&&surface_tile_budget(48,false,true)==64);
    static_assert(surface_tile_budget(16,true)==64&&surface_tile_budget(24,true)==96&&surface_tile_budget(32,true)==128&&surface_tile_budget(96,false)==64);
    Far_Protected_Holds hold;hold.recenter(-57,83);hold.set(-57,83);hold.set(-60,80);hold.set(-54,86);hold.set(-53,86);
    assert(hold.contains(-57,83)&&hold.contains(-60,80)&&hold.contains(-54,86)&&!hold.contains(-53,86));
    hold.recenter(-56,83);assert(hold.contains(-57,83)&&!hold.contains(-60,80)&&hold.contains(-54,86));
    hold.erase(-57,83);assert(!hold.contains(-57,83));hold.recenter(0,0);assert(!hold.bits);
    Far_Horizon_Window nearMask{-57,-83,65,std::vector<uint32_t>((65*65+31)/32)};
    nearMask.set(-57,-83);nearMask.set(-25,-83);nearMask.set(7,-19);
    assert(nearMask.contains(-57,-83)&&nearMask.contains(-25,-83)&&nearMask.contains(7,-19));
    assert(!nearMask.contains(-58,-83)&&!nearMask.contains(8,-19));nearMask.erase(-25,-83);
    assert(!nearMask.contains(-25,-83)&&nearMask.contains(-57,-83)&&nearMask.contains(7,-19));
    Far_Section_Mask sections(nearMask);
    assert(sections.set(-57,2,-83)&&!sections.set(-57,2,-83));
    assert(sections.set(-57,Far_Section_Mask::maxY,-83)&&sections.contains(-57,2,-83));
    assert(!sections.contains(-57,3,-83)&&!sections.set(-58,2,-83));
    const auto packed=sections.encode(nearMask);
    const size_t base=5+nearMask.bits.size();
    assert(packed[0]==Far_Section_Mask::magic&&packed[4]==uint32_t(Far_Section_Mask::minY));
    assert((packed[base+size_t((2-Far_Section_Mask::minY)/32)]&(1u<<((2-Far_Section_Mask::minY)%32)))!=0);
    assert((packed[base+size_t((Far_Section_Mask::maxY-Far_Section_Mask::minY)/32)]&
            (1u<<((Far_Section_Mask::maxY-Far_Section_Mask::minY)%32)))!=0);
    const auto horizon=build_far_horizon(-57,83,[](int x,int z){return 64+(x^z)%17;},[](int,int){return uint16_t(1);},63,7);
    assert(horizon&&horizon->coveredColumns==250000&&horizon->cells.size()<8192);
    std::vector<uint8_t> cover(250000);
    for(const auto& c:horizon->cells){
        assert(c.w&&c.d);
        const int near=far_horizon_distance(-57,83,c.x,c.z,c.w,c.d);
        assert(c.w<=far_horizon_stride(near)&&c.d<=far_horizon_stride(near));
        for(int z=c.z;z<c.z+c.d;++z)for(int x=c.x;x<c.x+c.w;++x){
            const int ix=x+57+250,iz=z-83+250;assert(ix>=0&&ix<500&&iz>=0&&iz<500);
            assert(++cover[iz*500+ix]==1);
        }
    }
    assert(std::all_of(cover.begin(),cover.end(),[](uint8_t n){return n==1;}));
    // Full footprint, each vertical seam split exactly at adjacent patch
    // boundaries (including negative columns). Only higher patch emits it.
    std::vector<int32_t> owners(250000,-1);
    for(size_t k=0;k<horizon->cells.size();++k){
        const auto& c=horizon->cells[k];
        for(int z=c.z;z<c.z+c.d;++z)for(int x=c.x;x<c.x+c.w;++x)
            owners[(z-83+250)*500+x+57+250]=int32_t(k);
    }
    auto own=[&](int x,int z)->int32_t{
        x+=57+250;z+=250-83;return x<0||z<0||x>=500||z>=500?-1:owners[z*500+x];
    };
    Far_Voxel_Patch_Cache cache;
    cache.build(*horizon);
    const auto samePatch=[](const Far_Voxel_Patch& a,const Far_Voxel_Patch& b){
        return a.x==b.x&&a.z==b.z&&a.w==b.w&&a.d==b.d&&a.top==b.top&&a.material==b.material&&a.water==b.water;
    };
    uint64_t cacheComparisons=0;
    uint64_t area=0,walls=0,patches=0;
    for(const auto& c:horizon->cells){
        const int n=far_voxel_subdivisions(*horizon,c);
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto p=far_voxel_patch(*horizon,c,i,j);
            ++patches;area+=uint64_t(p.w)*p.d;
            assert(p.w>0&&p.d>0&&p.x==c.x*32+i*p.w&&p.z==c.z*32+j*p.d);
            Far_Voxel_Patch q{};
            assert(far_voxel_at(*horizon,own,p.x,p.z,q)&&q.x==p.x&&q.z==p.z&&q.top==p.top);
            assert(far_voxel_at(*horizon,own,p.x+p.w-1,p.z+p.d-1,q)&&q.x==p.x&&q.z==p.z);
            assert(cache.at(*horizon,own,p.x,p.z,q)&&samePatch(p,q));
            assert(cache.at(*horizon,own,p.x+p.w-1,p.z+p.d-1,q)&&samePatch(p,q));
            std::vector<std::tuple<int,int,int,float>> originalEdges,cachedEdges;
            far_voxel_walls(*horizon,p,own,[&](int dir,int a,int b,float low){originalEdges.emplace_back(dir,a,b,low);});
            far_voxel_walls_lookup(p,[&](int x,int z,Far_Voxel_Patch& q){return cache.at(*horizon,own,x,z,q);},
                [&](int dir,int a,int b,float low){cachedEdges.emplace_back(dir,a,b,low);});
            assert(originalEdges==cachedEdges);
            cacheComparisons+=2+originalEdges.size();
            assert(p.water?p.top==63.875f:std::floor(p.top)==p.top);
            far_voxel_walls(*horizon,p,own,[&](int dir,int a,int b,float low){
                ++walls;assert(a<b&&low<p.top);
                const int x=dir==0?p.x-1:dir==1?p.x+p.w:a;
                const int z=dir==2?p.z-1:dir==3?p.z+p.d:a;
                Far_Voxel_Patch other{};
                if(far_voxel_at(*horizon,own,x,z,other)) {
                    assert(low==other.top&&b<=(dir<2?other.z+other.d:other.x+other.w));
                }else assert(low==Config::world_min_y);
            });
        }
    }
    assert(area==uint64_t(500*32)*(500*32)&&walls>0&&patches<100000);
    assert(cache.patches.size()==patches);
    std::cout<<"cache exact patch and wall comparisons "<<cacheComparisons<<" PASS\n";
    std::cout<<"far voxel "<<patches<<" flat patches, "<<walls<<" exposed edge segments, partition/negative coordinates PASS\n";
    // Ranged draws use source triangle offsets even after exact quad
    // compaction. Every retained interval resolves the same vertices.
    struct Vertex{float x,y,z,u,v,nx,ny,nz,light;};
    std::vector<Vertex> triangles;
    for(int i=0;i<280;++i){
        const Vertex a{float(i),1,0,0,0,0,1,0,240},b{float(i+1),1,0,1,0,0,1,0,240},
                     c{float(i+1),1,1,1,1,0,1,0,240},d{float(i),1,1,0,1,0,1,0,240};
        triangles.insert(triangles.end(),{a,b,c,a,c,d});
    }
    OptiCraft::Vulkan::ItemQuadIndexPlan<Vertex> index;
    index.build(triangles);
    assert(index.savesBytes()&&index.indices.size()==triangles.size());
    for(size_t k=0;k<triangles.size();++k)
        assert(index.equal(triangles[k],index.vertices[index.indices[k]]));
    std::cout<<"ranged compact indices preserve all source positions PASS\n";
    size_t detailCalls=0,detailPatches=0,middlePatches=0,outerPatches=0;
    auto detailSample=[&](int x,int z){++detailCalls;return std::pair{60+int((uint32_t(x)^uint32_t(z))%17),uint16_t((uint32_t(x)^uint32_t(z))&1?3:5)};};
    const auto precise=build_far_horizon(-57,83,[](int,int){return 90;},
        [](int,int){return uint16_t(1);},63,7,{},detailSample);
    assert(precise&&precise->coveredColumns==250000);
    for(const auto& c:precise->cells){
        const int near=far_horizon_distance(precise->centerX,precise->centerZ,c.x,c.z,c.w,c.d);
        if(near>=far_horizon_detail_radius(precise->fine,precise->middleDetail,precise->outerDetail)){assert(!c.detailN);continue;}
        const int n=far_voxel_subdivisions(*precise,c);assert(c.detailN==n);
        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
            const auto p=far_voxel_patch(*precise,c,i,j);++detailPatches;if(near>=64)++outerPatches;else if(near>=32)++middlePatches;
            const uint32_t hash=uint32_t(p.x+p.w/2)^uint32_t(p.z+p.d/2);
            const int h=60+int(hash%17),step=near<16?1:near<32?2:near<64?4:near<128?8:16;
            assert(p.water==(h<63));
            assert(p.material==(h<63?7:(hash&1?3:5)));
            assert(p.top==(h<63?63.875f:float(std::max(64,int(std::floor((h+1.f)/step+.5f))*step))));
        }
    }
    assert(detailCalls==detailPatches&&detailCalls>0&&detailCalls<250000);
    assert((middlePatches>0)==(precise->fine&&precise->middleDetail));
    assert((outerPatches>0)==(precise->fine&&precise->middleDetail&&precise->outerDetail));
    std::cout<<"direct natural surface samples "<<detailCalls<<" middle "<<middlePatches<<" outer "<<outerPatches<<" material/height/negative-coordinates PASS\n";
    // Inland water is sampled at the actual waterline, not snapped to ocean
    // level or quantized as a mountain. Unspecified ocean columns still fill.
    auto watershed=build_far_horizon(-57,83,[](int,int){return 90;},[](int,int){return uint16_t(1);},63,7,{},
        [](int x,int z){return (uint32_t(x)^uint32_t(z))&8u?
            std::pair{96,uint16_t(7)}:std::pair{59,uint16_t(1)};});
    size_t inland=0,ocean=0;
    for(const auto& c:watershed->cells)if(c.detailN){
        for(int j=0;j<c.detailN;++j)for(int i=0;i<c.detailN;++i){
            const auto p=far_voxel_patch(*watershed,c,i,j);
            const bool wet=(uint32_t(p.x+p.w/2)^uint32_t(p.z+p.d/2))&8u;
            assert(p.water&&p.material==7);
            assert(p.top==(wet?96.875f:63.875f));
            wet?++inland:++ocean;
        }
    }
    assert(inland&&ocean);
    std::cout<<"inland water "<<inland<<" sea "<<ocean<<" samples PASS\n";
    auto forest=build_far_horizon(-57,83,[](int,int){return 90;},[](int,int){return uint16_t(1);},63,7,{},
        nullptr,[](int x,int z,int step)->std::optional<Far_Horizon_Tree>{return Far_Horizon_Tree{x+step/2,90,z+step/2,4,0};});
    assert(forest&&forest->coveredColumns==250000);
    assert(forest->trees.size()==(forest->fine&&far_outer_trees_enabled()?5120:4096));
    std::vector<bool> treeClaimed(forest->trees.size());
    size_t nearTreeCount=0,outerTreeCount=0;
    for(const auto& c:forest->cells){
        const int distance=far_horizon_distance(forest->centerX,forest->centerZ,c.x,c.z,c.w,c.d);
        if(distance<32)nearTreeCount+=c.treeCount;
        else {assert(!c.treeCount||distance<96);outerTreeCount+=c.treeCount;}
        for(size_t k=c.firstTree;k<size_t(c.firstTree)+c.treeCount;++k){
            assert(k<forest->trees.size()&&!treeClaimed[k]);treeClaimed[k]=true;const auto& tree=forest->trees[k];
            assert(tree.x>=c.x*32&&tree.x<(c.x+c.w)*32&&tree.z>=c.z*32&&tree.z<(c.z+c.d)*32);
        }
    }
    assert(std::all_of(treeClaimed.begin(),treeClaimed.end(),[](bool v){return v;}));
    assert(nearTreeCount==4096&&outerTreeCount==(forest->fine&&far_outer_trees_enabled()?1024u:0u));
    std::cout<<"bounded representative trees "<<nearTreeCount<<" near "<<outerTreeCount<<" outer, cell ownership and full terrain coverage PASS\n";
    // Actual sky intervals remain vertically separate from ground and each
    // other. A neighbor covers only its overlapping band of the side wall.
    Far_Sky_Frame fakeSky;
    fakeSky.footprints={{-8,-8,8,8,0,1},{0,-8,8,8,1,1}};
    fakeSky.ranges={{200,210},{205,215}};
    Far_Sky_Lookup skyLookup(fakeSky);
    std::vector<std::array<int,5>> leftEdges,rightEdges;
    far_sky_walls(skyLookup,fakeSky.footprints[0],fakeSky.ranges[0],
        [&](int d,int a,int b,int lo,int hi){if(d==1)leftEdges.push_back({d,a,b,lo,hi});});
    far_sky_walls(skyLookup,fakeSky.footprints[1],fakeSky.ranges[1],
        [&](int d,int a,int b,int lo,int hi){if(d==0)rightEdges.push_back({d,a,b,lo,hi});});
    assert((leftEdges==std::vector<std::array<int,5>>{{1,-8,0,200,205}}));
    assert((rightEdges==std::vector<std::array<int,5>>{{0,-8,0,211,216}}));
    struct Range {int x,y;};
    const std::array<std::array<int,2>,1> anchor{{{0,0}}};
    auto skyFrame=build_far_sky(0,0,4,anchor,[](int x,int z){
        if(std::abs(x)<24&&std::abs(z)<24)return std::array<Range,3>{{{200,210},{240,252},{1,0}}};
        return std::array<Range,3>{{{1,0},{1,0},{1,0}}};
    });
    assert(skyFrame&&!skyFrame->truncated&&skyFrame->footprints.size()==36&&skyFrame->ranges.size()==72);
    for(const auto& p:skyFrame->footprints)assert(p.count==2&&p.w==8&&p.d==8);
    std::cout<<"sky interval footprint, overlap subtraction, multiple layers and negative positions PASS\n";
    std::vector<std::array<int,2>> denseSkyAnchors;
    for(int z=-8000;z<=8000;z+=384)for(int x=-8000;x<=8000;x+=384)denseSkyAnchors.push_back({x,z});
    auto budgetSky=build_far_sky(0,0,250,denseSkyAnchors,[](int,int){return std::array<Range,1>{{{1,0}}};});
    assert(budgetSky&&!budgetSky->truncated&&budgetSky->samples<=32768&&budgetSky->coarsenedTiles>0);
    std::cout<<"sky budget "<<budgetSky->samples<<" samples, "<<budgetSky->coarsenedTiles<<" far tiles coarsened PASS\n";
    std::array<Far_Voxel_Patch,64> flatGrid{};
    for(int z=0;z<8;++z)for(int x=0;x<8;++x)flatGrid[z*8+x]={x*4,z*4,4,4,72.f,1,false};
    size_t faces=0,mergedArea=0;
    faces=far_voxel_greedy_tops(flatGrid,8,[&](const auto& p,int w,int d){assert(p.top==72.f&&p.material==1);mergedArea+=p.w*p.d*w*d;});
    assert(faces==1&&mergedArea==1024);
    flatGrid[3*8+3].top=73.f;mergedArea=0;
    faces=far_voxel_greedy_tops(flatGrid,8,[&](const auto& p,int w,int d){mergedArea+=p.w*p.d*w*d;});
    assert(faces>1&&mergedArea==1024);
    std::cout<<"greedy flat tops preserve footprint and material/height boundaries PASS\n";
    // Flat and sheltered terrain share identical positions and footprint;
    // only the render-only tag may split a merged top.
    const auto absent=[](int,int,Far_Voxel_Patch&){return false;};
    std::array<uint8_t,64> shelter{};
    for(auto& p:flatGrid)p.top=72.f;
    for(int j=0;j<8;++j)for(int i=0;i<8;++i)
        assert(far_voxel_top_shelter(flatGrid,8,i,j,absent)==0);
    flatGrid[3*8+3].top=80.f;
    assert(far_voxel_top_shelter(flatGrid,8,2,3,absent)==2);
    assert(far_voxel_top_shelter(flatGrid,8,3,3,absent)==0);
    flatGrid[2*8+2].top=76.f;
    assert(far_voxel_top_shelter(flatGrid,8,2,3,absent)==6);
    flatGrid[2*8+2].water=true;
    assert(far_voxel_top_shelter(flatGrid,8,2,3,absent)==2);
    flatGrid[3*8+2].caveFloor=true;
    assert(far_voxel_top_shelter(flatGrid,8,2,3,absent)==0);
    flatGrid[3*8+2].caveFloor=false;
    const auto raisedEdge=[](int x,int z,Far_Voxel_Patch& q){
        if(x==-1&&z==2){q={-4,0,4,4,80.f,1,false};return true;}
        return false;
    };
    assert(far_voxel_top_shelter(flatGrid,8,0,0,raisedEdge)==1);
    for(auto& p:flatGrid){p.top=72.f;p.water=false;p.caveFloor=false;}
    shelter[3*8+3]=2;mergedArea=0;
    faces=far_voxel_greedy_tops(flatGrid,8,[&](const auto& p,int w,int d){
        mergedArea+=p.w*p.d*w*d;
        const auto c=shelter[size_t(&p-flatGrid.data())];
        for(int z=0;z<d;++z)for(int x=0;x<w;++x)
            assert(shelter[(p.z/4+z)*8+p.x/4+x]==c);
    },shelter);
    assert(faces>1&&mergedArea==1024&&far_shelter_light_tag(0,4)==240&&far_shelter_light_tag(15,16)==409);
    std::cout<<"far shelter flat, ridge, wet/cave, cell boundary and greedy footprint PASS\n";
    size_t packedChecks=0;
    using OptiCraft::Vulkan::FarItemVertex;
    for(unsigned dir=0;dir<6;++dir)for(unsigned mag=8;mag<=256;++mag)
        for(unsigned l=0;l<=511;++l){
            std::array<float,4> exact{};exact[dir/2]=float(mag)*((dir&1u)?-.125f:.125f);exact[3]=float(l);
            const auto packed=FarItemVertex::pack(exact[0],exact[1],exact[2],exact[3]);
            assert(FarItemVertex::unpack(packed)==exact);++packedChecks;
        }
    assert(packedChecks==6*249*512);
    for(const auto invalid: {std::array<float,4>{1,1,0,240}, {0,0,0,240}, {1.01f,0,0,240},
                              {33,0,0,240}, {1,0,0,512}, {1,0,0,240.5f}}){
        bool rejected=false;
        try{(void)FarItemVertex::pack(invalid[0],invalid[1],invalid[2],invalid[3]);}
        catch(const std::invalid_argument&){rejected=true;}
        assert(rejected);
    }
    std::cout<<"far packed vertex "<<packedChecks<<" exact normal/light combinations PASS\n";
    using OptiCraft::Vulkan::FarItemQuad;
    uint64_t exactCorners=0;
    for(int k=-1000;k<1000;++k)for(unsigned dir=0;dir<6;++dir){
        float x=float(k*32),X=x+float((k*k)%500+1),z=float(k*17),Z=z+float((k*k)%127+1);
        float a=float(k%97),b=a+.125f,c=a+2.f,d=a+4.f;
        using P=std::array<float,3>;
        std::array<P,4> points{};
        switch(dir){
        case 0:points={P{X,a,Z},P{X,b,z},P{X,c,z},P{X,d,Z}};break;
        case 1:points={P{x,a,z},P{x,b,Z},P{x,c,Z},P{x,d,z}};break;
        case 2:points={P{x,a,Z},P{X,b,Z},P{X,c,z},P{x,d,z}};break;
        case 3:points={P{x,a,z},P{X,b,z},P{X,c,Z},P{x,d,Z}};break;
        case 4:points={P{x,a,Z},P{X,b,Z},P{X,c,Z},P{x,d,Z}};break;
        case 5:points={P{X,a,z},P{x,b,z},P{x,c,z},P{X,d,z}};break;
        }
        std::array<float,3> n{};n[dir/2]=(dir&1u)?-4.f:4.f;
        const uint32_t face=FarItemVertex::pack(n[0],n[1],n[2],256.f);
        const auto q=FarItemQuad::pack(points,.125f,.25f,.75f,.875f,face);
        const std::array<float,4> u{.125f,.75f,.75f,.125f},v{.25f,.25f,.875f,.875f};
        for(uint32_t j=0;j<4;++j){
            const auto vertex=q.vertex(j);
            assert(vertex.x==points[j][0]&&vertex.y==points[j][1]&&vertex.z==points[j][2]&&
                   vertex.u==u[j]&&vertex.v==v[j]&&vertex.face==face);
            ++exactCorners;
        }
    }
    std::cout<<"far instance quad "<<exactCorners<<" exact corners incl sloping Y and negative positions PASS\n";
    using OptiCraft::Vulkan::FarQuadIndexPlan;
    uint64_t exactIndices=0,draws=0;
    const auto verifyDraws=[&](uint32_t first,uint32_t count,uint32_t total){
        uint32_t logical=first;
        assert(FarQuadIndexPlan::each(first,count,total,[&](uint32_t n,int32_t base){
            assert(n<=FarQuadIndexPlan::kIndices&&n%6==0);++draws;
            for(uint32_t q=0;q<n/6;++q){
                const auto prefix=FarQuadIndexPlan::quad(q);
                constexpr std::array<uint32_t,6> pattern{0,1,2,0,2,3};
                const uint32_t expected=(logical/6)*4;
                for(uint32_t j=0;j<6;++j){assert(uint32_t(base)+prefix[j]==expected+pattern[j]);++exactIndices;}
                logical+=6;
            }
        }));
        assert(logical==first+count);
    };
    constexpr uint32_t edge=FarQuadIndexPlan::kIndices;
    for(uint32_t begin:{0u,6u,edge-6,edge,edge+6,edge*2})
        for(uint32_t count:{0u,6u,edge-6,edge,edge+6,edge*2,edge*2+6})
            verifyDraws(begin,count,edge*6);
    verifyDraws(0,1837188,1837188);
    verifyDraws(294000,910002,1837188);
    const auto noDraw=[](uint32_t,int32_t){assert(false);};
    assert(!FarQuadIndexPlan::each(1,6,12,noDraw));
    assert(!FarQuadIndexPlan::each(6,7,18,noDraw));
    assert(!FarQuadIndexPlan::each(12,12,18,noDraw));
    assert(!FarQuadIndexPlan::each(0,6,7,noDraw));
    std::cout<<"far fixed index prefix "<<exactIndices<<" exact source indices across "<<draws<<" draws PASS\n";
    struct Version{uint64_t revision=0;int capacity=0;};
    OptiCraft::Vulkan::ItemImmutableVersionPool<Version,2> versions;
    auto firstVersionPtr=versions.acquire([](const Version& v){return v.capacity>=10;});firstVersionPtr->revision=1;firstVersionPtr->capacity=10;
    auto* firstVersion=firstVersionPtr.get();versions.publish(0,firstVersionPtr);firstVersionPtr.reset();
    // Published current survives even when CPU owner and all slot refs
    // are gone; a new slot must rebind the exact immutable generation.
    versions.release(0);
    versions.trimIdle(0);
    assert(versions.current()==firstVersion&&versions.size()==1);
    assert(versions.bindCurrent(1,1)&&versions.bound(1)==firstVersion);
    assert(!versions.bindCurrent(0,2));
    assert(versions.bindCurrent(0,1)&&versions.bound(0)==firstVersion);
    versions.release(0);
    auto secondVersion=versions.acquire([](const Version& v){return v.capacity>=10;});
    assert(secondVersion.get()!=firstVersion);secondVersion->revision=2;secondVersion->capacity=10;
    versions.publish(0,secondVersion);secondVersion.reset();
    assert(versions.bound(1)==firstVersion&&versions.bound(0)->revision==2);
    versions.release(1);
    auto reuse=versions.acquire([](const Version& v){return v.capacity>=10;});
    assert(reuse.get()==firstVersion&&versions.size()==2);
    reuse.reset();versions.clearCurrent();versions.trimIdle(0);
    assert(versions.size()==1&&versions.bound(0)->revision==2);
    versions.release(0);versions.trimIdle(0);assert(versions.size()==0);
    {
    // Pressure may reclaim only idle allocations, and only selected heaps.
    struct BudgetVersion{uint64_t revision=0,bytes=0;uint32_t heap=0;};
    OptiCraft::Vulkan::ItemImmutableVersionPool<BudgetVersion,2> budgetVersions;
    auto a=budgetVersions.acquire([](const auto&){return false;});a->revision=1;a->bytes=100;a->heap=0;
    budgetVersions.publish(0,a);a.reset();
    auto b=budgetVersions.acquire([](const auto&){return false;});b->revision=2;b->bytes=200;b->heap=0;
    budgetVersions.publish(1,b);b.reset();
    auto idle=std::make_shared<BudgetVersion>();idle->bytes=300;idle->heap=1;
    budgetVersions.addIdle(idle);idle.reset();
    uint64_t reclaimed=0;
    const auto onlyHeap0=[&](const auto& v){if(v.heap!=0)return false;reclaimed+=v.bytes;return true;};
    assert(budgetVersions.trimIdleIf(onlyHeap0)==0&&reclaimed==0&&budgetVersions.size()==3);
    budgetVersions.release(0);
    assert(budgetVersions.trimIdleIf(onlyHeap0)==1&&reclaimed==100&&budgetVersions.size()==2);
    assert(budgetVersions.current()->revision==2&&budgetVersions.bound(1)->revision==2);
    budgetVersions.release(1);
    assert(budgetVersions.trimIdleIf(onlyHeap0)==0&&budgetVersions.current()->revision==2);
    assert(budgetVersions.trimIdleIf([&](const auto& v){reclaimed+=v.bytes;return true;})==1&&reclaimed==400);
    assert(budgetVersions.size()==1&&budgetVersions.bindCurrent(0,2));
    std::cout<<"pressure reclaims only selected idle immutable versions; current and in-flight preserved PASS\n";
    }
    std::cout<<"immutable GPU generations share frames, reuse only after slot release PASS\n";
    std::cout<<"far horizon "<<horizon->cells.size()<<" cells, 250000/250000 columns, exact coverage\n";
    std::map<std::pair<int,int>,SurfaceTile> children;
    for(int z=-8;z<8;++z)for(int x=-8;x<8;++x)children[{x,z}]=sample_surface_tile(x,z,height,material,63,7);
    auto lookup=[&](int x,int z)->const SurfaceTile*{const auto it=children.find({x,z});return it==children.end()?nullptr:&it->second;};
    auto a=aggregate_surface_region(-4,-4,lookup),b=aggregate_surface_region(-2,-4,lookup);
    assert(a&&b&&a->span==2&&a->contains(-3,-3)&&!a->contains(-2,-3));
    for(int j=0;j<2;++j){
        const auto& aa=a->cells[j*2+1];const auto& bb=b->cells[j*2];
        assert(aa.neighbor[1]==bb.top&&bb.neighbor[0]==aa.top);
        auto fine=lookup(-2,-4+j);assert(aa.fineNeighbor[1][0]==fine->cells[0].top&&aa.fineNeighbor[1][1]==fine->cells[2].top);
    }
    assert(!aggregate_surface_region(-3,-4,lookup)&&!aggregate_surface_region(-8,-8,lookup));
    for(size_t i=0;i<4;++i){auto [x,z]=a->cellColumn(i);auto c=lookup(x,z);for(auto f:c->cells)assert(a->cells[i].top>=f.top);}
    Structure_Silhouette::Column building;building.x=-4;building.z=-4;
    building.insert(0,31,0,5);building.insert(3,34,5,7);building.insert(8,8,31,9);
    building.insert(32,50,0,99); // outside column
    assert(building.bins[0].occupied&&building.bins[0].x0==0&&building.bins[0].x1==4);
    assert(building.bins[0].z1==6&&building.bins[0].y0==31&&building.bins[0].y1==35&&building.bins[0].material==7);
    attach_structure_column(children.at({-4,-4}),building);
    Structure_Silhouette::Column secondBuilding;secondBuilding.x=-1;secondBuilding.z=-1;secondBuilding.insert(31,10,31,6);
    attach_structure_column(children.at({-1,-1}),secondBuilding);
    auto parentStructure=aggregate_surface_region(-4,-4,lookup);
    assert(parentStructure&&parentStructure->structures&&parentStructure->structures->columns.size()==1);
    auto super=aggregate_super_surface_region(-4,-4,lookup);
    assert(super&&super->structures&&super->structures->columns.size()==2);
    assert(super->structures->columns[0].bins[0].y1==35&&super->structures->columns[1].x==-1);
    assert(!aggregate_surface_region(0,-4,lookup)->structures);
    std::cout<<"structure bins clipped, vertical bounds/material retained across LOD PASS\n";
    auto superEast=aggregate_super_surface_region(0,-4,lookup);
    assert(super&&superEast&&super->span==4&&super->superDetail);
    assert(super->contains(-1,-1)&&!super->contains(0,-1));
    auto masked=*super;
    assert(masked.coverage_mask()==0xffff&&masked.exclude_column(-4,-4));
    assert(masked.bounds(-4,-4)&&!masked.contains(-4,-4)&&masked.coverage_mask()==0xfffe);
    assert(!masked.exclude_column(-4,-4)&&masked.exclude_column(-1,-1)&&masked.coverage_mask()==0x7ffe);
    assert(masked.contains(-3,-4)&&super->contains(-4,-4)); // immutable old copy
    for(int z=-4;z<0;++z)for(int x=-4;x<0;++x)if(masked.contains(x,z))assert(masked.exclude_column(x,z));
    assert(masked.coverage_mask()==0&&!masked.contains(-3,-4));
    auto maskedParent=*a;
    assert(maskedParent.exclude_column(-3,-4)&&maskedParent.coverage_mask()==0xd&&maskedParent.contains(-4,-3));
    auto maskedFine=*lookup(-4,-4);
    assert(maskedFine.exclude_column(-4,-4)&&!maskedFine.coverage_mask());
    std::cout<<"column exclusions preserve neighboring coverage and immutable old frame PASS\n";

    assert(!aggregate_super_surface_region(-3,-4,lookup)&&!aggregate_super_surface_region(-8,-8,lookup));
    for(int dz=0;dz<4;++dz)for(int dx=0;dx<4;++dx){
        auto fine=lookup(-4+dx,-4+dz);const auto k=super_column(dx,dz),q=super_quadrant(dx,dz);
        assert(super->superDetail->columnTop[k]==representative(*fine).top);
        for(size_t c=0;c<4;++c){
            assert(super->cells[q].top>=fine->cells[c].top);
            assert(super_fine_height(*super->superDetail,k,c)==float(fine->cells[c].top)-(fine->cells[c].water?.125f:0.f));
        }
    }
    // Four edge samples along a 64-block quadrant side, both land/water.
    for(int qz=0;qz<2;++qz)for(int k=0;k<4;++k){
        auto fine=lookup(0,-4+qz*2+k/2);const auto f=fine->cells[2*(k%2)];
        assert(super_edge_height(*super->superDetail,qz*2+1,1,k)==float(f.top)-(f.water?.125f:0.f));
        auto back=lookup(-1,-4+qz*2+k/2);const auto b=back->cells[1+2*(k%2)];
        assert(super_edge_height(*superEast->superDetail,qz*2,0,k)==float(b.top)-(b.water?.125f:0.f));
    }
    auto missing=children.extract({0,-4});
    assert(!aggregate_super_surface_region(-4,-4,lookup));children.insert(std::move(missing));
    std::cout<<"coarse + super tile globally aligned negative-coordinate seams, underlying exact tops and water PASS\n";
    // Fourth tier has 64 independent columns and eight 16-block seam
    // samples per side of each 128-block quadrant.
    for(int z=-17;z<=17;++z)for(int x=-17;x<=17;++x)
        if(!children.contains({x,z}))children[{x,z}]=sample_surface_tile(x,z,height,material,63,7);
    auto macro=aggregate_super_surface_region(-8,-8,lookup,8),macroEast=aggregate_super_surface_region(0,-8,lookup,8);
    assert(macro&&macroEast&&macro->span==8&&macro->coverage_mask()==~uint64_t{0});
    assert(macro->structures&&macro->structures->columns.size()==2);
    auto mw=*macro;assert(mw.exclude_column(-1,-1)&&mw.exclude_column(-8,-8));
    assert(mw.coverage_mask()==0x7ffffffffffffffeULL&&macro->contains(-1,-1)&&!mw.contains(-1,-1));
    uint64_t qmask=0;
    for(size_t q=0;q<4;++q){const auto b=super_quadrant_mask(8,q);assert(std::popcount(b)==16&&!(qmask&b));qmask|=b;}
    assert(qmask==~uint64_t{0});
    for(int dz=0;dz<8;++dz)for(int dx=0;dx<8;++dx){
        auto fine=lookup(-8+dx,-8+dz);const auto k=super_column(dx,dz,8),q=super_quadrant(dx,dz,8);
        assert(super_quadrant_mask(8,q)&(uint64_t{1}<<k));
        assert(macro->superDetail->columnTop[k]==representative(*fine).top);
        for(size_t c=0;c<4;++c){
            assert(macro->cells[q].top>=fine->cells[c].top);
            assert(super_fine_height(*macro->superDetail,k,c)==float(fine->cells[c].top)-(fine->cells[c].water?.125f:0.f));
        }
    }
    for(int qz=0;qz<2;++qz)for(int k=0;k<8;++k){
        const auto f=lookup(0,-8+qz*4+k/2)->cells[2*(k%2)];
        const auto b=lookup(-1,-8+qz*4+k/2)->cells[1+2*(k%2)];
        assert(super_edge_height(*macro->superDetail,qz*2+1,1,k)==float(f.top)-(f.water?.125f:0.f));
        assert(super_edge_height(*macroEast->superDetail,qz*2,0,k)==float(b.top)-(b.water?.125f:0.f));
    }
    auto macroMissing=children.extract({0,-8});assert(!aggregate_super_surface_region(-8,-8,lookup,8));children.insert(std::move(macroMissing));
    std::cout<<"macro 256x256 exact-child tops, 64-bit masks, independent quadrant coverage and seams PASS\n";

}
