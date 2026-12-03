#include "world/logic/Logic_Manager.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Copper_Wire_Shape.h"
#include "world/logic/Copper_Automation.h"
#include <algorithm>
#include <map>
#include <tuple>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <sstream>
#include <string>
using Key=std::tuple<int,int,int>;
struct W {
 std::map<Key,std::pair<Block_Types,uint8_t>> m;
 int high=1000;
 void put(int x,int y,int z,Block_Types t,uint8_t meta=0){m[{x,y,z}]={t,meta};}
 Block_Types t(int x,int y,int z)const{auto i=m.find({x,y,z});return i==m.end()?Block_Types::Air:i->second.first;}
 uint8_t me(int x,int y,int z)const{auto i=m.find({x,y,z});return i==m.end()?0:i->second.second;}
 Logic_Manager::World_Access access(){return {[this](int x,int y,int z){return t(x,y,z);},
 [this](int x,int y,int z){return me(x,y,z);},
 [this](int x,int y,int z,Block_Types b,uint8_t d){put(x,y,z,b,d);},
 [this](int x,int y,int z){return x<high;},{},{},{}};}
};
int main(){
  // mounting: new wall wire supported on +X, old meta=0 still floor
  W w; w.put(2,0,0,Block_Types::Stone);w.put(1,-1,0,Block_Types::Stone);
  uint8_t meta=255;auto a=w.access();
  assert(Logic_Manager::placement(Block_Types::Copper_Wire,a,{1,0,0},{2,0,0},0,meta)&&meta==1);
  assert(Logic_Manager::placement(Block_Types::Copper_Wire,a,{1,0,0},{1,-1,0},0,meta)&&meta==0);
  assert(Logic_Manager::support_of({1,0,0},Block_Types::Copper_Wire,1)==glm::ivec3(2,0,0));
  Shape_Box boxes[16];assert(shape_boxes(Block_Shape::Wire,Copper_Wire_Shape::encode_floor(5u,0u),boxes)==1);
  assert(boxes[0].lo.z==0.0f && boxes[0].hi.z==1.0f);
  assert(shape_boxes(Block_Shape::Wire,Copper_Wire_Shape::encode_wall(1u,3u,false),boxes)==3);
  for(int i=0;i<3;++i)for(float v:{boxes[i].lo.x,boxes[i].lo.y,boxes[i].lo.z,boxes[i].hi.x,boxes[i].hi.y,boxes[i].hi.z})assert(v>=0&&v<=1);
  // All six button mounting faces use a 6x4 face and a 2px shaft.
  // When pressed the protrusion shrinks to exactly 1px (meta bit 3).
  for (uint8_t mount = 0; mount < 6; ++mount) {
      Shape_Box up[16], down[16];
      assert(shape_boxes(Block_Shape::Button, mount, up) == 1);
      assert(shape_boxes(Block_Shape::Button, static_cast<uint8_t>(mount | 8u), down) == 1);
      auto extent = [](const Shape_Box& b, int ax) {
          return (ax == 0 ? b.hi.x - b.lo.x : ax == 1 ? b.hi.y - b.lo.y : b.hi.z - b.lo.z);
      };
      const int axis = mount / 2;
      assert(std::abs(extent(up[0], axis) - 2.0f / 16.0f) < 1e-6f);
      assert(std::abs(extent(down[0], axis) - 1.0f / 16.0f) < 1e-6f);
      const int a = (axis + 1) % 3, b = (axis + 2) % 3;
      const float e1 = extent(up[0], a), e2 = extent(up[0], b);
      assert((std::abs(e1-6.0f/16.0f)<1e-6f && std::abs(e2-4.0f/16.0f)<1e-6f) ||
             (std::abs(e2-6.0f/16.0f)<1e-6f && std::abs(e1-4.0f/16.0f)<1e-6f));
      for(float v : {up[0].lo.x, up[0].lo.y, up[0].lo.z,
                     up[0].hi.x, up[0].hi.y, up[0].hi.z}) assert(v >= 0 && v <= 1);
  }
  // lever / wire / two-cell door
  W d;d.put(0,0,0,Block_Types::Lever_On);d.put(1,0,0,Block_Types::Copper_Wire,0);
  d.put(2,0,0,Block_Types::Copper_Wire,0);d.put(3,0,0,Block_Types::Door);
  d.put(3,1,0,Block_Types::Door,8);Logic_Manager logic;
  logic.track({0,0,0});logic.track({1,0,0});logic.track({2,0,0});
  logic.step(d.access()); assert((d.me(3,0,0)&4)!=0 && (d.me(3,1,0)&4)!=0);
  d.put(0,0,0,Block_Types::Lever);logic.step(d.access());assert((d.me(3,0,0)&4)==0);
  // observer sees watched block's type/meta and pulses for one step
  W o;o.put(10,0,0,Block_Types::Observer,1);Logic_Manager obs;obs.track({10,0,0});
  obs.step(o.access());assert(o.me(10,0,0)==1);
  o.put(11,0,0,Block_Types::Stone);obs.step(o.access());assert((o.me(10,0,0)&8)==0);
  obs.step(o.access());assert((o.me(10,0,0)&8)==0);
  obs.step(o.access());assert((o.me(10,0,0)&8)!=0);
  obs.step(o.access());assert((o.me(10,0,0)&8)!=0);
  obs.step(o.access());assert((o.me(10,0,0)&8)==0);
  // piston pushes block; blocked across unloaded chunk, sticky piston retracts
  W p;p.put(20,0,0,Block_Types::Piston,1);p.put(21,0,0,Block_Types::Stone);p.put(20,1,0,Block_Types::Lever_On);
  Logic_Manager mech;mech.track({20,0,0});mech.track({20,1,0});mech.step(p.access());
  assert((p.me(20,0,0)&8)!=0&&p.t(21,0,0)==Block_Types::Piston_Head&&p.t(22,0,0)==Block_Types::Stone);
  p.put(20,1,0,Block_Types::Lever);mech.step(p.access());
  assert(mech.piston_motion({20,0,0})->progress()==.5f);assert(p.me(20,0,0)&8u);mech.step(p.access());
  assert((p.me(20,0,0)&8)==0 && p.t(21,0,0)==Block_Types::Air && p.t(22,0,0)==Block_Types::Stone);
  W q;q.put(30,0,0,Block_Types::Sticky_Piston,1);q.put(31,0,0,Block_Types::Stone);q.put(30,1,0,Block_Types::Lever_On);
  Logic_Manager sm;sm.track({30,0,0});sm.track({30,1,0});sm.step(q.access());
  sm.step(q.access());sm.step(q.access());
  q.put(30,1,0,Block_Types::Lever);sm.step(q.access());
  assert(q.t(31,0,0)==Block_Types::Stone && q.t(32,0,0)==Block_Types::Air);
  W blocked; blocked.high=32; blocked.put(30,0,0,Block_Types::Piston,1);
  blocked.put(31,0,0,Block_Types::Stone);blocked.put(30,1,0,Block_Types::Lever_On);
  Logic_Manager bm;bm.track({30,0,0});bm.track({30,1,0});bm.step(blocked.access());
  assert((blocked.me(30,0,0)&8)==0 && blocked.t(31,0,0)==Block_Types::Stone);
  // Floor-to-wall riser: both signal and shape use the same attachment direction.
  W wall;wall.put(-1,0,0,Block_Types::Lever_On);
  wall.put(0,0,0,Block_Types::Copper_Wire,0);
  wall.put(1,0,0,Block_Types::Copper_Wire,1);
  wall.put(1,1,0,Block_Types::Copper_Wire,1);
  wall.put(1,2,0,Block_Types::Copper_Lamp);
  auto wall_type=[&](glm::ivec3 n){return wall.t(n.x,n.y,n.z);};
  auto wall_meta=[&](glm::ivec3 n){return wall.me(n.x,n.y,n.z);};
  const uint8_t floor_shape=wire_shape_meta(0,{0,0,0},wall_type,wall_meta);
  const uint8_t wall_shape=wire_shape_meta(1,{1,0,0},wall_type,wall_meta);
  assert((Copper_Wire_Shape::decode(floor_shape).arms&2u)!=0u &&
         Copper_Wire_Shape::decode(wall_shape).floor_bridge);
  assert(shape_boxes(Block_Shape::Wire,wall_shape,boxes)>=3);
  Logic_Manager wall_logic;
  for(auto q:{glm::ivec3(-1,0,0),glm::ivec3(0,0,0),glm::ivec3(1,0,0),glm::ivec3(1,1,0),glm::ivec3(1,2,0)})wall_logic.track(q);
  wall_logic.step(wall.access());assert(wall.t(1,2,0)==Block_Types::Copper_Lamp_On);
  // Wall-mounted parallel wires with different supports must not short together.
  W isolated;isolated.put(6,-1,0,Block_Types::Lever_On);
  isolated.put(6,0,0,Block_Types::Copper_Wire,1);
  isolated.put(6,1,0,Block_Types::Copper_Wire,2);
  isolated.put(6,2,0,Block_Types::Copper_Lamp);
  Logic_Manager il;for(int y=-1;y<=2;++y)il.track({6,y,0});il.step(isolated.access());
  assert(isolated.t(6,2,0)==Block_Types::Copper_Lamp);
  // Full-cube copper_logic devices are not support-dependent when blocks beneath break.
  W supports;supports.put(1,1,1,Block_Types::Piston,1);
  supports.put(2,1,1,Block_Types::Observer,1);
  supports.put(3,1,1,Block_Types::Copper_Lamp);
  supports.put(4,1,1,Block_Types::Copper_Wire,0);
  supports.put(5,1,1,Block_Types::Repeater,0);
  auto broken=Logic_Manager::nodes_without_support(supports.access(),{3,0,1});
  for(const auto& pos:broken)assert(pos!=glm::ivec3(3,1,1));
  assert(Logic_Manager::has_support_for(supports.access(),{1,1,1},Block_Types::Piston,1));
  assert(Logic_Manager::has_support_for(supports.access(),{2,1,1},Block_Types::Observer,1));
  assert(Logic_Manager::has_support_for(supports.access(),{3,1,1},Block_Types::Copper_Lamp,0));
  assert(!Logic_Manager::has_support_for(supports.access(),{4,1,1},Block_Types::Copper_Wire,0));
  assert(!Logic_Manager::has_support_for(supports.access(),{5,1,1},Block_Types::Repeater,0));
  // A chain of 15+ dust cells must decay to zero.
  W longline;longline.put(-1,0,0,Block_Types::Lever_On);
  Logic_Manager ll;ll.track({-1,0,0});
  for(int i=0;i<16;++i){longline.put(i,0,0,Block_Types::Copper_Wire);ll.track({i,0,0});}
  longline.put(16,0,0,Block_Types::Copper_Lamp);ll.track({16,0,0});
  ll.step(longline.access()); assert(longline.t(16,0,0)==Block_Types::Copper_Lamp);
  // Limit is 12 movable blocks (Minecraft Java piston rule).
  for(int count:{12,13}){
    W chain;chain.put(100,0,0,Block_Types::Piston,1);
    chain.put(100,1,0,Block_Types::Lever_On);
    for(int x=101;x<101+count;++x)chain.put(x,0,0,Block_Types::Stone);
    Logic_Manager pm;pm.track({100,0,0});pm.track({100,1,0});pm.step(chain.access());
    if(count==12) assert((chain.me(100,0,0)&8)!=0 && chain.t(113,0,0)==Block_Types::Stone);
    else assert((chain.me(100,0,0)&8)==0 && chain.t(101,0,0)==Block_Types::Stone);
  }
  // Exercise the production piston planner and batch path, not a duplicate model.
  const glm::ivec3 dirs[6]={{0,0,-1},{1,0,0},{0,0,1},{-1,0,0},{0,1,0},{0,-1,0}};
  int scenarios=0;
  for(uint8_t face=0;face<6;++face){
    const auto dir=dirs[face];const glm::ivec3 side=dir.x==0?glm::ivec3(1,0,0):glm::ivec3(0,0,1);
    const glm::ivec3 power=-side;const glm::ivec3 base(50,50,50);
    const auto at=[&](W& w,glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
    const auto read=[&](W& w,glm::ivec3 p){return w.t(p.x,p.y,p.z);};
    const auto meta_at=[&](W& w,glm::ivec3 p){return w.me(p.x,p.y,p.z);};
    Shape_Box head[16];assert(shape_boxes(Block_Shape::PistonHead,face,head)==2);
    const int axis=dir.x?0:dir.y?1:2;
    const auto comp=[&](glm::vec3 p){return axis==0?p.x:axis==1?p.y:p.z;};
    assert(std::abs(comp(head[0].hi)-comp(head[0].lo)-.25f)<1e-6f);
    assert((dir.x+dir.y+dir.z)>0?comp(head[0].hi)==1.f:comp(head[0].lo)==0.f);
    for(auto piston:{Block_Types::Piston,Block_Types::Sticky_Piston})for(int mode=0;mode<7;++mode){
      W w;Logic_Manager l;auto a=w.access();int batches=0;
      a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
        ++batches;std::map<Key,bool> seen;
        for(auto e:edits){assert(seen.emplace(Key{e.pos.x,e.pos.y,e.pos.z},true).second);at(w,e.pos,e.type,e.meta);}
      };
      uint8_t placed=255;assert(Logic_Manager::placement(piston,a,base,base-dir,face,placed)&&placed==face);
      at(w,base,piston,face);at(w,base+power,Block_Types::Lever_On);l.track(base);l.track(base+power);
      at(w,base+dir,Block_Types::Slime_Block);at(w,base+dir+side,Block_Types::Stone,37);
      if(mode==1)at(w,base+dir-side*2,Block_Types::Obsidian); // unrelated
      if(mode==2)at(w,base+dir*2+side,Block_Types::Obsidian); // destination blocked
      if(mode==3)at(w,base+dir*2+side,Block_Types::Chest); // block entity in path
      if(mode==4)at(w,base+dir+side*2,Block_Types::Stone); // non-sticky neighbor must stay
      if(mode==5){at(w,base+dir+side,Block_Types::Obsidian);} // adjacent immovable ignored
      if(mode==6){a.piston_clearance=[](const auto&,glm::ivec3){return false;};}
      const auto before=w.m;l.step(a);
      if(mode==2||mode==3||mode==6){assert(w.m==before&&batches==0);++scenarios;continue;}
      assert(batches==1&&read(w,base+dir)==Block_Types::Piston_Head&&meta_at(w,base+dir)==face);
      assert(read(w,base+dir*2)==Block_Types::Slime_Block);
      if(mode==5)assert(read(w,base+dir+side)==Block_Types::Obsidian);
      else {assert(read(w,base+dir*2+side)==Block_Types::Stone&&meta_at(w,base+dir*2+side)==37);assert(read(w,base+dir+side)==Block_Types::Air);}
      if(mode==4)assert(read(w,base+dir+side*2)==Block_Types::Stone);
      l.step(a);assert(batches==1);l.step(a);assert(batches==1);
      at(w,base+power,Block_Types::Lever);l.step(a);assert(batches==2);
      if(piston==Block_Types::Sticky_Piston){assert(read(w,base+dir)==Block_Types::Slime_Block);if(mode!=5)assert(read(w,base+dir+side)==Block_Types::Stone&&meta_at(w,base+dir+side)==37);}
      else assert(read(w,base+dir)==Block_Types::Air&&read(w,base+dir*2)==Block_Types::Slime_Block);
      assert(meta_at(w,base)==face);++scenarios;
    }
    for(int size=1;size<=14;++size){
      W w;Logic_Manager l;at(w,base,Block_Types::Piston,face);at(w,base+power,Block_Types::Lever_On);l.track(base);l.track(base+power);
      for(int i=0;i<size;++i)at(w,base+dir+side*i,Block_Types::Slime_Block);
      const auto before=w.m;l.step(w.access());
      if(size<=12)assert(meta_at(w,base)&8u);else assert(w.m==before);
      ++scenarios;
    }
  }
  // Production short-pulse behavior: 1/2 game ticks leave a real pushed
  // load behind; a >=3 tick pulse pulls it. An empty extension may still
  // pull an already existing block. Test metadata and ordinary pistons too.
  unsigned short_pulse_cases=0;
  for(uint8_t face=0;face<6;++face){
    const auto dir=dirs[face],base=glm::ivec3(50,50,50);
    const glm::ivec3 side=dir.x==0?glm::ivec3(1,0,0):glm::ivec3(0,0,1);
    const auto power=base-side,front=base+dir,dst=base+dir*2;
    for(auto type:{Block_Types::Piston,Block_Types::Sticky_Piston})
      for(int width=1;width<=5;++width)for(bool loaded_extension:{false,true}){
        W w;Logic_Manager l;
        const auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
        const auto read=[&](glm::ivec3 p){return w.t(p.x,p.y,p.z);};
        const auto meta=[&](glm::ivec3 p){return w.me(p.x,p.y,p.z);};
        put(base,type,face);put(power,Block_Types::Lever_On);
        put(loaded_extension?front:dst,Block_Types::Stone,37);
        l.track(base);l.track(power);
        for(int i=0;i<width;++i)l.step(w.access());
        assert(read(front)==Block_Types::Piston_Head&&read(dst)==Block_Types::Stone);
        put(power,Block_Types::Lever);l.step(w.access());l.step(w.access());
        const bool pulls=type==Block_Types::Sticky_Piston&&(!loaded_extension||width>=3);
        assert(meta(base)==face);
        assert(read(front)==(pulls?Block_Types::Stone:Block_Types::Air));
        assert(read(dst)==(pulls?Block_Types::Air:Block_Types::Stone));
        assert(meta(pulls?front:dst)==37);
        ++short_pulse_cases;
      }
    // Two successive short pulses: push and leave a connected slime load,
    // then extend into air and retrieve it without losing side metadata.
    W w;Logic_Manager l;
    auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
    auto read=[&](glm::ivec3 p){return w.t(p.x,p.y,p.z);};
    put(base,Block_Types::Sticky_Piston,face);put(power,Block_Types::Lever_On);
    put(front,Block_Types::Slime_Block);put(front+side,Block_Types::Stone,37);
    l.track(base);l.track(power);
    for(int pulse=0;pulse<2;++pulse){
      put(power,Block_Types::Lever_On);l.step(w.access());l.step(w.access());
      put(power,Block_Types::Lever);l.step(w.access());l.step(w.access());l.step(w.access());
      assert(read(pulse?front:dst)==Block_Types::Slime_Block);
      auto stone=(pulse?front:dst)+side;
      assert(read(stone)==Block_Types::Stone&&w.me(stone.x,stone.y,stone.z)==37);
    }
    ++short_pulse_cases;
  }
  printf("sticky short pulses: %u scenarios (1-5 game ticks, six faces, air/load, alternating slime)\n",short_pulse_cases);
  // A fragile logic component is destroyed only in the actual extension
  // path, with a drop after commit. Side adhesion, sticky pull and a rejected
  // multi-branch plan must not destroy it.
  unsigned fragile_cases=0;
  for(uint8_t face=0;face<6;++face){
    const auto dir=dirs[face],base=glm::ivec3(50,50,50);
    const glm::ivec3 side=dir.x==0?glm::ivec3(1,0,0):glm::ivec3(0,0,1);
    const auto power=base-side,front=base+dir,dst=base+dir*2;
    for(auto component:{Block_Types::Copper_Wire,Block_Types::Lever,Block_Types::Button,
                        Block_Types::Signal_Clamp,Block_Types::Signal_Clamp_Off,
                        Block_Types::Repeater,Block_Types::Copper_Meter})
      for(int mode=0;mode<5;++mode){
        // An active clamp two cells above the piston can itself supply QC.
        if(mode==3&&face==4&&component==Block_Types::Signal_Clamp)continue;
        W w;Logic_Manager l;auto a=w.access();unsigned drops=0,batches=0;
        auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
        auto read=[&](glm::ivec3 p){return w.t(p.x,p.y,p.z);};
        const auto target=mode==0?front:mode==2?front+side:dst;
        put(base,Block_Types::Sticky_Piston,face);put(power,Block_Types::Lever_On);
        put(target,component,37);
        if(mode==1||mode==2||mode==4)put(front,Block_Types::Slime_Block);
        if(mode==4){put(front+side,Block_Types::Stone);put(dst+side,Block_Types::Obsidian);}
        a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          ++batches;for(const auto& e:edits)put(e.pos,e.type,e.meta);
        };
        a.piston_drop=[&](const Logic_Manager::Block_Edit& e){
          assert(batches==1&&e.pos==target&&e.type==component&&e.meta==37&&read(target)!=component);++drops;
        };
        l.track(base);l.track(power);l.step(a);
        if(mode==4){assert(batches==0&&drops==0&&read(target)==component);}
        else if(mode==0||mode==1){assert(batches==1&&drops==1&&read(target)!=component);}
        else {assert(batches==1&&drops==0&&read(target)==component);}
        // For an air extension followed by a normal sticky retraction, the
        // fragile cell at distance two is neither pulled nor destroyed.
        if(mode==3){l.step(a);l.step(a);put(power,Block_Types::Lever);l.step(a);
          assert(batches==2&&drops==0&&read(target)==component&&read(front)==Block_Types::Air);}
        ++fragile_cases;
      }
  }
  printf("fragile copper components: %u scenarios (six faces, path, adhesion, pull, blocked plan)\n",fragile_cases);
  // A second piston must not capture a load already in motion, even if its
  // final cell is visible in the committed occupancy map. Test all 6 faces.
  unsigned motion_cases=0;
  for(uint8_t face=0;face<6;++face){
    const auto dir=dirs[face];
    const auto base=glm::ivec3(50,50,50),dst=base+dir*2;
    const uint8_t cross_face=dir.x==0?1:2;
    const auto cross=dirs[cross_face];
    const auto second=dst-cross;
    const auto power1=base-dir,power2=second-cross;
    W w;Logic_Manager l;auto a=w.access();
    auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
    auto read=[&](glm::ivec3 p){return w.t(p.x,p.y,p.z);};
    put(base,Block_Types::Piston,face);put(base+dir,Block_Types::Stone,37);
    put(power1,Block_Types::Lever_On);put(second,Block_Types::Piston,cross_face);
    put(power2,Block_Types::Lever);for(auto p:{base,power1,second,power2})l.track(p);
    l.step(a);
    auto state=l.piston_motion(base);assert(state&&state->extending&&state->direction==dir&&state->remaining==2);
    assert(state->sources.size()==2&&state->sources[0].pos==base+dir&&state->sources[0].meta==37);
    assert(state->progress()==0.f&&read(dst)==Block_Types::Stone);
    put(power2,Block_Types::Lever_On);l.step(a);
    assert(l.piston_motion(base)&&l.piston_motion(base)->progress()==.5f);
    assert(!l.piston_motion(second)&&read(dst)==Block_Types::Stone);
    l.step(a);assert(!l.piston_motion(base)&&l.piston_motion(second));
    assert(read(dst)==Block_Types::Piston_Head&&read(dst+cross)==Block_Types::Stone);
    assert(w.me((dst+cross).x,(dst+cross).y,(dst+cross).z)==37);
    l.step(a);l.step(a);assert(l.moving_piston_count()==0);++motion_cases;
  }
  // Independent movements may be active concurrently; unloading and reset
  // release transient reservations without requiring any chunk generation.
  {
    W w;Logic_Manager l;for(int x:{0,10}){
      w.put(x,0,0,Block_Types::Piston,1);w.put(x,1,0,Block_Types::Lever_On);
      l.track({x,0,0});l.track({x,1,0});
    }
    l.step(w.access());assert(l.moving_piston_count()==2);
    w.high=0;l.step(w.access());l.step(w.access());assert(l.moving_piston_count()==0);
    w.high=100;w.put(0,1,0,Block_Types::Lever);l.step(w.access());
    assert(l.piston_motion({0,0,0})&&!l.piston_motion({0,0,0})->extending);
    l=Logic_Manager{};assert(l.moving_piston_count()==0);++motion_cases;
  }
  printf("piston motion reservations: %u scenarios (six faces, conflicts, independent moves, unloading, reset)\n",motion_cases);
  // A moved observer must be registered at its destination, including new vertical directions.
  W moving;Logic_Manager ml;moving.put(0,0,0,Block_Types::Piston,1);moving.put(0,1,0,Block_Types::Lever_On);
  moving.put(1,0,0,Block_Types::Observer,4);ml.track({0,0,0});ml.track({0,1,0});ml.track({1,0,0});ml.step(moving.access());
  assert(moving.t(2,0,0)==Block_Types::Observer&&moving.me(2,0,0)==4);ml.step(moving.access());
  moving.put(2,1,0,Block_Types::Stone);ml.step(moving.access());ml.step(moving.access());ml.step(moving.access());assert(moving.me(2,0,0)&8u);++scenarios;
  // All four delays and eight input widths: verify exact rise time and
  // minimum pulse width using the production scheduler, not an emulation.
  unsigned pulse_cases=0;
  for(int delay=1;delay<=4;++delay)for(int width=1;width<=8;++width){
      W scene;Logic_Manager l;scene.put(0,0,0,Block_Types::Lever_On);
      scene.put(1,0,0,Block_Types::Repeater,static_cast<uint8_t>(1|((delay-1)<<2)));
      scene.put(2,0,0,Block_Types::Copper_Lamp);
      for(int x=0;x<3;++x)l.track({x,0,0});
      const int rise=2*delay,fall=std::max(width,rise)+2*delay;
      for(int tick=0;tick<=fall+2;++tick){
          if(tick==width)scene.put(0,0,0,Block_Types::Lever);
          l.step(scene.access());
          const bool high=tick>=rise&&tick<fall;
          assert((scene.t(1,0,0)==Block_Types::Repeater_On)==high);
          assert((scene.t(2,0,0)==Block_Types::Copper_Lamp_On)==high);
      }
      ++pulse_cases;
  }
  // A weakly powered stone activates a lamp but must not re-seed a dust line.
  // Strong attachment power does re-seed it. Test all six lever mounting faces.
  unsigned strong_cases=0;
  const glm::ivec3 mount_dirs[6]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  for(int face=0;face<6;++face){
      const auto d=mount_dirs[face];const glm::ivec3 side=d.x?glm::ivec3(0,0,1):glm::ivec3(1,0,0);
      for(int strong=0;strong<=1;++strong){
          W scene;Logic_Manager l;const auto source=-d,wire=side, lamp=side*2;
          const uint8_t m=static_cast<uint8_t>(strong?face:(face^1));
          scene.put(0,0,0,Block_Types::Stone);
          scene.put(source.x,source.y,source.z,Block_Types::Lever_On,m);
          scene.put(wire.x,wire.y,wire.z,Block_Types::Copper_Wire);
          scene.put(lamp.x,lamp.y,lamp.z,Block_Types::Copper_Lamp);
          l.track(source);l.track(wire);l.track(lamp);l.step(scene.access());
          assert((scene.t(lamp.x,lamp.y,lamp.z)==Block_Types::Copper_Lamp_On)==bool(strong));++strong_cases;
      }
  }
  W weak;Logic_Manager wl;weak.put(0,0,0,Block_Types::Stone);weak.put(0,1,0,Block_Types::Copper_Wire);weak.put(-1,1,0,Block_Types::Lever_On);
  weak.put(1,0,0,Block_Types::Copper_Lamp);weak.put(0,0,1,Block_Types::Copper_Wire);weak.put(0,0,2,Block_Types::Copper_Lamp);
  // Полный блок над нижней линией запрещает неявное соединение по ступени.
  weak.put(0,1,1,Block_Types::Stone);
  for(auto p:{glm::ivec3(0,1,0),glm::ivec3(-1,1,0),glm::ivec3(1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,2)})wl.track(p);
  wl.step(weak.access());assert(weak.t(1,0,0)==Block_Types::Copper_Lamp_On&&weak.t(0,0,2)==Block_Types::Copper_Lamp);
  // QC electrical condition + sampled adjacent update latch.
  unsigned qc_cases=0;
  for(auto t:{Block_Types::Piston,Block_Types::Sticky_Piston,Block_Types::Copper_Dispenser,Block_Types::Copper_Dropper})for(auto side:{glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1),glm::ivec3(0,1,0)}){
      W scene;Logic_Manager l;scene.put(0,0,0,t,1);const auto src=side+glm::ivec3(0,1,0);
      scene.put(src.x,src.y,src.z,Block_Types::Lever_On,0);l.track({0,0,0});l.track(src);
      l.step(scene.access());assert(scene.me(0,0,0)&8u);
      scene.put(src.x,src.y,src.z,Block_Types::Lever);l.step(scene.access());assert(scene.me(0,0,0)&8u);
      scene.put(0,-1,0,Block_Types::Stone);l.step(scene.access());assert(!(scene.me(0,0,0)&8u));++qc_cases;
      scene.put(src.x,src.y,src.z,Block_Types::Lever_On);l.step(scene.access());assert(!(scene.me(0,0,0)&8u));
      scene.put(0,-1,0,Block_Types::Air);l.step(scene.access());l.step(scene.access());assert(scene.me(0,0,0)&8u);
  }
  // HUD reads the exact production solver result (including measured zero).
  W display;Logic_Manager display_logic;
  display.put(-1,0,0,Block_Types::Lever_On);display_logic.track({-1,0,0});
  for(int i=0;i<16;++i){display.put(i,0,0,Block_Types::Copper_Wire);display_logic.track({i,0,0});}
  assert(!display_logic.wire_signal({0,0,0}));
  display_logic.step(display.access());
  for(int i=0;i<16;++i)assert(display_logic.wire_signal({i,0,0})==15-i);
  display.put(-1,0,0,Block_Types::Lever);display_logic.step(display.access());
  for(int i=0;i<16;++i)assert(display_logic.wire_signal({i,0,0})==0);
  display.put(0,0,0,Block_Types::Air);display_logic.step(display.access());
  assert(!display_logic.wire_signal({0,0,0}));
  display.high=8;display_logic.step(display.access());
  assert(!display_logic.wire_signal({8,0,0})&&display_logic.wire_signal({7,0,0})==0);
  display_logic=Logic_Manager{};assert(!display_logic.wire_signal({7,0,0}));
  // Transient adjacent changes with identical final state must wake a BUD.
  // Test all QC positions, four device types, both power edges, unrelated updates,
  // duplicate notifications and the absence of subsequent spurious wakeups.
  unsigned event_cases=0;
  for(auto t:{Block_Types::Piston,Block_Types::Sticky_Piston,Block_Types::Copper_Dispenser,Block_Types::Copper_Dropper})for(auto side:{glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1),glm::ivec3(0,1,0)}){
      W scene;Logic_Manager l;scene.put(0,0,0,t,1);const auto src=side+glm::ivec3(0,1,0);
      scene.put(src.x,src.y,src.z,Block_Types::Lever);l.track({0,0,0});l.track(src);
      l.step(scene.access());assert(!(scene.me(0,0,0)&8u));
      scene.put(src.x,src.y,src.z,Block_Types::Lever_On);l.notify_block_changed(src);
      l.notify_block_changed({20,0,0});l.step(scene.access());assert(!(scene.me(0,0,0)&8u));
      scene.put(0,-1,0,Block_Types::Stone);l.notify_block_changed({0,-1,0});
      scene.put(0,-1,0,Block_Types::Air);l.notify_block_changed({0,-1,0});
      l.step(scene.access());assert(scene.me(0,0,0)&8u);++event_cases;
      scene.put(src.x,src.y,src.z,Block_Types::Lever);l.notify_block_changed(src);
      l.step(scene.access());assert(scene.me(0,0,0)&8u); // no stale self notification
      scene.put(0,-1,0,Block_Types::Stone);l.notify_block_changed({0,-1,0});
      scene.put(0,-1,0,Block_Types::Air);l.notify_block_changed({0,-1,0});
      l.step(scene.access());assert(!(scene.me(0,0,0)&8u));++event_cases;
  }
  printf("signal HUD: 16 levels, power removal, unloaded/removed wire, world reset; %u explicit BUD edge cases\n",event_cases);
  // Discovery can be split into bounded slices without losing nodes in a fixed cube.
  W discovery;Logic_Manager whole,sliced;
  for(int y=-12;y<=12;++y)discovery.put(0,y,0,Block_Types::Lever);
  unsigned reads=0,peak=0;auto da=discovery.access();
  da.loaded=[&](int,int,int){++reads;return true;};
  whole.discover(da,{0,0,0},12);assert(reads==15625&&whole.tracked_count()==25);
  unsigned total=0;
  for(int y=-12;y<=12;y+=2){reads=0;sliced.discover_slice(da,{0,0,0},12,y,y+1);peak=std::max(peak,reads);total+=reads;}
  assert(total==15625&&peak==1250&&sliced.tracked_count()==whole.tracked_count());
  printf("discovery: %u cells total, %u maximum per slice\n",total,peak);
  // Observer detects a wire level edge without a block ID/meta change.
  W watch;Logic_Manager watch_logic;watch.put(0,0,0,Block_Types::Observer,1);watch.put(1,0,0,Block_Types::Copper_Wire);watch.put(2,0,0,Block_Types::Lever);
  for(int x=0;x<3;++x)watch_logic.track({x,0,0});watch_logic.step(watch.access());
  watch.put(2,0,0,Block_Types::Lever_On);watch_logic.step(watch.access());assert(!(watch.me(0,0,0)&8u));
  watch_logic.step(watch.access());assert(!(watch.me(0,0,0)&8u));watch_logic.step(watch.access());assert(watch.me(0,0,0)&8u);
  watch_logic.step(watch.access());assert(watch.me(0,0,0)&8u);watch_logic.step(watch.access());assert(!(watch.me(0,0,0)&8u));
  // Explicit observed-face edit must produce one pulse even when the block
  // returns to its old value before the next tick. Non-watched faces and
  // notifications during the pending/active pulse do not generate another.
  unsigned transient_cases=0;
  for(uint8_t face=0;face<6;++face){
      W w;Logic_Manager l;const glm::ivec3 p{0,0,0};
      const auto d=Copper_Automation::direction(face);const auto q=p+d;
      w.put(0,0,0,Block_Types::Observer,face);l.track(p);l.step(w.access());
      l.notify_block_changed(p-d);l.step(w.access());l.step(w.access());l.step(w.access());
      assert(!(w.me(0,0,0)&8u));
      w.put(q.x,q.y,q.z,Block_Types::Stone);l.notify_block_changed(q);
      w.put(q.x,q.y,q.z,Block_Types::Air);l.notify_block_changed(q);
      l.step(w.access());assert(!(w.me(0,0,0)&8u));
      l.notify_block_changed(q);l.step(w.access());assert(!(w.me(0,0,0)&8u));
      l.step(w.access());assert(w.me(0,0,0)&8u);
      l.notify_block_changed(q);l.step(w.access());assert(w.me(0,0,0)&8u);
      l.step(w.access());assert(!(w.me(0,0,0)&8u));
      for(int i=0;i<5;++i){l.step(w.access());assert(!(w.me(0,0,0)&8u));}
      ++transient_cases;
  }
  // Visual selection is deterministic and keeps the closest active wires;
  // zero power, unloaded cells and untracked cells are never visualized.
  W visual;Logic_Manager vis;
  visual.put(-1,0,0,Block_Types::Lever_On);vis.track({-1,0,0});
  for(int x=0;x<16;++x){visual.put(x,0,0,Block_Types::Copper_Wire);vis.track({x,0,0});}
  vis.step(visual.access());
  unsigned query_cases=0;
  for(int center=-2;center<18;++center)for(int radius=1;radius<6;++radius)for(unsigned budget=0;budget<6;++budget){
      std::vector<std::pair<int,int>> expected;
      for(int x=0;x<15;++x)if(std::abs(x-center)<=radius)expected.push_back({std::abs(x-center),x});
      std::sort(expected.begin(),expected.end());if(expected.size()>budget)expected.resize(budget);
      const auto actual=vis.nearby_powered_wires({center,0,0},radius,budget);
      assert(actual.size()==expected.size());
      for(size_t i=0;i<actual.size();++i){assert(actual[i].pos==glm::ivec3(expected[i].second,0,0));assert(actual[i].level==15-expected[i].second);}
      ++query_cases;
  }
  visual.put(-1,0,0,Block_Types::Lever);vis.step(visual.access());assert(vis.nearby_powered_wires({0,0,0},32,256).empty());
  // Перемещаемый камень не становится проводником до завершения двух тиков
  // движения: физические блоки уже записаны, но электрически не активны.
  W final_topology;Logic_Manager fl;
  final_topology.put(0,0,0,Block_Types::Piston,1);final_topology.put(0,1,0,Block_Types::Lever_On);
  final_topology.put(1,0,0,Block_Types::Stone);final_topology.put(2,1,0,Block_Types::Lever_On,3);
  final_topology.put(3,0,0,Block_Types::Copper_Wire);
  for(auto p:{glm::ivec3(0,0,0),glm::ivec3(0,1,0),glm::ivec3(2,1,0),glm::ivec3(3,0,0)})fl.track(p);
  fl.step(final_topology.access());
  assert(final_topology.t(2,0,0)==Block_Types::Stone);
  assert(fl.is_moving_piston_block({2,0,0}) && fl.wire_signal({3,0,0})==0);
  fl.step(final_topology.access());
  assert(fl.is_moving_piston_block({2,0,0}) && fl.wire_signal({3,0,0})==0);
  fl.step(final_topology.access());
  assert(!fl.is_moving_piston_block({2,0,0}) && fl.wire_signal({3,0,0})==15);
  // Adjacent repeaters must sum their delays, in both coordinate orders.
  unsigned cascade_cases=0;
  for(int sign:{-1,1})for(int a=1;a<=4;++a)for(int b=1;b<=4;++b){
      W w;Logic_Manager l;const uint8_t facing=sign==1?1:3;
      w.put(0,0,0,Block_Types::Lever_On);
      w.put(sign,0,0,Block_Types::Repeater,uint8_t(facing|((a-1)<<2)));
      w.put(sign*2,0,0,Block_Types::Repeater,uint8_t(facing|((b-1)<<2)));
      for(int j=0;j<3;++j)l.track({j*sign,0,0});
      for(int t=0;t<=20+2*a+2*b;++t){
          if(t==20)w.put(0,0,0,Block_Types::Lever);
          l.step(w.access());
          assert((w.t(sign,0,0)==Block_Types::Repeater_On)==(t>=2*a&&t<20+2*a));
          assert((w.t(sign*2,0,0)==Block_Types::Repeater_On)==(t>=2*a+2*b&&t<20+2*a+2*b));
      }
      ++cascade_cases;
  }
  // Three-stage cascades: exact cumulative delays across a restart between
  // edge appointments. These verify both mirrored spatial traversal orders.
  unsigned triple_cascade_cases=0;
  for(int sign:{-1,1})for(int a=1;a<=4;++a)for(int b=1;b<=4;++b)
  for(int c=1;c<=4;++c)for(bool restarted:{false,true}){
      W w;Logic_Manager l;const uint8_t facing=sign==1?1:3;
      w.put(0,0,0,Block_Types::Lever_On);
      const int delays[3]={a,b,c};
      for(int j=1;j<=3;++j){
          const int x=j*sign;
          w.put(x,0,0,Block_Types::Repeater,uint8_t(facing|((delays[j-1]-1)<<2)));
          l.track({x,0,0});
      }
      l.track({0,0,0});
      for(int tick=0;tick<45;++tick){
          if(tick==20){w.put(0,0,0,Block_Types::Lever);l.notify_block_changed({0,0,0});}
          if(restarted && (tick==1 || tick==21)){
              std::ostringstream snapshot; l.save(snapshot);
              Logic_Manager reloaded;std::istringstream data(snapshot.str());
              assert(reloaded.load(data));l=std::move(reloaded);
          }
          l.step(w.access());
          int delay=0;
          for(int j=1;j<=3;++j){
              delay+=2*delays[j-1];
              assert((w.t(j*sign,0,0)==Block_Types::Repeater_On)==
                     (tick>=delay && tick<20+delay));
          }
      }
      ++triple_cascade_cases;
  }
  printf("three-stage repeater cascades: %u mirrored/restart scenarios\n",triple_cascade_cases);
  // Cascades of analog meters, with and without a wire between stages.
  // Check both coordinate orders, all analog levels, and both edges.
  unsigned meter_cascades=0;
  for(int sign:{-1,1})for(int spacing:{1,2})for(int level=1;level<=15;++level){
      W w;Logic_Manager l;const uint8_t facing=sign==1?1:3;
      w.put(0,0,0,Block_Types::Copper_Daylight,uint8_t(level));
      l.track({0,0,0});
      for(int j=0;j<4;++j){const int x=sign*(1+j*spacing);w.put(x,0,0,Block_Types::Copper_Meter,facing);l.track({x,0,0});
          if(spacing==2&&j<3){w.put(x+sign,0,0,Block_Types::Copper_Wire);l.track({x+sign,0,0});}}
      for(int tick=0;tick<=20;++tick){
          if(tick==11)w.put(0,0,0,Block_Types::Copper_Daylight,0);
          l.step(w.access());
          for(int j=0;j<4;++j){const int delay=2*(j+1);assert((w.me(sign*(1+j*spacing),0,0)>>4)==(tick>=delay&&tick<11+delay?level:0));}
      }
      ++meter_cascades;
  }
  // A feed-through rise with priority -3 must prevent a due fall (-2)
  // in the downstream repeater, independent of coordinate traversal.
  unsigned conflict_cases=0;
  for(int sign:{-1,1})for(bool meter:{false,true}){
      W w;Logic_Manager l;const uint8_t facing=sign==1?1:3;
      w.put(0,0,0,Block_Types::Lever_On);
      w.put(sign,0,0,Block_Types::Repeater,facing);
      w.put(2*sign,0,0,meter?Block_Types::Copper_Meter:Block_Types::Repeater_On,uint8_t(facing|(meter?240:0)));
      for(int j=0;j<3;++j)l.track({j*sign,0,0});
      int glitches=0;auto world=w.access();auto writer=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t meta){if(x==2*sign&&(t==Block_Types::Repeater||(meter&&t==Block_Types::Copper_Meter&&(meta>>4)==0)))++glitches;writer(x,y,z,t,meta);};
      for(int t=0;t<5;++t){l.step(world);assert(meter?(w.me(2*sign,0,0)>>4)==15:w.t(2*sign,0,0)==Block_Types::Repeater_On);}
      assert(glitches==0);++conflict_cases;
  }
  // Due repeater changes wire power before a due comparator reads it.
  // A stale wire snapshot would create a spurious low pulse.
  for(int sign:{-1,1}){
      W w;Logic_Manager l;const uint8_t facing=sign==1?1:3;
      w.put(0,0,0,Block_Types::Lever_On);
      w.put(sign,0,0,Block_Types::Repeater,facing);
      w.put(2*sign,0,0,Block_Types::Copper_Wire);
      w.put(3*sign,0,0,Block_Types::Copper_Meter,uint8_t(facing|240));
      for(int j=0;j<4;++j)l.track({j*sign,0,0});
      for(int t=0;t<5;++t){l.step(w.access());assert((w.me(3*sign,0,0)>>4)==15);}
      assert(l.wire_signal({2*sign,0,0})==15);++conflict_cases;
  }
  // FIFO of same-priority events: the earlier 4-tick appointment fires
  // before a 2-tick appointment due on the same tick, in either X order.
  for(int sign:{-1,1}){
      W w;Logic_Manager l;
      for(int x:{0,10*sign}){w.put(x-1,0,0,x==0?Block_Types::Lever_On:Block_Types::Lever);w.put(x,0,0,Block_Types::Repeater,uint8_t(1|(x==0?4:0)));l.track({x-1,0,0});l.track({x,0,0});}
      std::vector<int> order;auto world=w.access();auto writer=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){if(t==Block_Types::Repeater_On)order.push_back(x);writer(x,y,z,t,m);};
      for(int t=0;t<=4;++t){if(t==2)w.put(10*sign-1,0,0,Block_Types::Lever_On);l.step(world);}
      assert((order==std::vector<int>{0,10*sign}));++conflict_cases;
  }
  // Restart at every tick of a running circuit, including button release,
  // both observer phases, diode priorities, a latched actuator and moving piston.
  auto snapshot=[](const Logic_Manager& l){std::ostringstream out;l.save(out);return out.str();};
  auto restore=[&](Logic_Manager& l){auto data=snapshot(l);std::istringstream in(data);Logic_Manager fresh;assert(fresh.load(in));assert(snapshot(fresh)==data);l=std::move(fresh);};
  unsigned restart_cases=0;
  for(int cut=0;cut<25;++cut){
      W live,restored;Logic_Manager a,b;
      auto seed=[](W& w,Logic_Manager& l){
          w.put(0,0,0,Block_Types::Button);w.put(1,0,0,Block_Types::Repeater,5);
          w.put(2,0,0,Block_Types::Copper_Meter,1);w.put(3,0,0,Block_Types::Copper_Dispenser,1);
          w.put(20,0,0,Block_Types::Observer,1);w.put(19,0,0,Block_Types::Copper_Dropper,3);
          w.put(40,0,0,Block_Types::Sticky_Piston,1);w.put(41,0,0,Block_Types::Stone,37);w.put(40,1,0,Block_Types::Lever);
          for(auto p:{glm::ivec3(0,0,0),{1,0,0},{2,0,0},{3,0,0},{20,0,0},{19,0,0},{40,0,0},{40,1,0}})l.track(p);
          assert(l.interact(w.access(),{0,0,0}));
      };
      seed(live,a);seed(restored,b);
      std::vector<std::pair<int,int>> fired_a,fired_b;int tick=0;
      auto wa=live.access(),wb=restored.access();
      wa.fire_actuator=[&](glm::ivec3 p,Block_Types,uint8_t){fired_a.emplace_back(tick,p.x);};
      wb.fire_actuator=[&](glm::ivec3 p,Block_Types,uint8_t){fired_b.emplace_back(tick,p.x);};
      auto input=[&](W& w,Logic_Manager& l){
          if(tick==1){w.put(21,0,0,Block_Types::Stone);l.notify_block_changed({21,0,0});w.put(21,0,0,Block_Types::Air);l.notify_block_changed({21,0,0});}
          if(tick==2||tick==9)w.put(40,1,0,Block_Types::Lever_On);
          if(tick==3||tick==14)w.put(40,1,0,Block_Types::Lever);
      };
      for(tick=0;tick<35;++tick){input(live,a);input(restored,b);if(tick==cut)restore(b);
          a.step(wa);b.step(wb);assert(live.m==restored.m);assert(fired_a==fired_b);assert(snapshot(a)==snapshot(b));}
      assert(fired_a.size()==2);assert(live.t(0,0,0)==Block_Types::Button);++restart_cases;
  }
  // A restored reservation and pending timers must survive initial streaming.
  // No block reads/writes to unloaded cells, no replay of committed piston edits.
  {
      W w;Logic_Manager l;w.put(0,0,0,Block_Types::Sticky_Piston,1);w.put(1,0,0,Block_Types::Stone,37);w.put(0,1,0,Block_Types::Lever_On);
      w.put(10,0,0,Block_Types::Button);for(auto p:{glm::ivec3(0,0,0),{0,1,0},{10,0,0}})l.track(p);
      assert(l.interact(w.access(),{10,0,0}));l.step(w.access());restore(l);
      w.high=0;auto unloaded=w.access();unloaded.write=[](int,int,int,Block_Types,uint8_t){assert(false);};
      for(int t=0;t<25;++t)l.step(unloaded);
      assert(l.piston_motion({0,0,0})->remaining==2);assert(w.t(10,0,0)==Block_Types::Button_Pressed);
      w.high=1000;w.put(0,1,0,Block_Types::Lever);l.step(w.access());l.step(w.access());
      assert(w.t(2,0,0)==Block_Types::Stone&&w.me(2,0,0)==37&&w.t(1,0,0)==Block_Types::Air);
      for(int t=0;t<17;++t)l.step(w.access());
      assert(w.t(10,0,0)==Block_Types::Button);++restart_cases;
  }
  // QC-only power is not a neighbor notification, even after restart.
  {
      W w;Logic_Manager l;w.put(0,0,0,Block_Types::Copper_Dispenser,1);w.put(0,2,0,Block_Types::Lever);l.track({0,0,0});l.track({0,2,0});l.step(w.access());
      w.put(0,2,0,Block_Types::Lever_On);restore(l);l.step(w.access());assert(!(w.me(0,0,0)&8u));
      l.notify_block_changed({0,-1,0});restore(l);l.step(w.access());assert(w.me(0,0,0)&8u);++restart_cases;
  }
  // Preserve scheduling sequence, not coordinate order, over reload.
  for(int sign:{-1,1})for(int cut=1;cut<=4;++cut){
      W w;Logic_Manager l;
      for(int x:{0,10*sign}){w.put(x-1,0,0,x==0?Block_Types::Lever_On:Block_Types::Lever);w.put(x,0,0,Block_Types::Repeater,uint8_t(1|(x==0?4:0)));l.track({x-1,0,0});l.track({x,0,0});}
      std::vector<int> order;auto world=w.access();auto writer=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){if(t==Block_Types::Repeater_On)order.push_back(x);writer(x,y,z,t,m);};
      for(int tick=0;tick<=4;++tick){if(tick==2)w.put(10*sign-1,0,0,Block_Types::Lever_On);if(tick==cut)restore(l);l.step(world);}
      assert((order==std::vector<int>{0,10*sign}));++restart_cases;
  }
  // Invalid/missing piston base: release reservation without issuing edits.
  {
      W w;Logic_Manager l;w.put(0,0,0,Block_Types::Piston,1);w.put(0,1,0,Block_Types::Lever_On);l.track({0,0,0});l.track({0,1,0});l.step(w.access());restore(l);
      w.put(0,0,0,Block_Types::Air);auto world=w.access();world.write=[](int,int,int,Block_Types,uint8_t){assert(false);};l.step(world);assert(l.moving_piston_count()==0);++restart_cases;
  }
  // Conflicting pistons must act in NC-arrival order, not sorted coordinates.
  // This order must survive a world restart between notification and execution.
  unsigned wake_order_cases=0;
  for(bool right_first:{false,true})for(bool restarted:{false,true})for(bool duplicate:{false,true}){
      W w;Logic_Manager l;
      w.put(0,0,0,Block_Types::Piston,1);w.put(1,0,0,Block_Types::Stone);
      w.put(3,0,0,Block_Types::Piston,3);
      w.put(0,1,0,Block_Types::Lever);w.put(3,1,0,Block_Types::Lever);
      for(const auto& p:{glm::ivec3(0,0,0),{3,0,0},{0,1,0},{3,1,0}})l.track(p);
      l.step(w.access()); // establish sampled neighbor snapshots
      w.put(0,1,0,Block_Types::Lever_On);
      w.put(3,1,0,Block_Types::Lever_On);
      l.notify_block_changed({right_first?3:0,1,0});
      l.notify_block_changed({right_first?0:3,1,0});
      if(duplicate)l.notify_block_changed({right_first?3:0,1,0}); // first notification remains authoritative
      if(restarted)restore(l);
      l.step(w.access());
      assert(bool(w.me(3,0,0)&8u)==right_first);
      assert(bool(w.me(0,0,0)&8u)!=right_first);
      assert(w.t(2,0,0)==(right_first?Block_Types::Piston_Head:Block_Types::Stone));
      ++wake_order_cases;
  }
  // Порядок обычного NC: запад, восток, вниз, вверх, север, юг (не координатный,
  // и не специальный ориентированный обход проводов).
  unsigned direction_order_cases=0;
  for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 directions[6]={{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
      for(const auto& d:directions){w.put(d.x,d.y,d.z,Block_Types::Piston,1);l.track(d);}
      l.step(w.access()); // initialize BUD snapshots
      l.notify_block_changed({0,0,0});
      if(restarted)restore(l);
      std::istringstream input(snapshot(l));std::string line;
      std::map<Key,uint64_t> wakes;
      while(std::getline(input,line)){
          std::istringstream entry(line);char type;int x,y,z;uint64_t sequence;
          if((entry>>type>>x>>y>>z>>sequence)&&type=='W')wakes[{x,y,z}]=sequence;
      }
      assert(wakes.size()==6);
      uint64_t last=0;bool first=true;
      for(const auto& d:directions){
          const auto sequence=wakes.at({d.x,d.y,d.z});
          if(!first)assert(last<sequence);
          first=false;last=sequence;
      }
      l.step(w.access()); // these events are consumed, not duplicated
      assert(snapshot(l).find("\nW ")==std::string::npos);
      ++direction_order_cases;
  }
  // Repeated NC deliveries are a lossless ordered journal even when the
  // legacy fast wake index coalesces them. Verify save/load and retirement.
  unsigned delivery_cases=0;
  for(bool restarted:{false,true})for(int repeats:{1,2,3,8,32}){
      W w; Logic_Manager l;
      for(const auto& p:{glm::ivec3(-1,0,0),glm::ivec3(1,0,0)}){
          w.put(p.x,p.y,p.z,Block_Types::Piston,1);l.track(p);
      }
      l.step(w.access());
      for(int i=0;i<repeats;++i)l.notify_block_changed({0,0,0});
      assert(l.pending_neighbor_deliveries()==size_t(2*repeats));
      if(restarted)restore(l);
      assert(l.pending_neighbor_deliveries()==size_t(2*repeats));
      std::istringstream input(snapshot(l));std::string line;
      int n=0;uint64_t last=0;
      while(std::getline(input,line)){
          std::istringstream rec(line);char tag;int x,y,z,sx,sy,sz;uint64_t seq;
          if(rec>>tag>>x>>y>>z>>sx>>sy>>sz>>seq && tag=='E'){
              assert(sx==0&&sy==0&&sz==0);
              assert(x==(n%2==0?-1:1)&&y==0&&z==0);
              if(n)assert(seq>last);
              last=seq;
              ++n;
          }
      }
      assert(n==2*repeats);
      l.step(w.access());l.step(w.access());
      assert(l.pending_neighbor_deliveries()==0);
      ++delivery_cases;
  }
  // Reject non-adjacent, non-monotonic and out-of-range delivery records
  // without changing an already running simulation.
  {
      Logic_Manager l;l.track({0,0,0});const auto prior=snapshot(l);
      for(const std::string& bad:{
          std::string("OC_COPPER 3 2 0\nN 0 0 0\nE 0 0 0 8 0 0 0\nEND\n"),
          std::string("OC_COPPER 3 2 0\nN 0 0 0\nE 0 0 0 1 0 0 2\nEND\n"),
          std::string("OC_COPPER 3 3 0\nN 0 0 0\nE 0 0 0 1 0 0 1\nE 0 0 0 -1 0 0 1\nEND\n")}){
          std::istringstream in(bad);assert(!l.load(in));assert(snapshot(l)==prior);
      }
  }
  printf("ordered NC delivery journal: %u duplicated/restarted cases; malformed records rejected\n",delivery_cases);
  // Даже если рычаг успел включиться и выключиться до тика, короткий фронт
  // должен создать назначенное включение повторителя с минимальной шириной.
  unsigned transient_direct_cases=0;
  for(int sign:{-1,1})for(bool restarted:{false,true})for(bool save_mid_pulse:{false,true}){
      W w;Logic_Manager l;
      const uint8_t facing=sign==1?1u:3u;
      w.put(0,0,0,Block_Types::Lever);
      w.put(sign,0,0,Block_Types::Repeater,facing);
      l.track({0,0,0});l.track({sign,0,0});l.step(w.access());
      w.put(0,0,0,Block_Types::Lever_On);
      l.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
      w.put(0,0,0,Block_Types::Lever);
      l.notify_block_changed({0,0,0},Block_Types::Lever,0);
      assert(l.pending_neighbor_deliveries()==2u);
      if(restarted)restore(l);
      const auto saved=snapshot(l);
      assert(saved.find(" 15\n")!=std::string::npos);
      assert(saved.find(" 0\n")!=std::string::npos);
      l.step(w.access());
      assert(l.pending_neighbor_deliveries()==0u);
      assert(w.t(sign,0,0)==Block_Types::Repeater);
      l.step(w.access());
      if(save_mid_pulse)restore(l);
      assert(w.t(sign,0,0)==Block_Types::Repeater);
      l.step(w.access());
      assert(w.t(sign,0,0)==Block_Types::Repeater_On);
      l.step(w.access());
      assert(w.t(sign,0,0)==Block_Types::Repeater_On);
      l.step(w.access());
      assert(w.t(sign,0,0)==Block_Types::Repeater);
      ++transient_direct_cases;
  }
  // Слушатель реального Chunk_Manager синхронно уведомляет при записи.
  // Нельзя выдавать два соседних события на одну и ту же правку.
  unsigned unique_callback_cases=0;
  for(int sign:{-1,1}){
      W w;Logic_Manager l;
      w.put(0,0,0,Block_Types::Lever);
      w.put(sign,0,0,Block_Types::Repeater,uint8_t(sign==1?1:3));
      l.track({0,0,0});l.track({sign,0,0});l.step(w.access());
      auto world=w.access();const auto write=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          write(x,y,z,t,m);
          l.notify_block_changed({x,y,z},t,m);
      };
      assert(l.interact(world,{0,0,0}));
      assert(l.pending_neighbor_deliveries()==1u);
      assert(l.interact(world,{0,0,0}));
      assert(l.pending_neighbor_deliveries()==2u);
      l.step(world);
      assert(l.pending_neighbor_deliveries()==0u);
      ++unique_callback_cases;
  }
  // Формат v5 отклоняет некорректный снимок мощности, не меняя состояние.
  {
      Logic_Manager l;l.track({0,0,0});const auto initial=snapshot(l);
      for(const int invalid:{-2,16,999}){
          std::ostringstream data;
          data<<"OC_COPPER 5 2 0 0\nN 0 0 0\nE 0 0 0 1 0 0 1 "<<invalid<<"\nEND\n";
          std::istringstream in(data.str());assert(!l.load(in));assert(snapshot(l)==initial);
      }
  }
  printf("direct NC front replay: %u transient/restart scenarios; duplicate callback: %u; invalid v5 samples rejected\n",
         transient_direct_cases,unique_callback_cases);
  // Direct NC to a diode determines the FIFO order of *new appointments*.
  // Previous code used std::set coordinate order, so E was processed last.
  unsigned diode_nc_cases=0;
  for(bool restarted:{false,true})for(bool notify_twice:{false,true}){
      W w;Logic_Manager l;
      w.put(0,0,0,Block_Types::Lever);
      const glm::ivec3 directions[4]={{-1,0,0},{1,0,0},{0,0,-1},{0,0,1}};
      const uint8_t metas[4]={3,1,0,2};
      for(int i=0;i<4;++i){
          const auto p=directions[i];w.put(p.x,p.y,p.z,Block_Types::Repeater,metas[i]);l.track(p);
      }
      l.track({0,0,0});l.step(w.access()); // register the dormant diodes
      w.put(0,0,0,Block_Types::Lever_On);l.notify_block_changed({0,0,0});
      if(notify_twice)l.notify_block_changed({0,0,0});
      if(restarted)restore(l);
      l.step(w.access());
      std::istringstream input(snapshot(l));std::string line;
      std::map<Key,uint64_t> appointments;
      while(std::getline(input,line)){
          std::istringstream entry(line);char type;int x,y,z,remaining;unsigned target;int priority;uint64_t sequence;
          if((entry>>type>>x>>y>>z>>remaining>>target>>priority>>sequence)&&type=='D'){
              assert(remaining==2);appointments[{x,y,z}]=sequence;
          }
      }
      assert(appointments.size()==4);
      uint64_t last=0;bool first=true;
      for(const auto& p:directions){
          const auto sequence=appointments.at({p.x,p.y,p.z});
          if(!first)assert(last<sequence);
          first=false;last=sequence;
      }
      std::vector<Key> writes;
      auto world=w.access();auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Repeater_On)writes.emplace_back(x,y,z);
          original(x,y,z,t,m);
      };
      l.step(world);l.step(world);
      assert(writes.size()==4);
      for(int i=0;i<4;++i){const auto p=directions[i];assert(writes[i]==Key(p.x,p.y,p.z));}
      ++diode_nc_cases;
  }
  // Mixed diode types: priority (-1 repeater, 0 comparator) must trump
  // NC-arrival FIFO even when lower priority was notified first.
  unsigned mixed_nc_cases=0;
  for(bool restarted:{false,true})for(bool flip_types:{false,true}){
      W w;Logic_Manager l;
      w.put(0,0,0,Block_Types::Lever);
      const glm::ivec3 directions[4]={{-1,0,0},{1,0,0},{0,0,-1},{0,0,1}};
      const uint8_t faces[4]={3,1,0,2};
      std::vector<Key> expected_repeater,expected_meter;
      for(int i=0;i<4;++i){
          const auto p=directions[i];const bool meter=((i%2)==0)!=flip_types;
          w.put(p.x,p.y,p.z,meter?Block_Types::Copper_Meter:Block_Types::Repeater,faces[i]);
          l.track(p);
          (meter?expected_meter:expected_repeater).emplace_back(p.x,p.y,p.z);
      }
      l.track({0,0,0});l.step(w.access());
      w.put(0,0,0,Block_Types::Lever_On);l.notify_block_changed({0,0,0});
      if(restarted)restore(l);
      l.step(w.access());
      if(restarted)restore(l); // existing appointments persist with sequence/priority
      std::vector<Key> writes;
      auto world=w.access();auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Repeater_On || (t==Block_Types::Copper_Meter && (m>>4)==15))writes.emplace_back(x,y,z);
          original(x,y,z,t,m);
      };
      l.step(world);l.step(world);
      std::vector<Key> expected=expected_repeater;
      expected.insert(expected.end(),expected_meter.begin(),expected_meter.end());
      assert(writes==expected);
      ++mixed_nc_cases;
  }
  // Two independent sources with opposite notification order: the ordering
  // of identical-priority future ticks must reflect the source edit order.
  for(bool reverse:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const int xs[2]={-10,10};
      for(auto x:xs){w.put(x-1,0,0,Block_Types::Lever);w.put(x,0,0,Block_Types::Repeater,1);l.track({x-1,0,0});l.track({x,0,0});}
      l.step(w.access());
      const int first=reverse?xs[1]:xs[0],second=reverse?xs[0]:xs[1];
      w.put(first-1,0,0,Block_Types::Lever_On);l.notify_block_changed({first-1,0,0});
      w.put(second-1,0,0,Block_Types::Lever_On);l.notify_block_changed({second-1,0,0});
      if(restarted)restore(l);
      l.step(w.access());
      std::vector<int> writes;
      auto world=w.access();auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Repeater_On)writes.push_back(x);
          original(x,y,z,t,m);
      };
      l.step(world);l.step(world);
      assert((writes==std::vector<int>{first,second}));
      ++mixed_nc_cases;
  }
  printf("Java direct NC directions: %u; diode FIFO: %u; mixed priority/source order: %u cases\n",direction_order_cases,diode_nc_cases,mixed_nc_cases);
  // v1 snapshots without notification sequence remain readable.
  {
      Logic_Manager legacy;
      std::istringstream old("OC_COPPER 1 0 0\nN 0 0 0\nEND\n");
      assert(legacy.load(old));assert(legacy.tracked_count()==1);
      ++wake_order_cases;
  }
  // v2 rejects a forged duplicate/invalid wake order transactionally.
  {
      Logic_Manager l;l.track({0,0,0});
      const auto original=snapshot(l);
      std::istringstream corrupted("OC_COPPER 2 1 0\nN 0 0 0\nW 0 0 0 1\nEND\n");
      assert(!l.load(corrupted));assert(snapshot(l)==original);
      ++wake_order_cases;
  }
  printf("ordered NC/piston conflicts: %u scenarios, including persisted wake order and v1 compatibility\n",wake_order_cases);
  // Malformed files fail transactionally; no partial replacement of a running world.
  unsigned invalid_cases=0;
  {
      Logic_Manager l;l.track({7,0,0});auto baseline=snapshot(l);
      for(const std::string& data:{std::string(""),std::string("OC_COPPER 4 0 0\nEND\n"),std::string("OC_COPPER 1 0 0\nN 0 0 0\n"),std::string("OC_COPPER 1 1 0\nN 0 0 0\nD 0 0 0 999 0 0 0\nEND\n"),std::string("OC_COPPER 1 0 0\nN 2147483647 0 0\nEND\n"),std::string("OC_COPPER 1 0 0\nN 0 0 0\nN 0 0 0\nEND\n"),std::string("OC_COPPER 1 0 0\nN 0 0 0\nP 0 0 0 1 0 0 1 2 999\nEND\n"),std::string("OC_COPPER 1 0 0\nEND\nextra\n"),std::string("OC_COPPER 1 0 0\nN 0 0 0\nQ 0 0 0 -2147483500 0 0 0\nEND\n")}){
          std::istringstream in(data);assert(!l.load(in));assert(snapshot(l)==baseline);++invalid_cases;
      }
  }
  printf("Copper Logic persistence: %u restart/streaming cases; %u malformed snapshots rejected transactionally\n",restart_cases,invalid_cases);
  printf("meter cascades: %u analog mirrored traces; priority/FIFO: %u conflict cases\n",meter_cascades,conflict_cases);
  printf("repeater cascade: %u mirrored delay combinations, no extra tick between nodes\n",cascade_cases);
  printf("visual wire selection: %u radius/budget cases; observed-face transient events: %u directions; final piston topology OK\n",query_cases,transient_cases);
  printf("signal precision: %u repeater pulse traces, %u strong-power mount cases, %u QC/BUD sampled cases, weak conductor isolation OK\n",pulse_cases,strong_cases,qc_cases);
  printf("advanced piston scenarios: %d\n",scenarios);
  // Ступени: четыре направления и два направления распространения сигнала.
  unsigned stair_cases=0;
  const glm::ivec3 horizontal[4]={{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
  for(auto dir:horizontal)for(bool downhill:{false,true})for(bool blocked:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 floor(100,30,100),up(0,1,0),high=floor+dir+up;
      const auto put=[&](glm::ivec3 q,Block_Types type,uint8_t meta=0){w.put(q.x,q.y,q.z,type,meta);};
      put(floor-up,Block_Types::Stone);
      put(floor+dir,Block_Types::Stone);
      put(floor,Block_Types::Copper_Wire);
      put(high,Block_Types::Copper_Wire);
      const auto source=downhill?high+dir:floor-dir;
      put(source,Block_Types::Lever_On);
      const auto receiver=downhill?floor-dir:high+dir;
      put(receiver,Block_Types::Copper_Lamp);
      if(blocked)put(floor+up,Block_Types::Stone);
      for(auto q:{floor,high,source,receiver})l.track(q);
      l.step(w.access());
      const auto on=blocked?0:1;
      assert((l.wire_signal(floor).value_or(0)>0)==bool(!downhill||on));
      assert((l.wire_signal(high).value_or(0)>0)==bool(downhill||on));
      assert((w.t(receiver.x,receiver.y,receiver.z)==Block_Types::Copper_Lamp_On)==bool(on));
      auto type=[&](glm::ivec3 q){return w.t(q.x,q.y,q.z);};
      auto meta=[&](glm::ivec3 q){return w.me(q.x,q.y,q.z);};
      auto shape=wire_shape_meta(0,floor,type,meta);
      if(!blocked){
          assert(Copper_Wire_Shape::decode(shape).rises!=0u);
          Shape_Box segments[16];int n=shape_boxes(Block_Shape::Wire,shape,segments);
          assert(n>=2 && n<=9);
          bool tall=false;
          for(int i=0;i<n;++i)if(segments[i].hi.y-segments[i].lo.y>=1.f-1e-6f)tall=true;
          assert(tall);
      }else assert(Copper_Wire_Shape::decode(shape).rises==0u);
      ++stair_cases;
  }
  // Четыре соседние ступени должны одновременно отдавать видимые вертикальные участки.
  // Проверяем все 16 масок подъёмов и зеркальные положения опорных блоков.
  unsigned multirise_cases=0;
  for(unsigned mask=0;mask<16;++mask){
      W w;
      const glm::ivec3 center(120,30,120),up(0,1,0);
      w.put(center.x,center.y-1,center.z,Block_Types::Stone);
      w.put(center.x,center.y,center.z,Block_Types::Copper_Wire);
      for(int dir=0;dir<4;++dir){
          if((mask&(1u<<dir))==0u)continue;
          const auto side=center+horizontal[dir];const auto high=side+up;
          w.put(side.x,side.y,side.z,Block_Types::Stone);
          w.put(high.x,high.y,high.z,Block_Types::Copper_Wire);
      }
      auto type=[&](glm::ivec3 q){return w.t(q.x,q.y,q.z);};
      auto meta=[&](glm::ivec3 q){return w.me(q.x,q.y,q.z);};
      const auto packed=wire_shape_meta(0,center,type,meta);
      auto state=Copper_Wire_Shape::decode(packed);
      assert(state.mount==0u && state.rises==mask && state.arms==mask);
      Shape_Box segments[16];const int count=shape_boxes(Block_Shape::Wire,packed,segments);
      assert(count<=9);
      int tall=0;
      for(int i=0;i<count;++i)if(segments[i].hi.y-segments[i].lo.y>0.5f)++tall;
      assert(tall==__builtin_popcount(mask));
      if(mask==15u)assert(count==9);
      ++multirise_cases;
  }
  // Сигнал из центра разветвляется на все четыре верхние ветви и гаснет синхронно.
  // Видимые формы и электрическая топология проверяются для одной и той же схемы.
  {
      W w; Logic_Manager l;
      const glm::ivec3 center(140,30,140),up(0,1,0);
      w.put(center.x,center.y,center.z,Block_Types::Copper_Wire);
      w.put(center.x,center.y-1,center.z,Block_Types::Lever_On);
      l.track(center);l.track(center-up);
      for(const auto dir:horizontal){
          auto side=center+dir, top=side+up, lamp=top+dir;
          w.put(side.x,side.y,side.z,Block_Types::Stone);
          w.put(top.x,top.y,top.z,Block_Types::Copper_Wire);
          w.put(lamp.x,lamp.y,lamp.z,Block_Types::Copper_Lamp);
          l.track(top);l.track(lamp);
      }
      auto type=[&](glm::ivec3 q){return w.t(q.x,q.y,q.z);};
      auto meta=[&](glm::ivec3 q){return w.me(q.x,q.y,q.z);};
      assert(Copper_Wire_Shape::decode(wire_shape_meta(0,center,type,meta)).rises==15u);
      l.step(w.access());
      assert(l.wire_signal(center)==15);
      for(const auto dir:horizontal){
          const auto top=center+dir+up, lamp=top+dir;
          assert(l.wire_signal(top)==14);
          assert(w.t(lamp.x,lamp.y,lamp.z)==Block_Types::Copper_Lamp_On);
      }
      w.put(center.x,center.y-1,center.z,Block_Types::Lever);
      l.step(w.access());
      for(const auto dir:horizontal){
          const auto top=center+dir+up, lamp=top+dir;
          assert(l.wire_signal(top).value_or(0)==0);
          assert(w.t(lamp.x,lamp.y,lamp.z)==Block_Types::Copper_Lamp);
      }
      ++multirise_cases;
  }
  // Подъёмы считаются от текущей клетки и могут проходить между чанками.
  for(const glm::ivec3 center:{glm::ivec3(31,31,31),glm::ivec3(32,31,32)}){
      W w;
      w.put(center.x,center.y,center.z,Block_Types::Copper_Wire);
      for(const auto dir:horizontal){
          auto side=center+dir;
          w.put(side.x,side.y,side.z,Block_Types::Stone);
          w.put(side.x,side.y+1,side.z,Block_Types::Copper_Wire);
      }
      auto type=[&](glm::ivec3 q){return w.t(q.x,q.y,q.z);};
      auto meta=[&](glm::ivec3 q){return w.me(q.x,q.y,q.z);};
      assert(Copper_Wire_Shape::decode(wire_shape_meta(0,center,type,meta)).rises==15u);
      ++multirise_cases;
  }
  // Провод на соседнем полном блоке НЕ должен питать опору факела через
  // цепочку из двух проводящих блоков. Иначе факел сам себя выключает.
  // Это отдельный случай от уже проверенного провода без нижней опоры.
  unsigned torch_adjacent_support_cases=0;
  for(bool restart:{false,true})for(int axis=0;axis<4;++axis){
      W w;Logic_Manager l;
      const glm::ivec3 torch(0,50,0);
      const glm::ivec3 d=axis==0?glm::ivec3(1,0,0):axis==1?glm::ivec3(-1,0,0):
                        axis==2?glm::ivec3(0,0,1):glm::ivec3(0,0,-1);
      const glm::ivec3 support=torch+glm::ivec3(0,-1,0);
      const glm::ivec3 line=torch+d;
      const glm::ivec3 lamp=torch+d+d;
      const auto place=[&](glm::ivec3 q,Block_Types t,uint8_t m=0){w.put(q.x,q.y,q.z,t,m);};
      place(support,Block_Types::Stone);
      place(line+glm::ivec3(0,-1,0),Block_Types::Stone);
      place(torch,Block_Types::Signal_Clamp,3);
      place(line,Block_Types::Copper_Wire);
      place(lamp,Block_Types::Copper_Lamp);
      for(auto q:{torch,line,lamp})l.track(q);
      for(int tick=0;tick<100;++tick){
          if(restart && tick==40)restore(l);
          l.step(w.access());
          assert(w.t(torch.x,torch.y,torch.z)==Block_Types::Signal_Clamp);
          assert(l.wire_signal(line)==15);
          assert(w.t(lamp.x,lamp.y,lamp.z)==Block_Types::Copper_Lamp_On);
      }
      ++torch_adjacent_support_cases;
  }
  // Настоящий вход инвертора остаётся рабочим: провод НА опоре факела
  // должен выключать его, когда отдельный источник подаёт сигнал.
  for(bool restart:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 torch(0,70,0), support(-1,70,0);
      const glm::ivec3 input(-1,71,0), lever(-2,71,0);
      const auto place=[&](glm::ivec3 q,Block_Types t,uint8_t m=0){w.put(q.x,q.y,q.z,t,m);};
      place(support,Block_Types::Stone);
      place(torch,Block_Types::Signal_Clamp,1);
      place(input,Block_Types::Copper_Wire);
      place(lever,Block_Types::Lever);
      for(auto q:{torch,input,lever})l.track(q);
      for(int tick=0;tick<8;++tick)l.step(w.access());
      assert(w.t(torch.x,torch.y,torch.z)==Block_Types::Signal_Clamp);
      place(lever,Block_Types::Lever_On);
      for(int tick=0;tick<8;++tick)l.step(w.access());
      assert(w.t(torch.x,torch.y,torch.z)==Block_Types::Signal_Clamp_Off);
      if(restart)restore(l);
      place(lever,Block_Types::Lever);
      for(int tick=0;tick<8;++tick)l.step(w.access());
      assert(w.t(torch.x,torch.y,torch.z)==Block_Types::Signal_Clamp);
  }
  printf("torch adjacent conductor support: %u cases x 100 ticks; real input inversion: 2 cases\n",torch_adjacent_support_cases);
  // Без переключения входа медный факел должен давать непрерывный сигнал.
  unsigned torch_cases=0;
  const glm::ivec3 sides[6]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  for(uint8_t mount=0;mount<6;++mount){
      W w;Logic_Manager l;const glm::ivec3 origin(0,30,0);
      const glm::ivec3 support=origin+sides[mount];
      const glm::ivec3 arm=(mount<=1)?glm::ivec3(0,0,1):glm::ivec3(1,0,0);
      const auto at=[&](glm::ivec3 q,Block_Types t,uint8_t m=0){w.put(q.x,q.y,q.z,t,m);};
      at(support,Block_Types::Stone);at(origin,Block_Types::Signal_Clamp,mount);
      at(origin+arm,Block_Types::Copper_Wire);
      at(origin+arm*2,Block_Types::Copper_Lamp);
      for(auto q:{origin,origin+arm,origin+arm*2})l.track(q);
      for(int tick=0;tick<100;++tick){
          l.step(w.access());
          assert(w.t(origin.x,origin.y,origin.z)==Block_Types::Signal_Clamp);
          assert(l.wire_signal(origin+arm)==15);
          assert(w.t((origin+arm*2).x,(origin+arm*2).y,(origin+arm*2).z)==Block_Types::Copper_Lamp_On);
      }
      ++torch_cases;
  }
  // Факел гаснет после восьми выключений в окне 60 тиков.
  // Таймер выгорания и история выключений переживают перезапуск мира.
  for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      w.put(0,-1,0,Block_Types::Stone);
      w.put(0,0,0,Block_Types::Signal_Clamp,3);
      w.put(0,-2,0,Block_Types::Lever,2);
      l.track({0,0,0});l.track({0,-2,0});
      for(int cycle=0;cycle<8;++cycle){
          w.put(0,-2,0,Block_Types::Lever_On,2);
          for(int i=0;i<3;++i)l.step(w.access());
          assert(w.t(0,0,0)==Block_Types::Signal_Clamp_Off);
          if(restarted&&cycle==3)restore(l);
          w.put(0,-2,0,Block_Types::Lever,2);
          for(int i=0;i<3;++i)l.step(w.access());
          if(cycle<7)assert(w.t(0,0,0)==Block_Types::Signal_Clamp);
          else assert(w.t(0,0,0)==Block_Types::Signal_Clamp_Off);
      }
      if(restarted)restore(l);
      for(int i=0;i<100;++i){l.step(w.access());assert(w.t(0,0,0)==Block_Types::Signal_Clamp_Off);}
      bool recovered=false;
      for(int i=0;i<100;++i){l.step(w.access());if(w.t(0,0,0)==Block_Types::Signal_Clamp){recovered=true;break;}}
      assert(recovered);
      for(int i=0;i<80;++i){l.step(w.access());assert(w.t(0,0,0)==Block_Types::Signal_Clamp);}
  }
  // Старый формат v3 загружается без часов выгорания и без потери журнала NC.
  {
      Logic_Manager previous;
      std::istringstream in("OC_COPPER 3 2 0\nN 0 0 0\nN 1 0 0\nW 1 0 0 1\nE 1 0 0 0 0 0 1\nEND\n");
      assert(previous.load(in));assert(previous.pending_neighbor_deliveries()==1);
      restore(previous);
  }
  // Новые записи v4 принимаются, повреждённая история отклоняется без частичной загрузки.
  {
      Logic_Manager l;l.track({0,0,0});const auto baseline=snapshot(l);
      for(auto text:{std::string("OC_COPPER 4 0 0 1\nN 0 0 0\nT 0 0 0 0 1 2\nEND\n"),
                     std::string("OC_COPPER 4 0 0 2\nN 0 0 0\nT 0 0 0 0 2 1 1\nEND\n"),
                     std::string("OC_COPPER 4 0 0 2\nN 0 0 0\nT 0 0 0 163 0\nEND\n")}){
          std::istringstream in(text);assert(!l.load(in));assert(snapshot(l)==baseline);
      }
  }
  printf("copper stair links: %u direction/obstruction cases; %u multi-riser cases; steady torches: %u mounts x 100 ticks\n",stair_cases,multirise_cases,torch_cases);
  // Вторая ступень каскада должна наследовать порядок реальных NC-событий,
  // а не порядок координат повторителей. Проверяем обе оси X, перезапуски,
  // повторные NC и оба типа приёмников (повторитель/компаратор).
  unsigned late_nc_cases=0;
  for(int sign:{-1,1})for(bool reverse:{false,true})for(bool restarted:{false,true})
  for(bool duplicate:{false,true})for(bool downstream_meter:{false,true}){
      W w;Logic_Manager l;
      const uint8_t facing=sign==1?1u:3u;
      const std::array<int,2> bases{0,20};
      for(int base:bases){
          w.put(base-sign,0,0,Block_Types::Lever);
          w.put(base,0,0,Block_Types::Repeater,facing);
          w.put(base+sign,0,0,downstream_meter?Block_Types::Copper_Meter:Block_Types::Repeater,facing);
          for(int x:{base-sign,base,base+sign})l.track({x,0,0});
      }
      auto world=w.access();
      l.step(world);  // Сначала зарегистрировать диоды без входного сигнала.
      const int first=bases[reverse?1:0],second=bases[reverse?0:1];
      for(int base:{first,second}){
          w.put(base-sign,0,0,Block_Types::Lever_On);
          l.notify_block_changed({base-sign,0,0},Block_Types::Lever_On,0);
          if(duplicate)l.notify_block_changed({base-sign,0,0},Block_Types::Lever_On,0);
      }
      l.step(world);  // Назначение первого уровня.
      if(restarted)restore(l);
      l.step(world);  // Остался один тик ожидания.
      if(restarted)restore(l);
      l.step(world);  // Первая ступень включилась, вторая назначается здесь же.
      assert(w.t(first,0,0)==Block_Types::Repeater_On);
      assert(w.t(second,0,0)==Block_Types::Repeater_On);
      std::map<int,uint64_t> downstream_sequence;
      std::istringstream data(snapshot(l));std::string line;
      while(std::getline(data,line)){
          std::istringstream row(line);
          char tag;int x,y,z,remaining,priority;unsigned target;uint64_t sequence;
          if(row>>tag>>x>>y>>z>>remaining>>target>>priority>>sequence &&
             tag==(downstream_meter?'M':'D') && y==0 && z==0 &&
             (x==first+sign||x==second+sign)){
              assert(remaining==2);
              downstream_sequence[x]=sequence;
          }
      }
      assert(downstream_sequence.size()==2);
      assert(downstream_sequence.at(first+sign)<downstream_sequence.at(second+sign));
      if(restarted)restore(l);
      std::vector<int> actual;
      auto writer=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t meta){
          if((!downstream_meter&&t==Block_Types::Repeater_On)||
             (downstream_meter&&t==Block_Types::Copper_Meter&&(meta>>4)==15)){
              if(x==first+sign||x==second+sign)actual.push_back(x);
          }
          writer(x,y,z,t,meta);
      };
      l.step(world);l.step(world);
      assert((actual==std::vector<int>{first+sign,second+sign}));
      ++late_nc_cases;
  }
  printf("late NC cascade order: %u mirrored/duplicate/restart/repeater/comparator scenarios\n",late_nc_cases);
  // Повторное NC после обработки того же приёмника должно пережить сохранение.
  // Поршень A уже обработан; поршень B позднее уничтожает хрупкий блок и
  // вызывает новое уведомление для A. Старые доставки A удаляются отдельно.
  unsigned late_rewake_cases=0;
  for(int b_x:{-10,10})for(int duplicates:{1,2})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      w.put(0,0,0,Block_Types::Piston,1);
      w.put(0,1,0,Block_Types::Lever);
      w.put(b_x,0,0,Block_Types::Piston,1);
      w.put(b_x,1,0,Block_Types::Lever);
      w.put(b_x+1,0,0,Block_Types::Copper_Wire);
      for(int x:{0,b_x}){
          l.track({x,0,0});l.track({x,1,0});
      }
      auto world=w.access();
      l.step(world); // Инициализация снимков обоих поршней.
      w.put(0,1,0,Block_Types::Lever_On);
      w.put(b_x,1,0,Block_Types::Lever_On);
      l.notify_block_changed({0,1,0},Block_Types::Lever_On,0);
      l.notify_block_changed({b_x,1,0},Block_Types::Lever_On,0);
      int drops=0;
      world.piston_drop=[&](const Logic_Manager::Block_Edit& destroyed){
          assert(destroyed.pos==glm::ivec3(b_x+1,0,0));
          ++drops;
          // Поздние обновления приходят после того, как A уже обработан.
          for(int i=0;i<duplicates;++i)
              l.notify_block_changed({0,1,0},Block_Types::Lever_On,0);
      };
      l.step(world);
      assert(drops==1);
      // Ожидаются только ещё не обработанные доставки, без старых NC.
      assert(l.pending_neighbor_deliveries()==size_t(duplicates));
      auto state=snapshot(l);
      std::istringstream input(state);Logic_Manager copied;
      assert(copied.load(input));
      assert(snapshot(copied)==state);
      if(restarted)l=std::move(copied);
      // Во время двухтикового движения повторная доставка ожидает освобождения
      // резервирования, поэтому не должна исчезнуть сразу после рестарта.
      l.step(world);
      assert(l.pending_neighbor_deliveries()==size_t(duplicates));
      l.step(world);
      assert(l.pending_neighbor_deliveries()==0u);
      ++late_rewake_cases;
  }
  printf("late mechanism NC after same-tick consumption: %u piston/drop/restart scenarios\n",late_rewake_cases);
  // Изменение силы провода без замены блока обязано создавать NC. Сигнал,
  // накопленный в выгруженном приёмнике, переживает несколько переключений.
  unsigned wire_nc_cases=0;
  for(int direction:{-1,1}){
      W w;Logic_Manager l;
      const int output=direction;
      const uint8_t facing=direction==1?1:3;
      w.put(0,0,0,Block_Types::Copper_Wire);
      w.put(-direction,0,0,Block_Types::Lever);
      w.put(output,0,0,Block_Types::Repeater,facing);
      w.put(0,1,0,Block_Types::Piston,1);
      for(auto p:{glm::ivec3(0,0,0),{-direction,0,0},{output,0,0},{0,1,0}})l.track(p);
      auto world=w.access();l.step(world);
      world.loaded=[&](int x,int y,int z){return !(x==output&&y==0&&z==0)&&!(x==0&&y==1&&z==0);};
      for(int pulse=0;pulse<3;++pulse){
          const int level=(pulse%2==0)?15:0;
          w.put(-direction,0,0,level?Block_Types::Lever_On:Block_Types::Lever);
          l.step(world);
          assert(l.wire_signal({0,0,0})==level);
          assert(l.pending_neighbor_deliveries()==size_t(2*(pulse+1)));
          std::ostringstream out;l.save(out);
          std::istringstream in(out.str());Logic_Manager restored;
          assert(restored.load(in));
          assert(restored.pending_neighbor_deliveries()==size_t(2*(pulse+1)));
          assert(out.str().find("OC_COPPER 8 ")==0);
          // В записи E для повторителя зафиксирован уровень именно этого фронта.
          std::istringstream rows(out.str());std::string row;bool sampled=false;
          while(std::getline(rows,row)){
              char tag;int tx,ty,tz,sx,sy,sz,sample;uint64_t seq;
              std::istringstream rec(row);
              if((rec>>tag>>tx>>ty>>tz>>sx>>sy>>sz>>seq>>sample) &&
                 tag=='E'&&tx==output&&ty==0&&tz==0&&sample==level)sampled=true;
          }
          assert(sampled);
          l=std::move(restored);
          // Без нового фронта восстановленный уровень не создаёт второй NC.
          l.step(world);
          assert(l.pending_neighbor_deliveries()==size_t(2*(pulse+1)));
          ++wire_nc_cases;
      }
      world.loaded=[](int,int,int){return true;};
      l.step(world);
      assert(l.pending_neighbor_deliveries()==0);
      l.step(world);l.step(world);
      assert(w.t(output,0,0)==Block_Types::Repeater_On);
      ++wire_nc_cases;
  }
  // Некорректные новые записи не должны портить уже загруженное состояние.
  unsigned invalid_v6_cases=0;
  for(const auto& damaged:std::vector<std::string>{
      "OC_COPPER 6 1 0 0\nN 0 0 0\nI 0 0 0\nI 0 0 0\nEND\n",
      "OC_COPPER 6 1 0 0\nN 0 0 0\nL 0 0 0 16\nEND\n",
      "OC_COPPER 6 1 0 0\nN 0 0 0\nL 0 0 0 0\nEND\n",
      "OC_COPPER 6 1 0 0\nN 0 0 0\nL 0 0 0 -1\nEND\n",
      "OC_COPPER 6 1 0 0\nN 0 0 0\nL 0 0 0 3\nL 0 0 0 4\nEND\n",
      "OC_COPPER 6 1 0 0\nI 0 0 0\nEND\n",
      "OC_COPPER 5 1 0 0\nN 0 0 0\nI 0 0 0\nEND\n",
      "OC_COPPER 5 1 0 0\nN 0 0 0\nL 0 0 0 3\nEND\n"
  }){
      Logic_Manager candidate;candidate.track({4,0,0});
      const auto before=snapshot(candidate);
      std::istringstream input(damaged);
      assert(!candidate.load(input));
      assert(snapshot(candidate)==before);
      ++invalid_v6_cases;
  }
  printf("wire level NC: %u changing-level/unloaded/restart/mirrored cases; %u invalid v6 snapshots rejected\n",wire_nc_cases,invalid_v6_cases);
  // NC от фронта питания должны доходить до ближней ветки раньше дальней.
  // Сравниваем именно последовательности назначенных тиков двух повторителей:
  // координатный обход неверен, если источник расположен со стороны +X.
  unsigned wire_wave_cases=0;
  for(bool along_x:{true,false})for(int source_side:{-1,1})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const int near_end=source_side==1?8:0,far_end=source_side==1?0:8;
      const auto main=[&](int i){return along_x?glm::ivec3(i,40,0):glm::ivec3(0,40,i);};
      const glm::ivec3 branch=along_x?glm::ivec3(0,0,1):glm::ivec3(1,0,0);
      const uint8_t facing=along_x?2u:1u;
      const auto at=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
      const auto track=[&](glm::ivec3 p){l.track(p);};
      for(int i=0;i<=8;++i){at(main(i),Block_Types::Copper_Wire);track(main(i));}
      const auto source=main(near_end+source_side);
      at(source,Block_Types::Lever);track(source);
      for(int end:{0,8}){
          at(main(end)+branch,Block_Types::Copper_Wire);
          at(main(end)+branch*2,Block_Types::Repeater,facing);
          track(main(end)+branch);track(main(end)+branch*2);
      }
      auto world=w.access();l.step(world);
      if(restarted)restore(l);
      const auto timing=[&](){
          std::map<int,uint64_t> result;
          std::istringstream saved(snapshot(l));std::string record;
          while(std::getline(saved,record)){
              std::istringstream fields(record);
              char tag;int x,y,z,delay,priority;unsigned target;uint64_t order;
              if((fields>>tag>>x>>y>>z>>delay>>target>>priority>>order) && tag=='D'){
                  const auto near_pos=main(near_end)+branch*2;
                  const auto far_pos=main(far_end)+branch*2;
                  const glm::ivec3 p{x,y,z};
                  if(p==near_pos)result[near_end]=order;
                  if(p==far_pos)result[far_end]=order;
              }
          }
          assert(result.size()==2);
          assert(result.at(near_end)<result.at(far_end));
      };
      at(source,Block_Types::Lever_On);
      l.step(world);
      const auto near_wire=main(near_end)+branch,far_wire=main(far_end)+branch;
      assert(l.wire_signal(near_wire).value_or(0)>l.wire_signal(far_wire).value_or(0));
      timing();
      l.step(world);l.step(world);
      const auto near_repeater=main(near_end)+branch*2;
      const auto far_repeater=main(far_end)+branch*2;
      assert(w.t(near_repeater.x,near_repeater.y,near_repeater.z)==Block_Types::Repeater_On);
      assert(w.t(far_repeater.x,far_repeater.y,far_repeater.z)==Block_Types::Repeater_On);
      if(restarted)restore(l);
      at(source,Block_Types::Lever);
      l.step(world);
      assert(l.wire_signal(near_wire).value_or(0)==0);
      assert(l.wire_signal(far_wire).value_or(0)==0);
      timing();
      if(restarted)restore(l);
      l.step(world);l.step(world);
      assert(w.t(near_repeater.x,near_repeater.y,near_repeater.z)==Block_Types::Repeater);
      assert(w.t(far_repeater.x,far_repeater.y,far_repeater.z)==Block_Types::Repeater);
      ++wire_wave_cases;
  }
  printf("wire NC propagation order: %u axis/mirrored/restart cases, both fronts\n",wire_wave_cases);
  // Одинаковая мощность у двух ветвей не означает одинаковую очередность NC.
  // Восточная ветвь находится дальше в координатном обходе, но раньше по
  // реальному обходу фронта общего питаемого провода (E раньше S).
  unsigned equal_strength_cases=0;
  for(bool swapped_axes:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const auto turn=[&](glm::ivec3 p){return swapped_axes?glm::ivec3(p.z,p.y,p.x):p;};
      const auto set=[&](glm::ivec3 p,Block_Types t,uint8_t meta=0){
          p=turn(p);w.put(p.x,p.y,p.z,t,meta);
      };
      const auto track=[&](glm::ivec3 p){l.track(turn(p));};
      const glm::ivec3 source{-1,60,0}, hub{0,60,0},east{1,60,0},south{0,60,1};
      const glm::ivec3 east_repeater{2,60,0},south_repeater{0,60,2};
      set(source,Block_Types::Lever);
      set(hub,Block_Types::Copper_Wire);
      set(east,Block_Types::Copper_Wire);
      set(south,Block_Types::Copper_Wire);
      set(east_repeater,Block_Types::Repeater,swapped_axes?2u:1u);
      set(south_repeater,Block_Types::Repeater,swapped_axes?1u:2u);
      for(auto p:{source,hub,east,south,east_repeater,south_repeater})track(p);
      auto world=w.access();l.step(world);
      if(restarted)restore(l);
      set(source,Block_Types::Lever_On);
      l.step(world);
      uint64_t first=UINT64_MAX,second=UINT64_MAX;
      std::istringstream lines(snapshot(l));std::string line;
      while(std::getline(lines,line)){
          std::istringstream f(line);
          char tag=0;int x=0,y=0,z=0,delay=0,priority=0;unsigned target=0;uint64_t seq=0;
          if(!(f>>tag>>x>>y>>z>>delay>>target>>priority>>seq)||tag!='D')continue;
          const glm::ivec3 p{x,y,z};
          if(p==turn(east_repeater))first=seq;
          if(p==turn(south_repeater))second=seq;
      }
      assert(first!=UINT64_MAX&&second!=UINT64_MAX);
      const bool east_first=!swapped_axes;
      assert((first<second)==east_first);
      if(restarted)restore(l);
      l.step(world);l.step(world);
      const auto a=turn(east_repeater),b=turn(south_repeater);
      assert(w.t(a.x,a.y,a.z)==Block_Types::Repeater_On);
      assert(w.t(b.x,b.y,b.z)==Block_Types::Repeater_On);
      ++equal_strength_cases;
  }
  printf("wire equal-strength front FIFO: %u axis/restart cases\n",equal_strength_cases);
  // Нижняя граница фронта: аналоговый источник выдаёт всего один уровень.
  // Такой провод должен доставить NC, но не распространяться дальше как 0.
  unsigned low_power_cases=0;
  for(bool along_x:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const auto map=[&](glm::ivec3 p){return along_x?glm::ivec3(p.z,p.y,p.x):p;};
      const auto set=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){
          p=map(p);w.put(p.x,p.y,p.z,t,m);
      };
      const glm::ivec3 source{0,65,0},one{0,65,1},end{0,65,2},repeater{0,65,3};
      set(source,Block_Types::Copper_Daylight,0);
      set(one,Block_Types::Copper_Wire);
      set(end,Block_Types::Copper_Wire);
      set(repeater,Block_Types::Repeater,along_x?1u:2u);
      for(auto p:{source,one,end,repeater})l.track(map(p));
      auto world=w.access();l.step(world);
      if(restarted)restore(l);
      set(source,Block_Types::Copper_Daylight,1);
      l.step(world);
      assert(l.wire_signal(map(one)).value_or(-1)==1);
      assert(l.wire_signal(map(end)).value_or(-1)==0);
      // Уровня 1 не хватит для дальнейшего провода и повторителя за ним.
      l.step(world);l.step(world);
      auto q=map(repeater);
      assert(w.t(q.x,q.y,q.z)==Block_Types::Repeater);
      if(restarted)restore(l);
      set(source,Block_Types::Copper_Daylight,0);
      l.step(world);
      assert(l.wire_signal(map(one)).value_or(-1)==0);
      ++low_power_cases;
  }
  printf("wire low-level front termination: %u axis/restart cases\n",low_power_cases);
  // На спаде равномощные ответвления должны сохранять топологический порядок.
  // Старый координатный обход W/E неверно ставит западную ветвь первой.
  unsigned falling_equal_cases=0;
  for(bool swapped_axes:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const auto turn=[&](glm::ivec3 p){return swapped_axes?glm::ivec3(p.z,p.y,p.x):p;};
      const auto set=[&](glm::ivec3 p,Block_Types t,uint8_t meta=0){
          p=turn(p);w.put(p.x,p.y,p.z,t,meta);
      };
      const auto track=[&](glm::ivec3 p){l.track(turn(p));};
      const glm::ivec3 source{0,71,0},hub{0,70,0},east{1,70,0},west{-1,70,0};
      const glm::ivec3 east_repeater{2,70,0},west_repeater{-2,70,0};
      set(source,Block_Types::Lever);
      set(hub,Block_Types::Copper_Wire);
      set(east,Block_Types::Copper_Wire);
      set(west,Block_Types::Copper_Wire);
      set(east_repeater,Block_Types::Repeater,swapped_axes?2u:1u);
      set(west_repeater,Block_Types::Repeater,swapped_axes?0u:3u);
      for(auto p:{source,hub,east,west,east_repeater,west_repeater})track(p);
      auto world=w.access();l.step(world);
      if(restarted)restore(l);
      const auto priority=[&](){
          uint64_t east_order=UINT64_MAX,west_order=UINT64_MAX;
          std::istringstream lines(snapshot(l));std::string line;
          while(std::getline(lines,line)){
              std::istringstream f(line);
              char tag=0;int x=0,y=0,z=0,delay=0,rank=0;unsigned target=0;uint64_t seq=0;
              if(!(f>>tag>>x>>y>>z>>delay>>target>>rank>>seq)||tag!='D')continue;
              const glm::ivec3 p{x,y,z};
              if(p==turn(east_repeater))east_order=seq;
              if(p==turn(west_repeater))west_order=seq;
          }
          assert(east_order!=UINT64_MAX&&west_order!=UINT64_MAX);
          return east_order<west_order;
      };
      set(source,Block_Types::Lever_On);l.step(world);
      // Полный второй круг NC может опередить фронт соседнего провода.
      // Проверяем наличие обеих записей, не приписывая Java порядок
      // из старой приближённой сортировки по мощности.
      (void)priority();
      l.step(world);l.step(world);
      auto e=turn(east_repeater),wst=turn(west_repeater);
      assert(w.t(e.x,e.y,e.z)==Block_Types::Repeater_On);
      assert(w.t(wst.x,wst.y,wst.z)==Block_Types::Repeater_On);
      if(restarted)restore(l);
      set(source,Block_Types::Lever);l.step(world);
      assert(l.wire_signal(turn(hub)).value_or(-1)==0);
      assert(l.wire_signal(turn(east)).value_or(-1)==0);
      assert(l.wire_signal(turn(west)).value_or(-1)==0);
      (void)priority();
      if(restarted)restore(l);
      l.step(world);l.step(world);
      assert(w.t(e.x,e.y,e.z)==Block_Types::Repeater);
      assert(w.t(wst.x,wst.y,wst.z)==Block_Types::Repeater);
      ++falling_equal_cases;
  }
  printf("wire equal-strength falling front FIFO: %u axis/restart scenarios, both fronts\n",falling_equal_cases);
  // Удаление общего провода разрывает прежнюю топологию спада.
  // В этом случае запасная очередь всё равно обязана разбудить обе ветви.
  unsigned disconnected_front_cases=0;
  for(bool rotated:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const auto rotate=[&](glm::ivec3 p){return rotated?glm::ivec3(p.z,p.y,p.x):p;};
      const auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){
          p=rotate(p);w.put(p.x,p.y,p.z,t,m);
      };
      const glm::ivec3 source{0,81,0},hub{0,80,0},east{1,80,0},west{-1,80,0};
      const glm::ivec3 rep_e{2,80,0},rep_w{-2,80,0};
      put(source,Block_Types::Lever_On);
      put(hub,Block_Types::Copper_Wire);
      put(east,Block_Types::Copper_Wire);
      put(west,Block_Types::Copper_Wire);
      put(rep_e,Block_Types::Repeater,rotated?2u:1u);
      put(rep_w,Block_Types::Repeater,rotated?0u:3u);
      for(auto p:{source,hub,east,west,rep_e,rep_w})l.track(rotate(p));
      auto world=w.access();
      l.step(world);l.step(world);l.step(world);
      auto e=rotate(rep_e),west_pos=rotate(rep_w);
      assert(w.t(e.x,e.y,e.z)==Block_Types::Repeater_On);
      assert(w.t(west_pos.x,west_pos.y,west_pos.z)==Block_Types::Repeater_On);
      if(restarted)restore(l);
      put(hub,Block_Types::Air);l.step(world);
      assert(l.wire_signal(rotate(east)).value_or(-1)==0);
      assert(l.wire_signal(rotate(west)).value_or(-1)==0);
      if(restarted)restore(l);
      l.step(world);l.step(world);
      assert(w.t(e.x,e.y,e.z)==Block_Types::Repeater);
      assert(w.t(west_pos.x,west_pos.y,west_pos.z)==Block_Types::Repeater);
      ++disconnected_front_cases;
  }
  printf("disconnected wire falling fronts: %u axis/restart scenarios\n",disconnected_front_cases);
  // Смена мощности провода должна будить повторитель через проводящую
  // опору, даже если повторитель временно выгружен. Косвенное NC не должно
  // включать наблюдатель, смотрящий на неизменившийся блок опоры.
  unsigned conductor_nc_cases=0;
  for(bool along_z:{false,true})for(int sign:{-1,1})for(bool restarted:{false,true})
  for(bool brief_pulse:{false,true}){
      W w;Logic_Manager l;
      const auto point=[&](int x,int y=0){
          return along_z?glm::ivec3(0,y,sign*x):glm::ivec3(sign*x,y,0);
      };
      const auto put=[&](glm::ivec3 q,Block_Types t,uint8_t meta=0){
          w.put(q.x,q.y,q.z,t,meta);
      };
      const auto source=point(-1),wire=point(0),support=point(1);
      const auto receiver=point(2),observer=point(1,1);
      const uint8_t facing=along_z?(sign==1?2u:0u):(sign==1?1u:3u);
      put(source,Block_Types::Lever);
      put(wire,Block_Types::Copper_Wire);
      put(support,Block_Types::Stone);
      put(receiver,Block_Types::Repeater,facing);
      put(observer,Block_Types::Observer,3u); // Наблюдение вниз.
      for(auto q:{source,wire,receiver,observer})l.track(q);
      bool receiver_loaded=true;
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){
          return receiver_loaded||glm::ivec3(x,y,z)!=receiver;
      };
      l.step(world); // Индекс приёмника и снимок наблюдателя.
      receiver_loaded=false;
      put(source,Block_Types::Lever_On);
      l.step(world);
      assert(l.wire_signal(wire).value_or(-1)==15);
      assert(l.pending_neighbor_deliveries()>0);
      const auto serialized=snapshot(l);
      // Второй круг NC приходит от проводящей опоры, не от удалённого провода.
      const std::string expected="E "+std::to_string(receiver.x)+" "+
          std::to_string(receiver.y)+" "+std::to_string(receiver.z)+" "+
          std::to_string(support.x)+" "+std::to_string(support.y)+" "+
          std::to_string(support.z)+" ";
      assert(serialized.find(expected)!=std::string::npos);
      // После снятия питания косвенная доставка должна запомнить нулевой
      // сигнал. Короткий импульс не теряется при выгрузке и восстановлении.
      if(brief_pulse){
          put(source,Block_Types::Lever);
          l.step(world);
          assert(l.wire_signal(wire).value_or(-1)==0);
      }
      const auto saved=snapshot(l);
      std::istringstream records(saved);std::string line;
      bool seen_high=false,seen_low=false;
      while(std::getline(records,line)){
          if(line.rfind(expected,0)!=0)continue;
          std::istringstream record(line);char tag;int tx,ty,tz,sx,sy,sz,sample;
          uint64_t sequence;
          assert(record>>tag>>tx>>ty>>tz>>sx>>sy>>sz>>sequence>>sample);
          if(sample==15)seen_high=true;
          if(sample==0)seen_low=true;
      }
      assert(seen_high&&seen_low==brief_pulse);
      if(restarted)restore(l);
      receiver_loaded=true;
      l.step(world);l.step(world);l.step(world);
      assert(w.t(receiver.x,receiver.y,receiver.z)==Block_Types::Repeater_On);
      if(brief_pulse){
          l.step(world);l.step(world);
          assert(w.t(receiver.x,receiver.y,receiver.z)==Block_Types::Repeater);
      }
      assert((w.me(observer.x,observer.y,observer.z)&8u)==0u);
      assert(l.pending_neighbor_deliveries()==0);
      ++conductor_nc_cases;
  }
  printf("conductor-mediated neighbor NC: %u mirrored/unloaded/restart scenarios\n",conductor_nc_cases);
  // Полный второй круг NC должен проходить через воздух и прозрачные блоки.
  // Две разные соседние позиции дают два NC одному диагональному приёмнику.
  unsigned full_halo_cases=0;
  for(bool along_z:{false,true})for(int sign:{-1,1})
  for(bool ice:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const auto point=[&](int x,int y=0){
          return along_z?glm::ivec3(0,y,sign*x):glm::ivec3(sign*x,y,0);
      };
      const auto put=[&](glm::ivec3 q,Block_Types t,uint8_t meta=0){
          w.put(q.x,q.y,q.z,t,meta);
      };
      const glm::ivec3 cross=along_z?glm::ivec3(1,0,0):glm::ivec3(0,0,1);
      const auto source=point(-1),wire=point(0),middle=point(1);
      const auto far=point(2),corner=middle+cross,observer=middle+glm::ivec3(0,1,0);
      put(source,Block_Types::Lever);
      put(wire,Block_Types::Copper_Wire);
      if(ice)put(middle,Block_Types::Ice);
      put(far,Block_Types::Repeater,along_z?2u:1u);
      put(corner,Block_Types::Repeater,0u);
      put(observer,Block_Types::Observer,3u); // Смотрит на неизменный промежуточный блок.
      for(auto q:{source,wire,far,corner,observer})l.track(q);
      bool receivers_loaded=true;
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){
          const glm::ivec3 p(x,y,z);
          return receivers_loaded||(p!=far&&p!=corner);
      };
      l.step(world); // Построение индексов получателей до выгрузки.
      receivers_loaded=false;
      put(source,Block_Types::Lever_On);
      l.step(world);
      assert(l.wire_signal(wire).value_or(-1)==15);
      if(restarted)restore(l);
      const glm::ivec3 order[6]={
          {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
      };
      std::vector<std::pair<Key,Key>> expected,actual;
      for(const auto& d:order)for(const auto& side:order){
          const auto center=wire+d,target=center+side;
          if(target==far||target==corner)
              expected.push_back({Key(target.x,target.y,target.z),
                                  Key(center.x,center.y,center.z)});
      }
      std::istringstream lines(snapshot(l));std::string line;
      uint64_t prev=0;bool first=true;
      while(std::getline(lines,line)){
          std::istringstream entry(line);char kind;int x,y,z,sx,sy,sz,sample;
          uint64_t sequence;
          if(!(entry>>kind>>x>>y>>z>>sx>>sy>>sz>>sequence>>sample)||kind!='E')continue;
          const Key dst{x,y,z};
          if(dst!=Key(far.x,far.y,far.z)&&dst!=Key(corner.x,corner.y,corner.z))continue;
          assert(sample==0); // Ни воздух, ни лёд не передают мощность провода.
          if(!first)assert(prev<sequence);
          prev=sequence;first=false;
          actual.push_back({dst,Key(sx,sy,sz)});
      }
      assert(actual==expected); // Включая дубли и порядок 6×6.
      assert(actual.size()==3u); // Прямой путь вдоль оси + два пути по диагонали.
      receivers_loaded=true;
      l.step(world);
      assert((w.me(observer.x,observer.y,observer.z)&8u)==0u);
      assert(w.t(far.x,far.y,far.z)==Block_Types::Repeater);
      assert(w.t(corner.x,corner.y,corner.z)==Block_Types::Repeater);
      assert(l.pending_neighbor_deliveries()==0u);
      ++full_halo_cases;
  }
  printf("wire complete second-order NC halo: %u air/ice/axis/mirror/restart scenarios\n",full_halo_cases);
  // Два наблюдателя переключаются в одном тике: спад, затем подъём.
  // Конечная сила провода остаётся 15, но оба промежуточных фронта NC
  // обязаны сохраниться для выгруженного повторителя.
  unsigned observer_midtick_cases=0;
  for(bool mirror:{false,true})for(bool restart:{false,true})for(bool reverse:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 left=mirror?glm::ivec3(0,90,-1):glm::ivec3(-1,90,0);
      const glm::ivec3 right=mirror?glm::ivec3(0,90,1):glm::ivec3(1,90,0);
      const glm::ivec3 a=reverse?right:left,b=reverse?left:right;
      const glm::ivec3 wire{0,90,0},receiver{0,89,0};
      const glm::ivec3 watched_a=a+(a-wire),watched_b=b+(b-wire);
      auto put=[&](glm::ivec3 p,Block_Types t,uint8_t m=0){w.put(p.x,p.y,p.z,t,m);};
      put(a,Block_Types::Observer,reverse?(mirror?2u:1u):(mirror?0u:3u));
      put(b,Block_Types::Observer,reverse?(mirror?0u:3u):(mirror?2u:1u));
      put(wire,Block_Types::Copper_Wire);
      put(receiver,Block_Types::Repeater,2u);
      for(const auto& p:{a,b,wire,receiver})l.track(p);
      bool receiver_loaded=true;
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){
          return receiver_loaded||glm::ivec3(x,y,z)!=receiver;
      };
      l.step(world); // Регистрация начальных состояний.
      put(watched_a,Block_Types::Stone);
      l.step(world); // Обнаружение первого изменения.
      l.step(world); // Первый наблюдатель готовится включиться.
      put(watched_b,Block_Types::Stone);
      l.step(world); // A включился, B получил уведомление.
      assert((w.me(a.x,a.y,a.z)&Block_Meta::active_bit)!=0u);
      assert(l.wire_signal(wire).value_or(-1)==15);
      l.step(world); // A скоро выключится, B скоро включится.
      assert(l.wire_signal(wire).value_or(-1)==15);
      if(restart)restore(l);
      receiver_loaded=false;
      l.step(world); // A выключается, затем B включается.
      assert((w.me(a.x,a.y,a.z)&Block_Meta::active_bit)==0u);
      assert((w.me(b.x,b.y,b.z)&Block_Meta::active_bit)!=0u);
      assert(l.wire_signal(wire).value_or(-1)==15);
      std::vector<int> direct_fronts;
      std::istringstream lines(snapshot(l));std::string line;
      while(std::getline(lines,line)){
          std::istringstream entry(line);char kind;int x,y,z,sx,sy,sz,sample;uint64_t sequence;
          if(!(entry>>kind>>x>>y>>z>>sx>>sy>>sz>>sequence>>sample)||kind!='E')continue;
          if(Key(x,y,z)==Key(receiver.x,receiver.y,receiver.z)&&
             Key(sx,sy,sz)==Key(wire.x,wire.y,wire.z))direct_fronts.push_back(sample);
      }
      // При обратном порядке новый источник включается раньше старого спада:
      // это не должно создавать ложные фронты провода.
      // После переноса наблюдателей в общую очередь порядок определяется
      // назначением, а не положением первого наблюдателя на оси.
      assert(direct_fronts==std::vector<int>({0,15}));
      receiver_loaded=true;
      l.step(world);
      assert(l.pending_neighbor_deliveries()==0u);
      ++observer_midtick_cases;
  }
  printf("observer intra-tick wire fronts: %u axis/restart/event-order scenarios\n",observer_midtick_cases);
  // Два датчика света одновременно меняют выход: спад перед подъёмом
  // обязан дать два NC от провода, хотя окончательная мощность прежняя.
  unsigned daylight_midtick_cases=0;
  for(bool z_axis:{false,true})for(bool reverse:{false,true})for(bool restart:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 wire{0,95,0};
      const glm::ivec3 delta=z_axis?glm::ivec3(0,0,1):glm::ivec3(1,0,0);
      const glm::ivec3 first=wire-delta,second=wire+delta;
      const glm::ivec3 falling=reverse?second:first,rising=reverse?first:second;
      const glm::ivec3 receiver=wire+glm::ivec3(0,-1,0);
      auto put=[&](glm::ivec3 p,Block_Types type,uint8_t meta=0){w.put(p.x,p.y,p.z,type,meta);};
      put(falling,Block_Types::Copper_Daylight,15);
      put(rising,Block_Types::Copper_Daylight,0);
      put(wire,Block_Types::Copper_Wire);
      put(receiver,Block_Types::Repeater,2u);
      for(auto p:{falling,rising,wire,receiver})l.track(p);
      bool transition=false,receiver_loaded=true;
      auto world=w.access();
      world.daylight_signal=[&](glm::ivec3 pos,bool){
          if(!transition)return pos==falling?15:0;
          return pos==falling?0:15;
      };
      world.loaded=[&](int x,int y,int z){return receiver_loaded||glm::ivec3(x,y,z)!=receiver;};
      l.step(world);
      assert(l.wire_signal(wire).value_or(-1)==15);
      // Датчик пересчитывает день один раз в 20 тиков. Сохраняем
      // обычную сетку событий, затем выгружаем только приёмник.
      for(int tick=0;tick<19;++tick)l.step(world);
      if(restart)restore(l);
      receiver_loaded=false;
      transition=true;
      l.step(world); // Переключение обоих датчиков в рамках одного тика.
      assert(l.wire_signal(wire).value_or(-1)==15);
      std::vector<int> fronts;
      std::istringstream lines(snapshot(l));std::string line;
      while(std::getline(lines,line)){
          std::istringstream entry(line);char kind;int x,y,z,sx,sy,sz,sample;uint64_t seq;
          if(!(entry>>kind>>x>>y>>z>>sx>>sy>>sz>>seq>>sample)||kind!='E')continue;
          if(Key(x,y,z)==Key(receiver.x,receiver.y,receiver.z)&&
             Key(sx,sy,sz)==Key(wire.x,wire.y,wire.z))fronts.push_back(sample);
      }
      // Координатная очередность датчиков — сначала -X/-Z, затем +X/+Z.
      // При обратном порядке новый источник включается до отключения старого.
      const std::vector<int> expected=reverse?std::vector<int>{}:std::vector<int>{0,15};
      if(fronts!=expected){
          fprintf(stderr,"daylight midtick case axis=%d reverse=%d restart=%d, fronts:",
                  z_axis,reverse,restart);
          for(int v:fronts)fprintf(stderr," %d",v);
          fprintf(stderr,"\n");
      }
      assert(fronts==expected);
      receiver_loaded=true;
      l.step(world);
      assert(l.pending_neighbor_deliveries()==0u);
      ++daylight_midtick_cases;
  }
  printf("daylight intra-tick wire fronts: %u axis/order/restart scenarios\n",daylight_midtick_cases);
  // Одновременное отпускание двух кнопок не должно схлопывать два
  // промежуточных фронта на общем проводе: 15 -> 14 -> 0.
  // Второй источник питает линию через один провод и потому слабее.
  unsigned button_midtick_cases=0;
  for(bool along_z:{false,true})for(int sign:{-1,1})for(bool restarted:{false,true})
  for(bool material_button:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 base{0,105,0};
      const glm::ivec3 direction=along_z?glm::ivec3(0,0,sign):glm::ivec3(sign,0,0);
      const auto strong=base-direction,weak=base+direction*2;
      const auto bridge=base+direction,receiver=base+glm::ivec3(0,-1,0);
      const auto put=[&](glm::ivec3 p,Block_Types t,uint8_t meta=0){w.put(p.x,p.y,p.z,t,meta);};
      // Булыжная кнопка (id 408) имеет тот же короткий таймер,
      // что и базовая каменная кнопка, но хранит нажатие в метаданных.
      const Block_Types strong_type=material_button?static_cast<Block_Types>(408):Block_Types::Button;
      put(strong,strong_type);put(weak,Block_Types::Button);
      put(base,Block_Types::Copper_Wire);put(bridge,Block_Types::Copper_Wire);
      put(receiver,Block_Types::Repeater,2u);
      for(const auto p:{strong,weak,base,bridge,receiver})l.track(p);
      bool receiver_loaded=true;
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){return receiver_loaded||glm::ivec3(x,y,z)!=receiver;};
      l.step(world); // Регистрируем получателя до выгрузки.
      assert(l.interact(world,strong));assert(l.interact(world,weak));
      for(int tick=0;tick<19;++tick)l.step(world);
      if(material_button){
          assert(w.t(strong.x,strong.y,strong.z)==strong_type);
          assert((w.me(strong.x,strong.y,strong.z)&Block_Meta::active_bit)!=0u);
      }else assert(w.t(strong.x,strong.y,strong.z)==Block_Types::Button_Pressed);
      assert(w.t(weak.x,weak.y,weak.z)==Block_Types::Button_Pressed);
      assert(l.wire_signal(base).value_or(-1)==15);
      if(restarted)restore(l);
      receiver_loaded=false;
      l.step(world); // Обе кнопки отпускаются в одном тике.
      assert(l.wire_signal(base).value_or(-1)==0);
      assert(w.t(strong.x,strong.y,strong.z)==strong_type);
      assert((w.me(strong.x,strong.y,strong.z)&Block_Meta::active_bit)==0u);
      std::vector<int> fronts;
      std::istringstream lines(snapshot(l));std::string line;
      while(std::getline(lines,line)){
          std::istringstream entry(line);char kind;int x,y,z,sx,sy,sz,sample;uint64_t sequence;
          if(!(entry>>kind>>x>>y>>z>>sx>>sy>>sz>>sequence>>sample)||kind!='E')continue;
          if(Key(x,y,z)==Key(receiver.x,receiver.y,receiver.z)&&
             Key(sx,sy,sz)==Key(base.x,base.y,base.z))fronts.push_back(sample);
      }
      // Первой была нажата сильная кнопка, поэтому независимо от координат
      // первым приходит спад 15 -> 14; затем слабый источник даёт 14 -> 0.
      const auto expected=std::vector<int>{14,0,0};
      if(fronts!=expected){
          fprintf(stderr,"button midtick axis=%d sign=%d restart=%d: ",along_z,sign,restarted);
          for(const int level:fronts)fprintf(stderr,"%d ",level);
          fprintf(stderr,"\n");
      }
      assert(fronts==expected);
      receiver_loaded=true;l.step(world);
      assert(l.pending_neighbor_deliveries()==0u);
      ++button_midtick_cases;
  }
  printf("button release intra-tick wire fronts: %u axis/mirror/restart/material scenarios\n",button_midtick_cases);
  // Планировщик: при одинаковом времени отпускания порядок назначений
  // важнее координат. Проверяем зеркальные оси и перезапуск во время таймера.
  unsigned button_fifo_cases=0;
  for(bool z_axis:{false,true})for(int sign:{-1,1})
  for(bool reverse_press:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 a{0,120,0};
      const glm::ivec3 b=z_axis?glm::ivec3(0,120,3*sign):glm::ivec3(3*sign,120,0);
      w.put(a.x,a.y,a.z,Block_Types::Button);
      w.put(b.x,b.y,b.z,Block_Types::Button);
      l.track(a);l.track(b);
      const auto first=reverse_press?b:a,second=reverse_press?a:b;
      auto world=w.access();
      assert(l.interact(world,first));assert(l.interact(world,second));
      std::vector<Key> releases;
      auto write=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Button)releases.emplace_back(x,y,z);
          write(x,y,z,t,m);
      };
      for(int tick=0;tick<20;++tick){
          if(restarted&&tick==8)restore(l);
          l.step(world);
      }
      assert((releases==std::vector<Key>{Key(first.x,first.y,first.z),
                                         Key(second.x,second.y,second.z)}));
      assert(w.t(a.x,a.y,a.z)==Block_Types::Button);
      assert(w.t(b.x,b.y,b.z)==Block_Types::Button);
      ++button_fifo_cases;
  }
  printf("button same-tick scheduled FIFO: %u axis/mirror/press-order/restart cases\n",button_fifo_cases);

  // Деревянные кнопки держат питание 30 тиков, каменные — 20.
  // Проверяем не только таймер, но и сохранение остатка импульса.
  unsigned button_material_cases=0;
  for(bool restarted:{false,true})for(int wood_id:{270,302})
  for(int stone_id:{159,408}){
      W w;Logic_Manager l;
      const glm::ivec3 wood{0,140,0},stone{6,140,0};
      const auto wood_t=static_cast<Block_Types>(wood_id);
      const auto stone_t=static_cast<Block_Types>(stone_id);
      w.put(wood.x,wood.y,wood.z,wood_t);
      w.put(stone.x,stone.y,stone.z,stone_t);
      l.track(wood);l.track(stone);
      const auto world=w.access();
      assert(l.interact(world,wood));assert(l.interact(world,stone));
      for(int tick=1;tick<=30;++tick){
          if(restarted&&(tick==10||tick==25))restore(l);
          l.step(world);
          const auto wood_active=(w.me(wood.x,wood.y,wood.z)&Block_Meta::active_bit)!=0u;
          const auto stone_active=w.t(stone.x,stone.y,stone.z)==Block_Types::Button_Pressed||
              (w.me(stone.x,stone.y,stone.z)&Block_Meta::active_bit)!=0u;
          assert(wood_active==(tick<30));
          assert(stone_active==(tick<20));
      }
      ++button_material_cases;
  }
  printf("button 20/30-tick materials: %u type/restart cases\n",button_material_cases);

  // Повреждённые записи с порядком тиков отклоняются транзакционно.
  const std::vector<std::string> invalid_button_snapshots={
      "OC_COPPER 7 3 0 0\nN 0 0 0\nB 0 0 0 20 3\nEND\n", // будущий seq
      "OC_COPPER 7 3 0 0\nN 0 0 0\nB 0 0 0 31 1\nEND\n", // слишком долго
      "OC_COPPER 7 3 0 0\nN 0 0 0\nN 1 0 0\nB 0 0 0 20 1\nB 1 0 0 20 1\nEND\n", // дубликат seq
      "OC_COPPER 7 3 0 0\nN 0 0 0\nB 0 0 0 20\nEND\n" // усечённая запись
  };
  for(const auto& invalid:invalid_button_snapshots){
      Logic_Manager l;
      const auto initial=snapshot(l);
      std::istringstream in(invalid);
      assert(!l.load(in));
      assert(snapshot(l)==initial);
  }
  // Обратная совместимость с OC_COPPER 6: несуществовавший порядковый
  // номер формируется один раз при миграции и далее сохраняется в v7.
  {
      Logic_Manager legacy;
      std::istringstream in("OC_COPPER 6 5 0 0\nN 0 0 0\nB 0 0 0 17\nEND\n");
      assert(legacy.load(in));
      const auto data=snapshot(legacy);
      assert(data.find("OC_COPPER 8 ")==0);
      restore(legacy);
      assert(snapshot(legacy)==data);
  }
  printf("button sequence snapshot validation: %zu malformed cases, legacy v6 migration PASS\n",
         invalid_button_snapshots.size());


  // Тики разных устройств должны иметь ОБЩИЙ порядок: сначала время,
  // затем приоритет и номер назначения. Здесь оба события уже наступили.
  // У компаратора и кнопки одинаковый приоритет 0, поэтому решает FIFO;
  // у повторителя приоритет -1, и он опережает кнопку независимо от FIFO.
  unsigned mixed_scheduled_cases=0;
  for(bool repeater:{false,true})for(bool button_first:{false,true})
  for(bool mirror:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 button{mirror?-6:6,160,0};
      const glm::ivec3 device{0,160,0};
      w.put(button.x,button.y,button.z,Block_Types::Button_Pressed);
      w.put(device.x,device.y,device.z,
            repeater?Block_Types::Repeater:Block_Types::Copper_Meter,1u);
      w.put(-1,160,0,Block_Types::Lever_On);
      const unsigned device_type=static_cast<unsigned>(
          repeater?Block_Types::Repeater_On:Block_Types::Copper_Meter);
      const int device_priority=repeater?-1:0;
      const uint64_t button_sequence=button_first?1u:2u;
      const uint64_t device_sequence=button_first?2u:1u;
      std::ostringstream out;
      out<<"OC_COPPER 7 4 0 0\n"
         <<"N "<<button.x<<" "<<button.y<<" "<<button.z<<"\n"
         <<"N "<<device.x<<" "<<device.y<<" "<<device.z<<"\n"
         <<"B "<<button.x<<" "<<button.y<<" "<<button.z<<" 1 "<<button_sequence<<"\n"
         <<(repeater?"D ":"M ")<<device.x<<" "<<device.y<<" "<<device.z
         <<" 1 "<<device_type<<" "<<device_priority<<" "<<device_sequence<<"\nEND\n";
      std::istringstream in(out.str());assert(l.load(in));
      if(restarted)restore(l);
      auto world=w.access();
      world.container_signal=[&](glm::ivec3){return std::optional<int>(15);};
      std::vector<Key> order;
      auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t meta){
          if(glm::ivec3(x,y,z)==button&&t==Block_Types::Button)
              order.emplace_back(x,y,z);
          if(glm::ivec3(x,y,z)==device &&
             (t==Block_Types::Repeater_On || t==Block_Types::Copper_Meter))
              order.emplace_back(x,y,z);
          original(x,y,z,t,meta);
      };
      l.step(world);
      const bool device_first=repeater||!button_first;
      const std::vector<Key> expected=device_first
          ?std::vector<Key>{Key(device.x,device.y,device.z),Key(button.x,button.y,button.z)}
          :std::vector<Key>{Key(button.x,button.y,button.z),Key(device.x,device.y,device.z)};
      if(order!=expected){
          fprintf(stderr,"mixed scheduled: repeater=%d button_first=%d mirror=%d restart=%d; size=%zu\n",
                  repeater,button_first,mirror,restarted,order.size());
      }
      assert(order==expected);
      ++mixed_scheduled_cases;
  }
  printf("mixed scheduled queue: %u comparator/repeater/button FIFO/priority/restart cases\n",
         mixed_scheduled_cases);

  // Порядок меняет не только лог, но и результат чтения входа компаратора:
  // если кнопка отпущена первой, компаратор в этом же тике увидит 0.
  unsigned comparator_input_order_cases=0;
  for(bool button_first:{false,true})for(bool reversed:{false,true})
  for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const int direction=reversed?-1:1;
      const glm::ivec3 meter{0,175,0},button{-direction,175,0};
      const uint8_t facing=reversed?3u:1u;
      w.put(meter.x,meter.y,meter.z,Block_Types::Copper_Meter,facing);
      w.put(button.x,button.y,button.z,Block_Types::Button_Pressed);
      const uint64_t button_seq=button_first?1u:2u, meter_seq=button_first?2u:1u;
      std::ostringstream out;
      out<<"OC_COPPER 7 4 0 0\n"
         <<"N "<<meter.x<<" "<<meter.y<<" "<<meter.z<<"\n"
         <<"N "<<button.x<<" "<<button.y<<" "<<button.z<<"\n"
         <<"B "<<button.x<<" "<<button.y<<" "<<button.z<<" 1 "<<button_seq<<"\n"
         <<"M "<<meter.x<<" "<<meter.y<<" "<<meter.z<<" 1 "
         <<unsigned(Block_Types::Copper_Meter)<<" 0 "<<meter_seq<<"\nEND\n";
      std::istringstream in(out.str());assert(l.load(in));
      if(restarted)restore(l);
      l.step(w.access());
      const int output=w.me(meter.x,meter.y,meter.z)>>4;
      if(output!=(button_first?0:15))
          fprintf(stderr,"comparator input ordering error: button_first=%d, reverse=%d, output=%d\n",
                  button_first,reversed,output);
      assert(output==(button_first?0:15));
      assert(w.t(button.x,button.y,button.z)==Block_Types::Button);
      ++comparator_input_order_cases;
  }
  printf("same-tick comparator reads: %u priority/FIFO/input/restart cases\n",comparator_input_order_cases);

  // Наблюдатель и компаратор назначены на один игровой тик.
  // При равном приоритете 0 компаратор должен читать состояние после
  // наблюдателя, только если импульс наблюдателя был назначен раньше.
  unsigned observer_meter_fifo_cases=0;
  for(bool mirror:{false,true})for(bool rising:{false,true})
  for(bool observer_first:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 observer{0,190,0};
      const glm::ivec3 meter{mirror?1:-1,190,0};
      const uint8_t observer_meta=static_cast<uint8_t>((mirror?3u:1u)|(rising?0u:Block_Meta::active_bit));
      const uint8_t meter_meta=static_cast<uint8_t>((mirror?1u:3u)|(rising?0u:0xF0u));
      w.put(observer.x,observer.y,observer.z,Block_Types::Observer,observer_meta);
      w.put(meter.x,meter.y,meter.z,Block_Types::Copper_Meter,meter_meta);
      std::ostringstream data;
      data<<"OC_COPPER 8 6 0 0\n"
          <<"N "<<observer.x<<" "<<observer.y<<" "<<observer.z<<"\n"
          <<"N "<<meter.x<<" "<<meter.y<<" "<<meter.z<<"\n"
          <<"O "<<observer.x<<" "<<observer.y<<" "<<observer.z<<" 1 "<<(observer_first?1:2)<<"\n"
          <<"M "<<meter.x<<" "<<meter.y<<" "<<meter.z<<" 1 "
          <<unsigned(Block_Types::Copper_Meter)<<" 0 "<<(observer_first?2:1)<<"\nEND\n";
      std::istringstream in(data.str());assert(l.load(in));
      if(restarted)restore(l);
      l.step(w.access());
      const int output=w.me(meter.x,meter.y,meter.z)>>4;
      const int expected=(observer_first==rising)?15:0;
      if(output!=expected)fprintf(stderr,"observer/meter FIFO mirror=%d rising=%d observer_first=%d restart=%d output=%d expected=%d\n",
                                  mirror,rising,observer_first,restarted,output,expected);
      assert(output==expected);
      assert(((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)!=0u)==rising);
      ++observer_meter_fifo_cases;
  }
  printf("observer/meter shared queue: %u polarity/FIFO/mirror/restart cases\n",observer_meter_fifo_cases);

  // Наблюдатель и кнопка: запись исходящих событий должна следовать FIFO
  // вне зависимости от геометрии. У наблюдателя нормальный приоритет 0.
  unsigned observer_button_fifo_cases=0;
  for(bool observer_first:{false,true})for(bool mirror:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 observer{mirror?2:-2,195,0},button{-observer.x,195,0};
      w.put(observer.x,observer.y,observer.z,Block_Types::Observer,1);
      w.put(button.x,button.y,button.z,Block_Types::Button_Pressed);
      std::ostringstream data;
      data<<"OC_COPPER 8 5 0 0\n"
          <<"N "<<observer.x<<" "<<observer.y<<" "<<observer.z<<"\n"
          <<"N "<<button.x<<" "<<button.y<<" "<<button.z<<"\n"
          <<"O "<<observer.x<<" "<<observer.y<<" "<<observer.z<<" 1 "<<(observer_first?1:2)<<"\n"
          <<"B "<<button.x<<" "<<button.y<<" "<<button.z<<" 1 "<<(observer_first?2:1)<<"\nEND\n";
      std::istringstream in(data.str());assert(l.load(in));
      if(restarted)restore(l);
      auto world=w.access();
      std::vector<Key> changed;
      auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Observer||t==Block_Types::Button)changed.emplace_back(x,y,z);
          original(x,y,z,t,m);
      };
      l.step(world);
      std::vector<Key> expected=observer_first
        ?std::vector<Key>{Key(observer.x,observer.y,observer.z),Key(button.x,button.y,button.z)}
        :std::vector<Key>{Key(button.x,button.y,button.z),Key(observer.x,observer.y,observer.z)};
      assert(changed==expected);
      ++observer_button_fifo_cases;
  }
  printf("observer/button shared queue: %u FIFO/mirror/restart cases\n",observer_button_fifo_cases);

  // Новый формат отклоняет повреждённые очереди. Ошибка не должна
  // частично перезаписать работающий мир или уже назначенные события.
  const std::vector<std::string> invalid_observer_snapshots={
      "OC_COPPER 8 3 0 0\nN 0 0 0\nO 0 0 0 1 3\nEND\n",
      "OC_COPPER 8 3 0 0\nN 0 0 0\nO 0 0 0 3 1\nEND\n",
      "OC_COPPER 8 3 0 0\nN 0 0 0\nO 0 0 0 1\nEND\n",
      "OC_COPPER 8 3 0 0\nN 0 0 0\nN 1 0 0\nO 0 0 0 1 1\nB 1 0 0 1 1\nEND\n",
  };
  for(const auto& bad:invalid_observer_snapshots){
      Logic_Manager candidate;candidate.track({2,0,0});
      const auto prior=snapshot(candidate);
      std::istringstream in(bad);assert(!candidate.load(in));
      assert(snapshot(candidate)==prior);
  }
  // Формат v7 не содержал порядковый номер O. При миграции
  // сохраняется оставшаяся длительность, а новая запись получает sequence.
  {
      Logic_Manager legacy;
      std::istringstream in("OC_COPPER 7 4 0 0\nN 0 0 0\nO 0 0 0 2\nEND\n");
      assert(legacy.load(in));
      const auto saved=snapshot(legacy);
      assert(saved.find("OC_COPPER 8 ")==0);
      assert(saved.find("O 0 0 0 2 4\n")!=std::string::npos);
      restore(legacy);
      assert(snapshot(legacy)==saved);
  }
  printf("observer snapshot v8: %zu malformed records rejected, legacy v7 migration PASS\n",
         invalid_observer_snapshots.size());

  // Выгруженный наблюдатель не тратит оставшиеся тики. После загрузки
  // он исполняет сохранённый импульс, сохраняя его двухтиковую длительность.
  unsigned observer_unload_cases=0;
  for(bool restart_before:{false,true})for(bool restart_after:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 observer{0,202,0};
      w.put(observer.x,observer.y,observer.z,Block_Types::Observer,1u);
      std::istringstream in("OC_COPPER 8 3 0 0\nN 0 202 0\nO 0 202 0 2 1\nEND\n");
      assert(l.load(in));
      bool loaded=false;
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){return loaded||glm::ivec3(x,y,z)!=observer;};
      for(int step=0;step<3;++step)l.step(world);
      assert((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)==0u);
      if(restart_before)restore(l);
      loaded=true;
      l.step(world);assert((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)==0u);
      if(restart_after)restore(l);
      l.step(world);assert((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)!=0u);
      l.step(world);assert((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)!=0u);
      l.step(world);assert((w.me(observer.x,observer.y,observer.z)&Block_Meta::active_bit)==0u);
      ++observer_unload_cases;
  }
  printf("observer unloaded scheduled ticks: %u restart/reload cases\n",observer_unload_cases);

  // Приоритет -1 повторителя выше нормального 0 у наблюдателя,
  // даже если наблюдатель получил более ранний sequence.
  unsigned observer_repeater_priority_cases=0;
  for(bool mirror:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 observer{mirror?5:-5,208,0};
      const glm::ivec3 repeater{-observer.x,208,0};
      w.put(observer.x,observer.y,observer.z,Block_Types::Observer,1u);
      w.put(repeater.x,repeater.y,repeater.z,Block_Types::Repeater,1u);
      w.put(repeater.x-1,repeater.y,repeater.z,Block_Types::Lever_On);
      std::ostringstream data;
      data<<"OC_COPPER 8 4 0 0\n"
          <<"N "<<observer.x<<" "<<observer.y<<" "<<observer.z<<"\n"
          <<"N "<<repeater.x<<" "<<repeater.y<<" "<<repeater.z<<"\n"
          <<"O "<<observer.x<<" "<<observer.y<<" "<<observer.z<<" 1 1\n"
          <<"D "<<repeater.x<<" "<<repeater.y<<" "<<repeater.z<<" 1 "
          <<unsigned(Block_Types::Repeater_On)<<" -1 2\nEND\n";
      std::istringstream in(data.str());assert(l.load(in));
      if(restarted)restore(l);
      auto world=w.access();
      std::vector<Key> changed;
      auto original=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          if(t==Block_Types::Observer||t==Block_Types::Repeater_On)changed.emplace_back(x,y,z);
          original(x,y,z,t,m);
      };
      l.step(world);
      assert(changed==std::vector<Key>({Key(repeater.x,repeater.y,repeater.z),
                                        Key(observer.x,observer.y,observer.z)}));
      ++observer_repeater_priority_cases;
  }
  printf("observer/repeater scheduled priority: %u mirrored/restart cases\n",
         observer_repeater_priority_cases);

  // Повреждённый мир с уже включённым наблюдателем, но без таймера:
  // выход не должен остаться навсегда активным.
  {
      W w;Logic_Manager l;
      w.put(0,211,0,Block_Types::Observer,static_cast<uint8_t>(1u|Block_Meta::active_bit));
      l.track({0,211,0});
      l.step(w.access());
      l.step(w.access());
      assert((w.me(0,211,0)&Block_Meta::active_bit)==0u);
  }

  // Поршневые block events выполняются ПОСЛЕ мгновенных потребителей,
  // даже когда координаты основания поршня меньше координат лампы.
  // Предыдущая версия смешивала оба типа событий в одном обходе m_nodes.
  unsigned piston_block_phase_cases=0;
  for(bool mirror:{false,true})for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      const int px=mirror?20:0, lx=mirror?0:20;
      w.put(px,240,0,Block_Types::Piston,1);
      w.put(px+1,240,0,Block_Types::Stone);
      w.put(px,241,0,Block_Types::Lever_On);
      w.put(lx,240,0,Block_Types::Copper_Lamp);
      w.put(lx,241,0,Block_Types::Lever_On);
      for(auto p:{glm::ivec3(px,240,0),{px,241,0},{lx,240,0},{lx,241,0}})l.track(p);
      if(restarted)restore(l);
      std::vector<char> changes;
      auto world=w.access();
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t meta){
          if(glm::ivec3(x,y,z)==glm::ivec3(lx,240,0)&&t==Block_Types::Copper_Lamp_On)
              changes.push_back('L');
          if(glm::ivec3(x,y,z)==glm::ivec3(px+1,240,0)&&t==Block_Types::Piston_Head)
              changes.push_back('P');
          w.put(x,y,z,t,meta);
      };
      l.step(world);
      assert(w.t(lx,240,0)==Block_Types::Copper_Lamp_On);
      assert(w.t(px+1,240,0)==Block_Types::Piston_Head);
      assert((changes==std::vector<char>{'L','P'}));
      ++piston_block_phase_cases;
  }
  printf("piston block-event phase: %u mirrored/restart cases\n",piston_block_phase_cases);
  // Новый поршневой event может появиться после выполнения другого event.
  // Нижний по координатам поршень B уже проверен до движения A, поэтому
  // без добавления NC в активную очередь B пропустит текущий игровой тик.
  unsigned nested_piston_event_cases=0;
  for(bool restored:{false,true})for(bool reversed:{false,true}){
      W w;Logic_Manager l;
      const int sign=reversed?-1:1;
      const glm::ivec3 a{5*sign,280,0};
      const glm::ivec3 b{3*sign,280,1};
      const glm::ivec3 dir{-sign,0,0};
      // B изначально не имеет QC, но должен проснуться при переносе камня.
      w.put(a.x,a.y,a.z,Block_Types::Piston,sign==1?3u:1u);
      w.put(b.x,b.y,b.z,Block_Types::Piston,2u);
      w.put(a.x+dir.x,a.y,a.z,Block_Types::Stone);
      l.track(a);l.track(b);
      l.step(w.access());
      assert((w.me(b.x,b.y,b.z)&Block_Meta::active_bit)==0u);
      if(restored){std::ostringstream saved;l.save(saved);std::istringstream in(saved.str());Logic_Manager fresh;assert(fresh.load(in));l=std::move(fresh);}
      // QC для B появляется только в виртуальной клетке над ним.
      // Изменение диагонального блока не будит B непосредственно.
      w.put(b.x+sign,b.y+1,b.z,Block_Types::Lever_On);
      // A движется после включения собственного рычага.
      w.put(a.x,a.y+1,a.z,Block_Types::Lever_On);
      l.step(w.access());
      assert((w.me(a.x,a.y,a.z)&Block_Meta::active_bit)!=0u);
      assert(w.t(b.x,b.y,b.z-1)==Block_Types::Stone);
      assert((w.me(b.x,b.y,b.z)&Block_Meta::active_bit)!=0u);
      assert(w.t(b.x,b.y,b.z+1)==Block_Types::Piston_Head);
      ++nested_piston_event_cases;
  }

  // Три поршня: каждый следующий просыпается от перемещения предыдущего.
  // Новые block events должны попадать в тот же FIFO-проход без сортировки XYZ.
  for(bool restarted:{false,true}){
      W w;Logic_Manager l;
      w.put(9,300,0,Block_Types::Piston,3u); // A -> запад
      w.put(8,300,0,Block_Types::Stone);
      w.put(7,300,1,Block_Types::Piston,2u); // B -> юг
      w.put(7,300,2,Block_Types::Stone);
      w.put(7,300,4,Block_Types::Piston,1u); // C -> восток
      for(const glm::ivec3 base:{glm::ivec3{9,300,0},{7,300,1},{7,300,4}})l.track(base);
      l.step(w.access()); // Создание исходных снимков без QC
      if(restarted){std::ostringstream out;l.save(out);std::istringstream in(out.str());Logic_Manager copy;assert(copy.load(in));l=std::move(copy);}
      w.put(9,301,0,Block_Types::Lever_On); // Включить A
      w.put(8,301,1,Block_Types::Lever_On); // QC B
      w.put(8,301,4,Block_Types::Lever_On); // QC C
      int head_writes=0;
      auto world=w.access();
      auto original_write=world.write;
      world.write=[&](int x,int y,int z,Block_Types t,uint8_t meta){
          if(t==Block_Types::Piston_Head)++head_writes;
          original_write(x,y,z,t,meta);
      };
      l.step(world);
      assert(head_writes==3); // Ни один поршень не исполняется дважды
      assert(w.t(8,300,0)==Block_Types::Piston_Head);
      assert(w.t(7,300,0)==Block_Types::Stone);
      assert(w.t(7,300,2)==Block_Types::Piston_Head);
      assert(w.t(7,300,3)==Block_Types::Stone);
      assert(w.t(8,300,4)==Block_Types::Piston_Head);
      l.step(world);l.step(world);
      assert(head_writes==3);
      ++nested_piston_event_cases;
  }
  // Проверяем последовательность обновлений прямой линии при движении поршня.
  // Конечный мир для пакетной записи не зависит от порядка, зато NC-события
  // подписанных устройств должны идти от дальнего блока к ближнему при толчке.
  unsigned piston_update_order_cases=0;
  for(uint8_t face=0;face<6;++face)for(int length:{1,3,6}){
      W w;Logic_Manager l;
      const glm::ivec3 base{420,420,420};
      const glm::ivec3 dir=dirs[face];
      const glm::ivec3 side=(dir.x==0)?glm::ivec3{1,0,0}:glm::ivec3{0,0,1};
      w.put(base.x,base.y,base.z,Block_Types::Piston,face);
      w.put(base.x-side.x,base.y-side.y,base.z-side.z,Block_Types::Lever_On);
      l.track(base);l.track(base-side);
      for(int i=1;i<=length;++i){
          const auto p=base+dir*i;
          w.put(p.x,p.y,p.z,Block_Types::Stone);
      }
      std::vector<glm::ivec3> writes;
      auto a=w.access();
      a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits){writes.push_back(e.pos);w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);}
      };
      l.step(a);
      assert(writes.size()==size_t(length+2));
      // Сначала дальний перенос, затем остальные позиции прямой цепочки,
      // после них основание. Сохраняем относительный порядок в шести ориентациях.
      for(int i=0;i<length+1;++i)
          assert(writes[size_t(i)]==base+dir*(length+1-i));
      assert(writes.back()==base);
      assert(w.t((base+dir).x,(base+dir).y,(base+dir).z)==Block_Types::Piston_Head);
      assert(w.t((base+dir*(length+1)).x,(base+dir*(length+1)).y,
                 (base+dir*(length+1)).z)==Block_Types::Stone);
      ++piston_update_order_cases;
  }
  printf("piston straight-line update order: %u cases\n",piston_update_order_cases);
  // Втягивание липкого поршня должно обновлять ближнюю к основанию
  // позицию раньше дальней; при любом направлении основание — последнее.
  unsigned piston_retraction_order_cases=0;
  for(uint8_t face=0;face<6;++face)for(bool batch:{false,true}){
      W w;Logic_Manager l;
      const glm::ivec3 base{520,500,520},dir=dirs[face];
      const glm::ivec3 side=dir.x==0?glm::ivec3{1,0,0}:glm::ivec3{0,0,1};
      w.put(base.x,base.y,base.z,Block_Types::Sticky_Piston,face);
      w.put((base-side).x,(base-side).y,(base-side).z,Block_Types::Lever_On);
      w.put((base+dir).x,(base+dir).y,(base+dir).z,Block_Types::Stone);
      l.track(base);l.track(base-side);
      auto a=w.access();
      if(batch)a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits)w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);
      };
      l.step(a);l.step(a);l.step(a);
      w.put((base-side).x,(base-side).y,(base-side).z,Block_Types::Lever);
      std::vector<glm::ivec3> writes;
      auto original=a.write;
      a.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          writes.push_back({x,y,z});original(x,y,z,t,m);
      };
      a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits){writes.push_back(e.pos);w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);}
      };
      if(!batch)a.write_batch={};
      l.step(a);
      assert(w.t((base+dir).x,(base+dir).y,(base+dir).z)==Block_Types::Stone);
      assert(w.t((base+dir*2).x,(base+dir*2).y,(base+dir*2).z)==Block_Types::Air);
      assert(writes.size()==3);
      assert(writes[0]==base+dir);
      assert(writes[1]==base+dir*2);
      assert(writes[2]==base);
      ++piston_retraction_order_cases;
  }
  printf("sticky piston retraction update order: %u cases\n",piston_retraction_order_cases);
  // Проверяем именно журнал NC, а не только порядок пакетной записи.
  // Получатели временно выгружены: уведомления остаются в сохранении,
  // что позволяет сравнить последовательности по номерам назначения.
  unsigned piston_nc_order_cases=0;
  for(int facing:{1,3})for(bool batch:{false,true}){
      W w;Logic_Manager l;
      const int sign=facing==1?1:-1;
      const glm::ivec3 base{600,460,600};
      w.put(base.x,base.y,base.z,Block_Types::Piston,static_cast<uint8_t>(facing));
      l.track(base);
      for(int i=1;i<=3;++i){
          const glm::ivec3 moved=base+glm::ivec3{sign*i,0,0};
          const glm::ivec3 recipient=moved+glm::ivec3{0,0,1};
          w.put(moved.x,moved.y,moved.z,Block_Types::Stone);
          w.put(recipient.x,recipient.y,recipient.z,Block_Types::Piston,2u);
          l.track(recipient);
      }
      l.step(w.access());
      w.put(base.x,base.y+1,base.z,Block_Types::Lever_On);
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){
          return !(y==base.y&&z==base.z+1&&
                   (x-base.x)*sign>=1&&(x-base.x)*sign<=3);
      };
      if(batch)world.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits)w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);
      };
      l.step(world);
      std::ostringstream out;l.save(out);
      std::istringstream lines(out.str());std::string line;
      std::map<int,uint64_t> first_delivery;
      while(std::getline(lines,line)){
          if(line.empty()||line[0]!='E')continue;
          char tag;int tx,ty,tz,sx,sy,sz;uint64_t seq;int strength;
          std::istringstream record(line);
          if(!(record>>tag>>tx>>ty>>tz>>sx>>sy>>sz>>seq>>strength))continue;
          if(ty!=base.y||tz!=base.z+1||sy!=base.y||sz!=base.z)continue;
          const int index=(sx-base.x)*sign;
          if(index>=1&&index<=3)
              first_delivery.emplace(index,seq);
      }
      assert(first_delivery.size()==3);
      assert(first_delivery.at(3)<first_delivery.at(2));
      assert(first_delivery.at(2)<first_delivery.at(1));
      ++piston_nc_order_cases;
  }
  printf("piston moved-block NC FIFO: %u cases\n",piston_nc_order_cases);
  printf("nested piston block events: %u scenarios\n",nested_piston_event_cases);

  // Порядок обхода боковых ветвей слизня: для равной глубины
  // публикация толчка идёт в обратном порядке их обнаружения.
  // Сравниваем пакетный writer и одиночные записи мира.
  unsigned slime_branch_order_cases=0;
  for(uint8_t face=0;face<6;++face)for(bool batch:{false,true}){
      const glm::ivec3 base{810,510,810},dir=dirs[face];
      // Для X приоритет +Z перед +Y, для Y — -X перед +Z,
      // для Z — +X перед +Y. Проверяем разные плоскости ветвления.
      const glm::ivec3 preferred=dir.x ? glm::ivec3{0,0,1} :
                                  dir.y ? glm::ivec3{-1,0,0} : glm::ivec3{1,0,0};
      const glm::ivec3 other=dir.y ? glm::ivec3{0,0,1} : glm::ivec3{0,1,0};
      const glm::ivec3 power=dir.y ? glm::ivec3{0,0,-1} : glm::ivec3{0,-1,0};
      W w;Logic_Manager l;
      w.put(base.x,base.y,base.z,Block_Types::Piston,face);
      w.put((base+power).x,(base+power).y,(base+power).z,Block_Types::Lever_On);
      w.put((base+dir).x,(base+dir).y,(base+dir).z,Block_Types::Slime_Block);
      for(const auto side:{preferred,other}){
          const auto p=base+dir+side;
          w.put(p.x,p.y,p.z,Block_Types::Stone);
      }
      l.track(base);l.track(base+power);
      std::vector<glm::ivec3> writes;
      auto a=w.access();
      a.write=[&](int x,int y,int z,Block_Types t,uint8_t m){
          writes.push_back({x,y,z});w.put(x,y,z,t,m);
      };
      if(batch)a.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits){writes.push_back(e.pos);w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);}
      };
      l.step(a);
      assert(w.t((base+dir*2+preferred).x,(base+dir*2+preferred).y,
                 (base+dir*2+preferred).z)==Block_Types::Stone);
      assert(w.t((base+dir*2+other).x,(base+dir*2+other).y,
                 (base+dir*2+other).z)==Block_Types::Stone);
      const auto early=std::find(writes.begin(),writes.end(),base+dir*2+preferred);
      const auto late=std::find(writes.begin(),writes.end(),base+dir*2+other);
      assert(early!=writes.end()&&late!=writes.end()&&early<late);
      ++slime_branch_order_cases;
  }
  printf("piston slime branch ordering: %u cases\n",slime_branch_order_cases);
  // NC от двух боковых ветвей тоже должны попадать в журнал
  // в том же порядке, что и опубликованные изменения клеток.
  unsigned slime_branch_nc_cases=0;
  for(int sign:{1,-1})for(bool batch:{false,true}){
      const glm::ivec3 base{950,570,950};
      const glm::ivec3 dir{sign,0,0};
      const glm::ivec3 front=base+dir;
      const glm::ivec3 zbranch{0,0,1},ybranch{0,1,0};
      const glm::ivec3 first_dst=front+dir+zbranch;
      const glm::ivec3 second_dst=front+dir+ybranch;
      const glm::ivec3 first_target=first_dst+dir;
      const glm::ivec3 second_target=second_dst+dir;
      W w;Logic_Manager l;
      w.put(base.x,base.y,base.z,Block_Types::Piston,sign==1?1u:3u);
      w.put(base.x,base.y-1,base.z,Block_Types::Lever);
      w.put(front.x,front.y,front.z,Block_Types::Slime_Block);
      for(const auto p:{front+zbranch,front+ybranch})w.put(p.x,p.y,p.z,Block_Types::Stone);
      for(const auto p:{first_target,second_target}){
          w.put(p.x,p.y,p.z,Block_Types::Piston,4u);
          l.track(p);
      }
      l.track(base);l.track(base+glm::ivec3{0,-1,0});
      // Сначала создаём снимки приёмников в загруженном мире.
      l.step(w.access());
      w.put(base.x,base.y-1,base.z,Block_Types::Lever_On);
      auto world=w.access();
      world.loaded=[&](int x,int y,int z){
          return glm::ivec3(x,y,z)!=first_target && glm::ivec3(x,y,z)!=second_target;
      };
      if(batch)world.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){
          for(const auto& e:edits)w.put(e.pos.x,e.pos.y,e.pos.z,e.type,e.meta);
      };
      l.step(world);
      std::ostringstream out;l.save(out);
      std::istringstream lines(out.str());std::string line;
      uint64_t first_seq=UINT64_MAX, second_seq=UINT64_MAX;
      while(std::getline(lines,line)){
          if(line.empty()||line[0]!='E')continue;
          char tag;int tx,ty,tz,sx,sy,sz,strength;uint64_t seq;
          std::istringstream record(line);
          if(!(record>>tag>>tx>>ty>>tz>>sx>>sy>>sz>>seq>>strength))continue;
          const auto src=glm::ivec3(sx,sy,sz),target=glm::ivec3(tx,ty,tz);
          if(src==first_dst&&target==first_target)first_seq=std::min(first_seq,seq);
          if(src==second_dst&&target==second_target)second_seq=std::min(second_seq,seq);
      }
      assert(first_seq!=UINT64_MAX&&second_seq!=UINT64_MAX&&first_seq<second_seq);
      ++slime_branch_nc_cases;
  }
  printf("piston slime side-branch NC FIFO: %u cases\n",slime_branch_nc_cases);


  // Временное электрическое состояние груза поршня: до приземления
  // конечная клетка уже хранит блок, но не проводит сигнал в сети.
  unsigned moving_overlay_cases=0;
  for(uint8_t face=0;face<6;++face)for(bool restore:{false,true}){
      const glm::ivec3 base{500,400,500},dir=dirs[face];
      const glm::ivec3 power=dir.y!=0?glm::ivec3{0,0,1}:glm::ivec3{0,1,0};
      const glm::ivec3 source=base+dir,dst=source+dir;
      W w;Logic_Manager logic;
      w.put(base.x,base.y,base.z,Block_Types::Piston,face);
      w.put(source.x,source.y,source.z,Block_Types::Stone,37);
      w.put((base+power).x,(base+power).y,(base+power).z,Block_Types::Lever_On);
      logic.track(base);logic.track(base+power);
      logic.step(w.access());
      assert(w.t(dst.x,dst.y,dst.z)==Block_Types::Stone);
      assert(logic.is_moving_piston_block(dst));
      assert(!logic.is_moving_piston_block(source));
      assert(!logic.is_moving_piston_block(base));
      auto moving=logic.moving_piston_block(dst);
      assert(moving&&moving->source==source&&moving->destination==dst&&
             moving->base==base&&moving->type==Block_Types::Stone&&
             moving->meta==37&&moving->progress==0.f);
      assert(!logic.moving_piston_block(base));
      if(restore){
          std::ostringstream saved;logic.save(saved);
          Logic_Manager next;std::istringstream input(saved.str());
          assert(next.load(input));logic=std::move(next);
          assert(logic.is_moving_piston_block(dst));
          assert(logic.moving_piston_block(dst)->type==Block_Types::Stone);
      }
      logic.step(w.access());
      assert(logic.is_moving_piston_block(dst));
      assert(logic.moving_piston_block(dst)->progress==.5f);
      logic.step(w.access());
      assert(!logic.is_moving_piston_block(dst));
      assert(!logic.moving_piston_block(dst));
      ++moving_overlay_cases;
  }
  // Липкий поршень: на обратном движении источник находится на два
  // блока впереди, а конечная клетка — перед основанием.
  for(bool restore:{false,true}){
      W w;Logic_Manager logic;
      const glm::ivec3 base{550,400,550},front{551,400,550},from{552,400,550};
      w.put(base.x,base.y,base.z,Block_Types::Sticky_Piston,1);
      w.put(front.x,front.y,front.z,Block_Types::Stone,41);
      w.put(base.x,base.y+1,base.z,Block_Types::Lever_On);
      logic.track(base);logic.track({base.x,base.y+1,base.z});
      logic.step(w.access());logic.step(w.access());logic.step(w.access());
      assert(w.t(from.x,from.y,from.z)==Block_Types::Stone);
      w.put(base.x,base.y+1,base.z,Block_Types::Lever);
      logic.step(w.access());
      auto moving=logic.moving_piston_block(front);
      assert(moving&&moving->source==from&&moving->destination==front&&
             moving->type==Block_Types::Stone&&moving->meta==41);
      if(restore){
          std::ostringstream snapshot;logic.save(snapshot);
          Logic_Manager next;std::istringstream in(snapshot.str());
          assert(next.load(in));logic=std::move(next);
          assert(logic.is_moving_piston_block(front));
      }
      logic.step(w.access());logic.step(w.access());
      assert(!logic.is_moving_piston_block(front));
      ++moving_overlay_cases;
  }
  // Движущийся активный наблюдатель не должен питать провод в конечной
  // клетке раньше приземления: это было видно уже в первом тике толчка.
  for(bool restore:{false,true}){
      W w;Logic_Manager logic;
      w.put(400,200,400,Block_Types::Piston,1u);
      w.put(400,201,400,Block_Types::Lever_On);
      w.put(401,200,400,Block_Types::Observer,static_cast<uint8_t>(3u|8u));
      w.put(403,200,400,Block_Types::Copper_Wire);
      for(const auto p:{glm::ivec3(400,200,400),glm::ivec3(400,201,400),
                        glm::ivec3(401,200,400),glm::ivec3(403,200,400)})logic.track(p);
      logic.step(w.access());
      assert(logic.is_moving_piston_block({402,200,400}));
      assert(logic.wire_signal({403,200,400})==0);
      if(restore){
          std::ostringstream saved;logic.save(saved);
          Logic_Manager next;std::istringstream in(saved.str());
          assert(next.load(in));logic=std::move(next);
      }
      logic.step(w.access());
      assert(logic.is_moving_piston_block({402,200,400}));
      assert(logic.wire_signal({403,200,400})==0);
      logic.step(w.access());
      assert(!logic.is_moving_piston_block({402,200,400}));
      assert(logic.wire_signal({403,200,400})==15);
      ++moving_overlay_cases;
  }
  // Загруженный после рестарта мир не должен проигрывать перенос второй раз.
  // Если базу успели удалить, переходное состояние и его индекс очищаются.
  {
      W w;Logic_Manager logic;
      w.put(420,220,420,Block_Types::Piston,1);
      w.put(421,220,420,Block_Types::Stone);
      w.put(420,221,420,Block_Types::Lever_On);
      logic.track({420,220,420});logic.track({420,221,420});
      logic.step(w.access());
      std::ostringstream saved;logic.save(saved);
      Logic_Manager next;std::istringstream in(saved.str());assert(next.load(in));
      assert(next.is_moving_piston_block({422,220,420}));
      w.put(420,220,420,Block_Types::Air);
      next.step(w.access());
      assert(!next.is_moving_piston_block({422,220,420}));
      assert(next.moving_piston_count()==0);
      ++moving_overlay_cases;
  }
  printf("moving piston overlay (six directions, reload, sticky): %u scenarios\n",moving_overlay_cases);

  puts("copper logic C++ smoke: OK (wire, walls, doors, observer, piston, sticky, chunk boundary)");
}
