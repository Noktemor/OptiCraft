#include "world/chunks/Orgasm_Far_Horizon.h"
#include "world/structures/Temple_Layout.h"
#include <iostream>
using namespace Chunk_Residency;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed "<<__LINE__<<": "<<#x<<'\n';return 1;}}while(0)
struct Plan{int x=0,y=0,z=0;Temple_Layout layout;};
int main(){
    Plan p;p.x=-3;p.y=70;p.z=-5;
    p.layout.blocks={{0,4,0,Block_Types::Stone},{0,5,0,Block_Types::Stone},
      {1,6,1,Block_Types::Dirt},{1,10,1,Block_Types::Grass},
      {2,6,2,Block_Types::Stone},{2,7,2,Block_Types::Air}};
    auto solid=[](Block_Types t){return t!=Block_Types::Air;};
    auto base=std::make_shared<Far_Settlement_Frame>();
    base->sites=1;base->buildings=2;base->patches.push_back({100,100,101,101,60,75,1,2,61});base->columns.emplace_back(3,3);
    Far_Settlement_Builder builder;
    CHECK(builder.add_landmark(p,base.get(),-100,-100,100,100,32,287,solid));
    // Re-admission is refused atomically, including overlap with a base village.
    CHECK(!builder.add_landmark(p,base.get(),-100,-100,100,100,32,287,solid));
    Plan overlap=p;overlap.x=100;overlap.z=100;
    CHECK(!builder.add_landmark(overlap,base.get(),-100,-100,200,200,32,287,solid));
    auto landmarks=builder.finish(1);
    CHECK(landmarks->buildings==1&&landmarks->patches.size()==2);
    const auto merged=merge_far_landmarks(base,landmarks);
    CHECK(merged->sites==1&&merged->buildings==2&&merged->landmarks==1);
    CHECK(merged->patches.size()==3&&base->patches.size()==1);
    CHECK(std::is_sorted(merged->patches.begin(),merged->patches.end(),[](auto a,auto b){return far_building_key(a)<far_building_key(b);}));
    CHECK(merged->covers(-1,-1)&&merged->covers(3,3));
    // Expected actual footprints and extremes (negative grid alignment).
    const auto& a=merged->patches[0];const auto& b=merged->patches[1];
    CHECK(a.x==-3&&a.z==-5&&a.X==-2&&a.Z==-4&&a.low==75&&a.high==76);
    CHECK(b.x==-2&&b.z==-4&&b.low==76&&b.high==81&&b.roof==uint16_t(Block_Types::Grass));
    std::stop_source cancel;cancel.request_stop();Far_Settlement_Builder stopped;
    CHECK(!stopped.add_landmark(p,nullptr,-100,-100,100,100,32,287,solid,cancel.get_token()));
    CHECK(stopped.finish(0)->patches.empty());
    auto height=[](int,int){return 70;};
    auto material=[](int,int){return uint16_t(Block_Types::Grass);};
    auto detail=[&](int,int,int){return std::pair{70,material(0,0)};};
    auto source=build_far_horizon(0,0,height,material,63,uint16_t(Block_Types::Water),{},detail,nullptr,nullptr,
        [&](int,int,int,std::stop_token)->std::shared_ptr<const Far_Settlement_Frame>{return base;});
    CHECK(source&&source->settlements==base&&!source->landmarksReady);unsigned calls=0;
    auto fetch=[&](const auto& initial,std::stop_token){++calls;return initial==base?merged:initial;};
    auto refined=refine_far_surface(source,0,0,detail,{},nullptr,true,10000,nullptr,fetch);
    CHECK(refined&&refined->landmarksReady&&refined->settlements==merged&&calls==1);
    auto again=refine_far_surface(source,8,0,detail,{},refined,true,10000,nullptr,fetch);
    CHECK(again&&again->settlements==merged&&calls==1);
    auto noTemple=[&](const auto& initial,std::stop_token){++calls;return initial;};
    auto none=refine_far_surface(source,-2,0,detail,{},nullptr,true,10000,nullptr,noTemple);
    CHECK(none&&none->landmarksReady&&none->settlements==base&&calls==2);
    auto none2=refine_far_surface(source,-8,0,detail,{},none,true,10000,nullptr,noTemple);
    CHECK(none2&&none2->settlements==base&&calls==2);
    CHECK(!refine_far_surface(source,0,0,detail,cancel.get_token(),nullptr,true,10000,nullptr,fetch));
    std::cout<<"landmark exact bounds, roof, overlap rejection, full frame and cached nonempty/empty refinement PASS\n";
}
