// Measurements taken with the Java Edition 26.4.1 GameTest tick function.
// Command updates are distinct from hand placement and world discovery.
#include "commands/Copper_Block_State.h"
// Exact command shape and local topology transitions measured against the
// Java 26.4.1 command-state controls. Separate entry for sanitizer harnesses.
static void test_copper_command_wire_shapes(int& total,int& passed){
 using B=Block_Types;
 using Copper_Wire_Topology::dot_bit;
 auto parse=[](std::string_view text){
  return Copper_Block_State::parse(text,[](std::string_view name)->std::optional<B>{
   if(name=="native_copper_wire")return B::Copper_Wire;return {};
  });
 };
 for(unsigned i=0;i<Glazed_Tiles::java_names.size();++i){
    constexpr std::string_view dirs[]{"north","east","south","west"};
    const auto name=std::string("minecraft:")+std::string(Glazed_Tiles::java_names[i]);
    for(unsigned d=0;d<4;++d){
        const auto got=parse(name+"[facing="+std::string(dirs[d])+"]");
        check(got&&unsigned(got->type)==Glazed_Tiles::first+i&&got->mask==3&&got->meta==d,
              "glazed alias accepts exact horizontal facing",total,passed);
    }
    check(!parse(name+"[facing=up]")&&!parse(name+"[facing=north,facing=south]"),
          "glazed rejects vertical and duplicate facing",total,passed);
 }
 const auto implicit=parse("minecraft:redstone_wire"),alias=parse("redstone_wire"),
   native=parse("native_copper_wire"),
   dot=parse("minecraft:redstone_wire[west=none,south=none,north=none,east=none]"),
   cross=parse("minecraft:redstone_wire[north=side,east=side,south=side,west=side]");
 check(implicit&&alias&&native&&dot&&cross&&implicit->meta==dot_bit&&alias->meta==dot_bit&&
       native->meta==0&&!native->wire_arms&&!implicit->wire_arms&&implicit->mask==0&&
       dot->meta==dot_bit&&dot->wire_arms==uint8_t(0)&&cross->meta==0&&cross->wire_arms==uint8_t(15),
       "Java command dust point versus native cross and explicit complete sides",total,passed);
 for(auto bad:{"redstone_wire[north=side]","redstone_wire[north=up,east=side,south=side,west=side]",
       "redstone_wire[north=side,east=none,south=none,west=none]",
       "redstone_wire[north=none,north=none,south=none,west=none]",
       "redstone_wire[power=15]"})
  check(!parse(bad),"unsupported explicit dust state fails closed",total,passed);
 struct Scene{
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B b,uint8_t m=0,bool command=false){
   auto old=w.blocks[key(p)];
   auto apply=[&]{w.set(p,b,m);l.notify_block_changed(p,b,m,a,old);return true;};
   return command?l.apply_command_edit(a,p,b,apply):apply();
  }
  bool reload(){std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  void step(int n=1){for(int i=0;i<n;++i)l.step(a);}
  uint8_t meta(glm::ivec3 p){return w.blocks[key(p)].second;}
  B type(glm::ivec3 p){return w.blocks[key(p)].first;}
 };
 for(int f=0;f<4;++f)for(bool command:{false,true}){
  Scene s;
  const glm::ivec3 p{10,10,10},up{0,1,0};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  const auto lamp=p+d,relay=p-d,feed=relay-side,source=feed-side,neighbor=p+side;
  s.w.set(p-up,B::Stone);s.w.set(neighbor-up,B::Stone);s.w.set(feed-up,B::Stone);
  // A direct copper cell does not strongly power a passive stone relay.
  // Reproduce the verified Java feed: cell -> repeater -> conductor, with
  // dust on its side, not adjacent to either active component.
  bool ok=s.set(relay,B::Stone,0,command)&&s.set(lamp,B::Copper_Lamp,0,command)&&
          s.set(p,B::Copper_Wire,dot_bit,command)&&
          s.set(feed,B::Repeater,uint8_t((f+1)%4),command)&&s.set(source,B::Copper_Cell,0,command);
  s.step(8);
  ok&=s.meta(p)==dot_bit&&s.l.wire_signal(p).value_or(0)==15&&s.type(lamp)==B::Copper_Lamp&&s.reload();
  ok&=s.meta(p)==dot_bit;
  // Non-connectable adjacent Nether-independent ordinary block does not
  // change the preference. Use an ordinary stone, then remove it.
  ok&=s.set(neighbor,B::Stone,0,command)&&s.meta(p)==dot_bit;
  ok&=s.set(neighbor,B::Air,0,command)&&s.meta(p)==dot_bit;
  // Player toggling an isolated floor point still produces native cross.
  ok&=s.l.interact(s.a,p)&&s.meta(p)==0;s.step(8);ok&=s.type(lamp)==B::Copper_Lamp_On;
  ok&=s.l.interact(s.a,p)&&s.meta(p)==dot_bit;s.step(8);ok&=s.type(lamp)==B::Copper_Lamp;
  // Connect/disconnect in one tick; old dot preference must NOT return.
  ok&=s.set(neighbor,B::Copper_Wire,0,command)&&s.meta(p)==0;
  ok&=s.set(neighbor,B::Air,0,command)&&s.meta(p)==0&&s.reload();
  s.step(8);ok&=s.type(lamp)==B::Copper_Lamp_On&&s.meta(p)==0;
  check(ok,command?"command dust promotes then disconnects to cross, including save":"physical dust promotes then disconnects to cross, including save",total,passed);
 }
 {
  Scene s;const glm::ivec3 p{31,10,10},up{0,1,0},east{1,0,0};
  s.w.set(p-up,B::Stone);s.w.set(p+east-up,B::Stone);
  uint8_t meta=255;
  bool ok=Logic_Manager::placement(B::Copper_Wire,s.a,p,p-up,0,meta)&&meta==0;
  ok&=s.set(p,B::Copper_Wire,dot_bit,true);
  s.w.loaded_chunks.erase(ck(p+east));
  // An unloaded wire in the test world must never count as available.
  s.w.set(p+east,B::Copper_Wire);
  ok&=s.set(p+glm::ivec3(0,0,-1),B::Stone)&&s.meta(p)==dot_bit&&s.reload();
  s.step(8);
  ok&=s.meta(p)==dot_bit;
  const auto wall=p-up; // independent wall-mount placement, not a dot.
  s.w.set(wall+glm::ivec3(-1,0,0),B::Stone);
  ok&=Logic_Manager::placement(B::Copper_Wire,s.a,wall,wall+glm::ivec3(-1,0,0),0,meta)&&meta==2;
  check(ok,"native floor/wall mount and unloaded neighbour preserve dot metadata",total,passed);
 }
}
// Java world-time oracle: a real owner input at G0 fires delay d at
// G=2*d, while an internal output already at G must age its full delay.
// The normal raw/NС entry remains the historical in-step/unknown route.
static void test_owner_input_repeater(int& total,int& passed){
 using B=Block_Types;
 struct Scene{
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-1;x<=2;++x)for(int z=-1;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B t,uint8_t m=0,bool command=false){
   auto old=w.blocks[key(p)];
   auto apply=[&]{w.set(p,t,m);l.notify_block_changed(p,t,m,a,old);return true;};
   return command?l.apply_command_edit(a,p,t,apply):apply();
  }
  bool reload(){std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  bool on(glm::ivec3 p){return w.blocks[key(p)].first==B::Repeater_On;}
  int pending(glm::ivec3 p){
   std::stringstream snapshot;l.save(snapshot);
   std::string row;
   while(std::getline(snapshot,row)){
    std::istringstream in(row);char tag;int x,y,z,left;
    if(in>>tag>>x>>y>>z>>left&&(tag=='D'||tag=='J')&&glm::ivec3(x,y,z)==p)return left;
   }
   return 0;
  }
  bool toggle(glm::ivec3 p,bool owner){
   if(owner){const auto scope=l.input_edit_scope();return l.interact(a,p);}
   return l.interact(a,p);
  }
 };
 // Four physical orientations, all delays and both command/player entry
 // paths; direct and internal cascades; snapshot between edit and first tick.
 for(int delay=1;delay<=4;++delay)for(int mode=0;mode<3;++mode)for(bool cascade:{false,true}){
  Scene s;const glm::ivec3 source{10,10,10},up{0,1,0};
  const int f=delay-1;
  const auto d=Copper_Automation::direction(f);
  const auto first=source+d,target=cascade?first+d:first;
  for(auto p:{source,first,target})s.w.set(p-up,B::Stone);
  const bool physical=mode==1,owner=mode!=2;
  bool ok=true;
  if(physical){uint8_t meta=0;ok&=Logic_Manager::placement(B::Lever,s.a,source,source-up,0,meta)&&s.set(source,B::Lever,meta);}
  if(cascade)ok&=s.set(first,B::Repeater,uint8_t(f));
  ok&=s.set(target,B::Repeater,uint8_t(f+4*(delay-1)));
  for(int i=0;i<12;++i)s.l.step(s.a);
  const auto input=[&](bool powered){
   if(physical)return s.toggle(source,owner);
   return s.set(source,powered?B::Copper_Cell:B::Air,0,mode==0);
  };
  const int direct=cascade?2:2*delay;
  const int first_on=direct-(owner?1:0)+(cascade?2*delay:0),length=2*delay;
  for(int tick=0;tick<72;++tick){
   if(tick==0||tick==20){ok&=input(true);}
   if(tick==1||tick==28){ok&=input(false);}
   if(tick==50){ok&=input(true);ok&=input(false);}
   if(tick==0||tick==50){
    ok&=s.pending(first)==(owner?direct:0);
    ok&=s.reload();
   }
   s.l.step(s.a);
   const bool expected=(tick>=first_on&&tick<first_on+length)||
    (tick>=20+first_on&&tick<28+first_on)||
    (tick>=50+first_on&&tick<50+first_on+length);
   ok&=s.on(target)==expected;
  }
  check(ok,mode==0?"owner command direct deadline and cascade, all pulse widths with pre-step save":
           mode==1?"owner lever interaction direct deadline and cascade, pre-step save":
                   "raw/natural direct edge and cascade retain full post-admission delay",total,passed);
 }
 // Verified multi-module Java relay: the falling edge at G94 must
 // schedule into the moving front piston normally. Otherwise the first
 // piston pulls rather than spits, injecting extra pulses into the memory.
 for(int f=0;f<4;++f){
  Scene s;const glm::ivec3 p{10,10,10},up{0,1,0};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  const auto clock=p-d-d,drive=p-d,home=p+d,active=home+d,read=active+side;
  const auto memory=read+side,meter=memory+side,p2=meter+side,stone=p2+side,far=stone+side;
  for(auto q:{drive,read,meter})s.w.set(q-up,B::Stone);
  bool ok=s.set(drive,B::Repeater,f)&&s.set(p,B::Sticky_Piston,f)&&s.set(home,B::Copper_Cell)&&
       s.set(read,B::Repeater,(f+1)%4)&&s.set(memory,B::Memory_Lantern)&&
       s.set(meter,B::Copper_Meter,(f+1)%4)&&s.set(p2,B::Sticky_Piston,(f+1)%4)&&s.set(stone,B::Stone);
  for(int i=0;i<24;++i)s.l.step(s.a);
  const std::array<std::pair<int,int>,8> pulses{{{0,12},{25,36},{50,58},{72,76},{92,94},{113,116},{139,149},{169,177}}};
  auto type=[&](glm::ivec3 q){return s.w.blocks[key(q)].first;};
  for(int tick=0;tick<192;++tick){
   for(auto [a,b]:pulses){if(tick==a)ok&=s.set(clock,B::Copper_Cell,0,true);if(tick==b)ok&=s.set(clock,B::Air,0,true);}
   if(tick==94)ok&=s.pending(drive)==2;
   s.l.step(s.a);
   if(tick==95)ok&=!s.on(drive)&&type(home)==B::Air&&type(active)==B::Copper_Cell;
  }
  ok&=type(home)==B::Copper_Cell&&type(active)==B::Air&&type(memory)==B::Memory_Lantern_On&&
      type(stone)==B::Piston_Head&&type(far)==B::Stone&&!s.on(drive)&&
      (s.w.blocks[key(p2)].second&Block_Meta::active_bit);
  check(ok,"owner repeater fall while front piston reserved keeps Java relay memory and both terminal loads",total,passed);
 }
 {
  Scene s;const glm::ivec3 source{10,10,10},p{11,10,10};
  s.set(p,B::Repeater,1);s.l.step(s.a);
  bool ok=s.set(source,B::Copper_Cell,0,true)&&s.pending(p)==2;
  s.l.step(s.a);ok&=s.pending(p)==1;
  ok&=s.set(source,B::Air,0,true)&&s.set(source,B::Copper_Cell,0,true)&&s.pending(p)==1&&s.reload();
  s.l.step(s.a);ok&=s.on(p);
  check(ok,"owner edit cannot replace or duplicate an outstanding repeater deadline",total,passed);
 }
 {
  Scene s;const glm::ivec3 source{10,10,10},p{11,10,10},flank{11,10,9};
  s.set(p,B::Repeater,1);s.set(flank,B::Repeater,2);s.l.step(s.a);
  bool ok=s.set(source,B::Copper_Cell,0,true)&&s.pending(p)==0;
  s.l.step(s.a);ok&=!s.on(p)&&s.pending(p)==2;
  ok&=s.set(source,B::Air,0,true);s.l.step(s.a);ok&=!s.on(p);
  s.l.step(s.a);ok&=s.on(p);
  check(ok,"owner direct source falls back with even unpowered side-lock diode",total,passed);
 }
 {
  Scene s;const glm::ivec3 source{30,10,31},p{31,10,31};
  s.set(p,B::Repeater,1);s.l.step(s.a);
  s.w.loaded_chunks.erase(ck(glm::ivec3{31,10,32}));
  bool ok=s.set(source,B::Copper_Cell,0,true)&&s.pending(p)==0;
  check(ok,"owner direct source does not admit an unknown flank deadline",total,passed);
 }
 {
  Scene s;const glm::ivec3 source{10,10,10},p{11,10,10};
  s.set(p,B::Copper_Meter,1);s.l.step(s.a);
  bool ok=s.set(source,B::Copper_Cell,0,true);
  s.l.step(s.a);ok&=s.set(source,B::Air,0,true);
  for(int i=0;i<6;++i){s.l.step(s.a);ok&=Copper_Meter::output(s.w.blocks[key(p)].second)==0;}
  check(ok,"owner repeater admission does not advance comparator short-pulse timing",total,passed);
 }
 {
  Scene s;const glm::ivec3 source{10,10,10},p{11,10,10};
  s.set(p,B::Repeater,1);s.l.step(s.a);
  try{const auto outer=s.l.input_edit_scope();const auto nested=s.l.input_edit_scope();throw 1;}catch(int){}
  bool ok=s.set(source,B::Copper_Cell)&&s.pending(p)==0;
  check(ok,"nested owner edit scope unwinds even after exception",total,passed);
 }
}
// Command placement does not stand in for a neighbour update. These
// bounded controls have an actually known direct binary rear in Java 26.4.1.
// Command-forced ON creates a real independent rise on one isolated
// outgoing dust. Java admits the falling deadline in the same input phase.
static void test_command_front_feedback(int& total,int& passed){
 using B=Block_Types;
 struct Scene{
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-1;x<=2;++x)for(int z=-1;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B t,uint8_t m=0,bool command=true){
   auto old=w.blocks[key(p)];
   auto commit=[&]{if(old!=std::pair<B,uint8_t>{t,m}){w.set(p,t,m);l.notify_block_changed(p,t,m,a,old);}return true;};
   return command?l.apply_command_edit(a,p,t,commit):commit();
  }
  bool reload(){std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  void step(int n=1){for(int i=0;i<n;++i)l.step(a);}
  bool on(glm::ivec3 p){return w.blocks[key(p)].first==B::Repeater_On;}
  struct Pending {char tag='-';int left=0;int target=0;};
  Pending pending(glm::ivec3 p){
   std::stringstream snapshot;l.save(snapshot);std::string row;Pending v;
   while(std::getline(snapshot,row)){
    std::istringstream in(row);char tag;int x,y,z,left,target;
    if(in>>tag>>x>>y>>z>>left>>target&&(tag=='D'||tag=='J')&&glm::ivec3(x,y,z)==p)return {tag,left,target};
   }
   return v;
  }
 };
 for(int f=0;f<4;++f){
  const glm::ivec3 p{12,10,12},up{0,1,0};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4),front=p+d,rear=p-d;
  for(int delay=1;delay<=4;++delay){
   Scene s;s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
   const uint8_t m=f+4*(delay-1);
   bool ok=s.set(front,B::Copper_Wire,Copper_Wire_Topology::dot_bit);s.step(8);
   // Official command observes the isolated front wire at 15 before
   // any block tick. The independently verified falling deadline is unchanged.
   ok&=s.set(p,B::Repeater_On,m)&&s.on(p)&&s.l.wire_signal(front).value_or(0)==15;
   const auto timer=s.pending(p);
   ok&=timer.tag=='D'&&timer.left==2*delay&&timer.target==int(B::Repeater)&&s.reload();
   ok&=s.set(p,B::Repeater_On,m)&&s.pending(p).left==2*delay; // exact no-op
   for(int tick=1;tick<=2*delay+2;++tick){
    s.step();const bool on=tick<2*delay;
    ok&=s.on(p)==on&&s.l.wire_signal(front).value_or(0)==(on?15:0);
   }
   check(ok,"isolated true command front feedback G2/4/6/8, no-op and save, verified immediate wire value",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
   s.set(front,B::Copper_Wire);s.set(front+side,B::Copper_Cell);s.step(8);
   bool ok=s.l.wire_signal(front).value_or(0)==15&&s.set(p,B::Repeater_On,f)&&s.pending(p).left==0;
   check(ok,"front already powered by another source is not a proved new command-feedback rise",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);s.w.set(front+side-up,B::Stone);
   s.set(front,B::Copper_Wire);s.set(front+side,B::Copper_Wire);s.step(8);
   bool ok=s.set(p,B::Repeater_On,f)&&s.pending(p).left==0;
   check(ok,"branched front wire does not use isolated feedback admission",total,passed);
  }
  for(bool parked:{false,true}){
   Scene s;s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
   s.set(front,B::Copper_Wire);s.set(p,B::Repeater,f);s.step(8);
   bool ok=s.set(rear,B::Copper_Cell)&&s.set(rear,B::Air);
   if(parked)ok&=s.set(p,B::Air)&&s.pending(p).tag=='J';
   const auto before=s.pending(p);
   ok&=before.left==2&&before.target==int(B::Repeater_On)&&s.set(p,B::Repeater_On,f);
   const auto after=s.pending(p);
   check(ok&&after.tag==before.tag&&after.left==before.left&&after.target==before.target,
         parked?"forced ON/front feedback preserves old parked rising deadline":
                "forced ON/front feedback preserves an existing rising deadline",total,passed);
  }
 }
 {
  Scene s;const glm::ivec3 p{10,33,10},front{11,33,10},up{0,1,0};
  s.w.loaded_chunks.insert({0,1,0});s.w.loaded_chunks.erase({0,0,0});
  // Row below the dust is y32, loaded; its own neighbour y31 is not.
  s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
  s.set(front,B::Copper_Wire);s.step(8);
  check(s.set(p,B::Repeater_On,1)&&s.pending(p).left==0,
       "unknown conducting support second ring does not prove zero prior front seed",total,passed);
 }
}
static void test_command_repeater_quiet(int& total,int& passed){
 using B=Block_Types;
 const auto parse=[](std::string_view text){
  return Copper_Block_State::parse(text,[](auto)->std::optional<B>{return {};});
 };
 const auto on=parse("minecraft:repeater[powered=true,facing=west,delay=4]"),
            off=parse("repeater[delay=2,powered=false,facing=east]"),
            any=parse("minecraft:repeater[facing=north]");
 check(on&&off&&any&&on->type==B::Repeater_On&&on->meta==13&&on->repeater_powered==true&&
       off->type==B::Repeater&&off->meta==7&&off->repeater_powered==false&&
       any->type==B::Repeater&&!any->repeater_powered&&
       !parse("repeater[powered=true,powered=false]")&&!parse("repeater[powered=1]"),
       "explicit repeater powered spelling, order and unspecified query wildcard",total,passed);
 struct Scene {
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-1;x<=2;++x)for(int z=-1;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B t,uint8_t m=0,bool command=true,bool accept=true){
   const auto old=w.blocks[key(p)];
   auto commit=[&]{if(!accept)return false;if(old!=std::pair<B,uint8_t>{t,m}){
       w.set(p,t,m);l.notify_block_changed(p,t,m,a,old);}return true;};
   return command?l.apply_command_edit(a,p,t,commit):commit();
  }
  bool reload(){std::stringstream s;l.save(s);if(s.str().starts_with("OC_COPPER 31 "))return false;
    Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  void step(int n=1){for(int i=0;i<n;++i)l.step(a);}
  bool on(glm::ivec3 p){return w.blocks[key(p)].first==B::Repeater_On;}
  int pending(glm::ivec3 p){
   std::stringstream snapshot;l.save(snapshot);std::string row;
   while(std::getline(snapshot,row)){
    std::istringstream in(row);char tag;int x,y,z,left;
    if(in>>tag>>x>>y>>z>>left&&(tag=='D'||tag=='J')&&glm::ivec3(x,y,z)==p)return left;
   }
   return 0;
  }
  bool normal_placement_pending(glm::ivec3 p){
   std::stringstream snapshot;l.save(snapshot);std::string row;
   while(std::getline(snapshot,row)){
    std::istringstream in(row);char tag;int x,y,z,left,type,priority;uint64_t sequence;
    if(in>>tag>>x>>y>>z>>left>>type>>priority>>sequence&&tag=='D'&&glm::ivec3(x,y,z)==p)
     return left==1&&type==int(B::Repeater_On)&&priority==0;
   }
   return false;
  }
  void physical(glm::ivec3 p,uint8_t meta){
   {auto scope=l.input_edit_scope();
    l.apply_player_repeater_edit(a,p,meta,[&]{
     w.set(p,B::Repeater,meta);l.notify_block_changed(p,B::Repeater,meta,a,std::nullopt);return true;
    });
   }
   l.track_player_placement(a,p);
  }
 };
 // Java command oracle includes an initially isolated outgoing
 // dust point. Its zero-power bookkeeping promotion must not wake the
 // repeater that just caused the geometry change.
 for(int f=0;f<4;++f)for(bool change_delay:{false,true}){
  Scene s;const glm::ivec3 p{12,10,12},up{0,1,0};
  const auto d=Copper_Automation::direction(f),rear=p-d,front=p+d;
  s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
  bool ok=s.set(front,B::Copper_Wire,Copper_Wire_Topology::dot_bit)&&s.set(rear,B::Copper_Cell);
  s.step(8);
  ok&=s.w.blocks[key(front)].second==Copper_Wire_Topology::dot_bit&&s.l.wire_signal(front).value_or(0)==0;
  ok&=s.set(p,B::Repeater,f)&&s.pending(p)==0&&s.w.blocks[key(front)].second==0&&s.reload();
  for(int tick=0;tick<40;++tick){
   if(tick==8&&change_delay)ok&=s.set(p,B::Repeater,uint8_t(f+12))&&s.pending(p)==0;
   if(tick==12)ok&=s.set(rear,B::Air)&&s.pending(p)==0;
   if(tick==24)ok&=s.set(rear,B::Copper_Cell)&&s.pending(p)==(change_delay?8:2);
   s.step();
   const bool on=tick>=(change_delay?31:25); // logical G32 or G26
   ok&=s.on(p)==on&&s.l.wire_signal(front).value_or(0)==(on?15:0);
   if(!on&&tick<24)ok&=s.pending(p)==0;
  }
  check(ok,change_delay?"zero-front promotion and later delay edit stay quiet until real G24→G32 input":
                         "zero-front promotion does not fabricate admission; true G24→G26 input",total,passed);
 }
 for(int f=0;f<4;++f){
  Scene s;const glm::ivec3 p{12,10,12},up{0,1,0};
  const auto front=p+Copper_Automation::direction(f);
  s.w.set(p-up,B::Stone);s.w.set(front-up,B::Stone);
  bool ok=s.set(front,B::Copper_Wire,Copper_Wire_Topology::dot_bit);
  s.step(8);
  ok&=s.set(p,B::Repeater_On,f)&&s.on(p);
  s.step();ok&=s.l.wire_signal(front).value_or(0)==15;
  // True-powered output with a front wire produces real feedback and
  // must not remain indefinitely quiet. Do not claim its exact G2 deadline
  // here: that separate timing control is measured separately.
  s.step(4);ok&=!s.on(p)&&s.l.wire_signal(front).value_or(0)==0;
  check(ok,"forced ON with front dust still emits and receives real feedback",total,passed);
 }
 for(int f=0;f<4;++f){
  const glm::ivec3 p{12,10,12},up{0,1,0},remote{23,10,23};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  const auto rear=p-d;
  for(bool powered:{false,true}){
   Scene s;s.w.set(p-up,B::Stone);
   if(!powered)s.set(rear,B::Copper_Cell);
   s.set(remote,B::Copper_Lamp);s.step(8);
   const auto type=powered?B::Repeater_On:B::Repeater;
   bool ok=s.set(p,type,f)&&s.pending(p)==0;
   for(int rel=0;rel<8;++rel){
    if(rel==2)ok&=s.reload();
    if(rel==4)ok&=s.set(p,type,f)&&s.pending(p)==0; // exact no-op
    // Real, unrelated active circuit changes must not admit this receiver.
    ok&=s.set(remote+glm::ivec3(1,0,0),rel%2?B::Air:B::Copper_Cell);
    s.step();ok&=s.on(p)==powered&&s.pending(p)==0;
   }
   ok&=s.set(p+side,B::Stone)&&s.pending(p)==2;
   s.step();ok&=s.on(p)==powered;
   s.step();ok&=s.on(p)!=powered;
   check(ok,powered?"isolated command powered-low is quiet until actual adjacent stone G8→G10":
                    "held-high command off is quiet across save/unrelated ticks until actual G8→G10 NC",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
   bool ok=s.set(p,B::Repeater,f,false)&&s.reload(); // actual raw/native placement, not command
   s.step(3);ok&=s.on(p);
   check(ok,"native raw placement at held direct source preserves initial normal admission",total,passed);
  }
  // The real player item transaction delivers nullopt from
  // resume_pair_edit, then a Copper_Placed event after inventory commit.
  // Test that exact logical entry sequence, not the raw setter mock.
  for(int delay=1;delay<=4;++delay){
   Scene s;s.w.set(p-up,B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
   const auto meta=uint8_t(f+4*(delay-1));
   auto place=[&]{s.physical(p,meta);};
   bool ok=true;
   for(int attempt=0;attempt<2;++attempt){
    if(attempt){
     s.w.set(p,B::Air);
     s.l.notify_block_changed(p,B::Air,0,s.a,std::nullopt);
     s.step(12);
    }
    // Stage209 previously asserted an ordinary 2*d deadline started
    // during the first pass. Official item placement queues NORMAL at
    // G0, due G1; immediate hand POST remains OFF. Only this genuine
    // postcommit route adopts that verified special one-tick deadline.
    place();ok&=!s.on(p)&&s.pending(p)==1&&s.reload();
    s.l.track_player_placement(s.a,p);ok&=s.pending(p)==1;
    s.step();ok&=s.on(p)&&s.pending(p)==0;
   }
   check(ok,"confirmed transactional item install/reinstall remains OFF immediately and turns ON first future tick",total,passed);
  }
  // Fresh true physical placement beside a quiet, isolated command
  // dot has a nested topology notification before Copper_Placed.
  // Suppress that metadata-only self echo, never retime an older event.
  for(int delay=1;delay<=4;++delay){
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+d-up,B::Stone);
   s.set(p+d,B::Copper_Wire,Copper_Wire_Topology::dot_bit);s.set(rear,B::Copper_Cell);s.step(8);
   const auto meta=uint8_t(f+4*(delay-1));
   bool ok=s.l.wire_signal(p+d).value_or(0)==0&&s.w.blocks[key(p+d)].second==Copper_Wire_Topology::dot_bit;
   {
    auto owner=s.l.input_edit_scope();
    ok&=s.l.apply_player_repeater_edit(s.a,p,meta,[&]{
     s.w.set(p,B::Repeater,meta);
     s.l.notify_block_changed(p,B::Repeater,meta,s.a,std::nullopt);
     return true;
    });
    ok&=s.pending(p)==0&&s.w.blocks[key(p+d)].second==0;
   }
   s.l.track_player_placement(s.a,p);
   ok&=s.normal_placement_pending(p)&&!s.on(p)&&s.l.wire_signal(p+d).value_or(0)==0&&s.reload();
   s.step();ok&=s.on(p)&&s.l.wire_signal(p+d).value_or(0)==15;
   check(ok,"physical isolated zero-front dot bookkeeps shape before affirmative event, then rises G1",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+d-up,B::Stone);
   s.set(p+d,B::Copper_Wire,Copper_Wire_Topology::dot_bit);s.set(rear,B::Copper_Cell);
   const auto observer=p+side;
   s.set(observer,B::Observer,uint8_t((f+3)%4));s.step(8);
   bool ok=!(s.w.blocks[key(observer)].second&Block_Meta::active_bit);
   s.physical(p,f);
   ok&=s.normal_placement_pending(p)&&s.set(rear,B::Air)&&s.normal_placement_pending(p);
   s.step();ok&=s.on(p)&&s.l.wire_signal(p+d).value_or(0)==15;
   bool saw_observer=false;
   for(int tick=0;tick<8;++tick){
    s.step();saw_observer|=(s.w.blocks[key(observer)].second&Block_Meta::active_bit)!=0;
    if(tick==0)ok&=s.on(p)&&s.l.wire_signal(p+d).value_or(0)==15;
    if(tick==1)ok&=!s.on(p)&&s.l.wire_signal(p+d).value_or(0)==0;
   }
   check(ok&&saw_observer,"zero-front physical placement preserves source-removal pulse and other receiver observer notification",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+d-up,B::Copper_Cell);
   s.set(p+d,B::Copper_Wire,Copper_Wire_Topology::dot_bit);s.set(rear,B::Copper_Cell);s.step(8);
   bool ok=s.l.wire_signal(p+d).value_or(0)==15;
   {
    auto owner=s.l.input_edit_scope();
    ok&=s.l.apply_player_repeater_edit(s.a,p,f,[&]{
     s.w.set(p,B::Repeater,f);s.l.notify_block_changed(p,B::Repeater,f,s.a,std::nullopt);return true;
    });
    ok&=s.pending(p)==2&&s.l.wire_signal(p+d).value_or(0)==15;
   }
   s.l.track_player_placement(s.a,p);ok&=s.pending(p)==2;
   s.step();ok&=!s.on(p)&&s.l.wire_signal(p+d).value_or(0)==15;
   s.step();ok&=s.on(p);
   check(ok,"prepowered front dot retains actual ordinary NC and existing timer (not cosmetic)",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+d-up,B::Stone);
   s.set(p+d,B::Copper_Wire,Copper_Wire_Topology::dot_bit);s.set(rear,B::Copper_Cell);s.step(8);
   // Failed scoped placement has no mutation, no event, and no
   // suppression leak to a subsequent ordinary transactional edit.
   bool ok=!s.l.apply_player_repeater_edit(s.a,p,f,[]{return false;})&&s.pending(p)==0;
   {
    auto owner=s.l.input_edit_scope();
    s.w.set(p,B::Repeater,f);s.l.notify_block_changed(p,B::Repeater,f,s.a,std::nullopt);
   }
   ok&=s.pending(p)==2;
   s.step();ok&=!s.on(p);s.step();ok&=s.on(p);
   check(ok,"failed placement scope cannot swallow subsequent unscoped zero-front NC",total,passed);
  }
  // Real placement retains its normal-priority deadline even when
  // facing a diode; subsequent delay clicks or input removal do not
  // shorten the ordinary fall duration or overwrite the original rise.
  for(bool click:{false,true}){
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+d-up,B::Stone);
   s.set(p+d,B::Repeater,f);s.set(rear,B::Copper_Cell);s.step(8);
   s.physical(p,f);bool ok=!s.on(p)&&s.normal_placement_pending(p);
   if(click)for(int c=0;c<3;++c)ok&=s.l.interact(s.a,p);
   ok&=s.set(rear,B::Air)&&s.normal_placement_pending(p)&&s.reload();
   s.step();ok&=s.on(p)&&s.pending(p)==(click?8:2);
   s.step((click?8:2)-1);ok&=s.on(p);
   s.step();ok&=!s.on(p);
   check(ok,click?"special NORMAL rise survives same-phase clicks and rear removal; fall uses delay4":
                  "special NORMAL rise survives same-phase rear removal and falls after delay1",total,passed);
  }
  for(bool unlock:{false,true}){
   Scene s;s.w.set(p-up,B::Stone);s.w.set(p+side-up,B::Stone);
   const auto side_meta=uint8_t((f+3)%4);
   s.set(rear,B::Copper_Cell);s.set(p+side+side,B::Copper_Cell);
   s.set(p+side,B::Repeater_On,side_meta);s.step(8);
   s.physical(p,f);bool ok=!s.on(p)&&s.normal_placement_pending(p);
   if(unlock)ok&=s.set(p+side,B::Air)&&s.normal_placement_pending(p);
   ok&=s.reload();s.step();ok&=s.on(p)==unlock;
   if(!unlock){s.step(4);ok&=!s.on(p)&&s.pending(p)==0;}
   check(ok,unlock?"first future placement event rechecks lock removed same phase":
                   "first future placement event cannot energize a still locked repeater",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.set(p,B::Repeater,uint8_t(f+12));s.step(8);
   // A newer successful item placement must not replace an earlier
   // scheduled (or parked) timer at this position.
   bool ok=s.set(rear,B::Copper_Cell)&&s.pending(p)==8&&s.set(p,B::Air)&&s.pending(p)==8;
   s.physical(p,f);ok&=s.pending(p)==8&&s.reload();
   s.step(7);ok&=!s.on(p);s.step();ok&=s.on(p);
   check(ok,"special placement cannot replace an older pending/parked deadline",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.w.set(rear-up,B::Stone);s.set(rear,B::Lever_On,3);s.step(8);
   s.physical(p,f);
   bool ok=s.normal_placement_pending(p)&&!s.on(p)&&s.reload();
   s.step();ok&=s.on(p);
   check(ok,"settled direct enabled lever admits the same real item deadline",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.step(8);
   // Successful cold item placement stays off; later input is a real wake.
   s.w.set(p,B::Repeater,f);
   s.l.notify_block_changed(p,B::Repeater,f,s.a,std::nullopt);
   s.l.track_player_placement(s.a,p);s.step(8);
   bool ok=!s.on(p)&&s.pending(p)==0;
   ok&=s.set(rear,B::Copper_Cell)&&s.pending(p)==2;
   s.step(2);ok&=s.on(p);
   check(ok,"cold transactional item placement stays off until real source rise",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
   // A failed/absent install cannot arm an empty cell. Neither ordinary
   // tracking nor /setblock is a confirmed player placement event.
   s.l.track_player_placement(s.a,p);
   bool ok=s.pending(p)==0&&s.set(p,B::Repeater,f);
   s.l.track(p);s.step(8);ok&=!s.on(p)&&s.pending(p)==0;
   check(ok,"absent item install and ordinary tracking cannot arm quiet command",total,passed);
  }
  for(bool expires:{false,true}){
   Scene s;s.w.set(p-up,B::Stone);s.set(p,B::Repeater,f);s.step(8);
   bool ok=s.set(rear,B::Copper_Cell)&&s.pending(p)==2&&s.set(p,B::Air)&&s.pending(p)==2&&s.reload();
   s.step(expires?4:1);
   ok&=s.set(p,B::Repeater,uint8_t(f+12)); // new delay 4; prior deadline remains if unexpired
   if(expires){
    for(int i=0;i<12;++i){s.step();ok&=!s.on(p)&&s.pending(p)==0;}
    ok&=s.set(rear,B::Air)&&s.set(rear,B::Copper_Cell)&&s.pending(p)==8;
    s.step(8);ok&=s.on(p);
   }else{s.step();ok&=s.on(p);}
   check(ok,expires?"expired old parked deadline does not rearm command replacement under held power":
                    "unexpired old parked deadline survives replacement changing delay",total,passed);
  }
  {
   Scene s;s.w.set(p-up,B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
   bool ok=s.set(p,B::Repeater,f);s.step(4);
   ok&=s.set(p,B::Repeater,uint8_t(f+12))&&s.reload();
   s.step(10);ok&=!s.on(p)&&s.pending(p)==0;
   ok&=s.set(rear,B::Air)&&s.set(rear,B::Copper_Cell)&&s.pending(p)==8;
   s.step(7);ok&=!s.on(p);s.step();ok&=s.on(p);
   check(ok,"delay-only quiet command does not arm itself; later actual rise uses new delay",total,passed);
  }
 }
 {
  // Geometries with incomplete flanks/front do not qualify for the
  // special physical deadline. They keep the older admission route.
  for(int f:{0,1}){
   Scene s;const glm::ivec3 p{31,10,12},up{0,1,0};
   const auto rear=p-Copper_Automation::direction(f);
   s.w.set(p-up,B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
   s.w.loaded_chunks.erase(ck(p+glm::ivec3(1,0,0)));
   s.physical(p,uint8_t(f));bool ok=s.pending(p)==0&&!s.on(p);
   s.step();ok&=!s.on(p)&&s.pending(p)==2;
   s.w.loaded_chunks.insert(ck(p+glm::ivec3(1,0,0)));
   s.step(2);ok&=s.on(p);
   check(ok,"unloaded flank/front keeps ordinary native placement timer",total,passed);
  }
 }
 {
  Scene s;const glm::ivec3 p{32,10,12},rear{31,10,12};
  s.w.set(p-glm::ivec3(0,1,0),B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
  bool ok=s.set(p,B::Repeater,1)&&s.reload();
  s.w.loaded_chunks.erase(ck(p));s.step(6);
  s.w.loaded_chunks.insert(ck(p));s.step(6);
  ok&=!s.on(p)&&s.pending(p)==0;
  s.w.loaded_chunks.erase(ck(p));
  ok&=s.set(rear,B::Air)&&s.set(rear,B::Copper_Cell)&&s.reload();
  s.w.loaded_chunks.insert(ck(p));s.step(4);
  ok&=s.on(p);
  check(ok,"quiet direct command survives unloaded target; genuine incoming wake survives residency/reload",total,passed);
 }
 {
  Scene s;const glm::ivec3 p{12,10,12},rear{11,10,12};
  s.w.set(p-glm::ivec3(0,1,0),B::Stone);s.set(rear,B::Copper_Cell);s.step(8);
  bool ok=!s.set(p,B::Repeater,1,true,false)&&s.set(p,B::Repeater,1,false);
  s.step(3);ok&=s.on(p);
  check(ok,"failed command does not alter later native placement admission",total,passed);
 }
}
static void test_owner_wire_component(int& total,int& passed){
 using B=Block_Types;
 struct Scene{
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-3;x<=3;++x)for(int z=-3;z<=3;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B t,uint8_t m=0,bool command=true){
   const auto old=w.blocks[key(p)];
   auto commit=[&]{if(old!=std::pair<B,uint8_t>{t,m}){w.set(p,t,m);l.notify_block_changed(p,t,m,a,old);}return true;};
   return command?l.apply_command_edit(a,p,t,commit):commit();
  }
  void step(int n=1){while(n-->0)l.step(a);}
  bool reload(){std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  int power(glm::ivec3 p){return l.wire_signal(p).value_or(0);}
  void line(glm::ivec3 p,glm::ivec3 d,int n){
   const glm::ivec3 up{0,1,0};for(int i=0;i<n;++i,p=p+d){w.set(p-up,B::Stone);set(p,B::Copper_Wire);}
  }
  bool levels(glm::ivec3 p,glm::ivec3 d,int n,bool on){
   bool ok=true;for(int i=0;i<n;++i,p=p+d)ok&=power(p)==(on?std::max(0,15-i):0);return ok;
  }
 };
 for(int f=0;f<4;++f){
  const auto d=Copper_Automation::direction(f);const glm::ivec3 p{12,10,12},up{0,1,0},src=p-d;
  for(int len:{1,5,16,17}){
   Scene s;s.line(p,d,len);s.step(4);
   bool ok=s.levels(p,d,len,false)&&s.set(src,B::Copper_Cell);
   ok&=s.levels(p,d,len,len<=16);
   // The same-owner falling edge must publish zero immediately for the
   // bounded graph and never partially change a rejected large graph.
   if(len<=16){ok&=s.set(src,B::Air)&&s.levels(p,d,len,false);ok&=s.set(src,B::Copper_Cell)&&s.levels(p,d,len,true);}
   s.step();ok&=s.levels(p,d,len,true);
   ok&=s.set(src,B::Air)&&s.levels(p,d,len,len>16);
   s.step();ok&=s.levels(p,d,len,false);
   check(ok,len<=16?"complete bounded owner wire component reads true immediate rise/fall":
                    "over-cap owner wire component preserves whole old cache until normal solve",total,passed);
  }
  {
   Scene s;s.line(p,d,5);s.step(4);auto other=p;for(int i=0;i<5;++i)other=other+d;
   bool ok=s.set(src,B::Copper_Cell)&&s.set(other,B::Copper_Cell);
   auto q=p;for(int i=0;i<5;++i,q=q+d)ok&=s.power(q)==std::max(15-i,11+i);
   ok&=s.set(src,B::Air);q=p;for(int i=0;i<5;++i,q=q+d)ok&=s.power(q)==11+i;
   ok&=s.reload();s.step();q=p;for(int i=0;i<5;++i,q=q+d)ok&=s.power(q)==11+i;
   check(ok,"actual two-source immediate power, alternate source survives save and normal solve",total,passed);
  }
  {
   Scene s;s.line(p,d,5);s.w.set(src-up,B::Stone);s.set(src,B::Lever,3);s.step(4);
   bool ok;{auto owner=s.l.input_edit_scope();ok=s.l.interact(s.a,src);}
   ok&=s.levels(p,d,5,true);
   {auto owner=s.l.input_edit_scope();ok&=s.l.interact(s.a,src);}
   ok&=s.levels(p,d,5,false);
   check(ok,"confirmed owner lever uses same complete bounded immediate propagation",total,passed);
  }
  {
   Scene s;s.line(p,d,5);s.w.set(src,B::Stone);const auto lever=src+up;
   s.set(lever,B::Lever,3);s.step(4);
   bool ok;{auto owner=s.l.input_edit_scope();ok=s.l.interact(s.a,lever);}
   ok&=s.levels(p,d,5,true);
   {auto owner=s.l.input_edit_scope();ok&=s.l.interact(s.a,lever);}
   ok&=s.levels(p,d,5,false);
   check(ok,"owner lever on unchanged conducting support powers adjacent floor component immediately",total,passed);
  }
  {
   Scene s;s.line(p,d,4);auto q=p;for(int i=0;i<4;++i)q=q+d;
   s.w.set(q-up,B::Stone);s.set(q,B::Repeater,f);s.step(4);
   bool ok=s.set(src,B::Copper_Cell)&&s.levels(p,d,4,false)&&s.set(src,B::Air);
   bool pulse=false;for(int i=0;i<8;++i){s.step();pulse|=s.w.blocks[key(q)].first==B::Repeater_On;}
   check(ok&&pulse,"wire-fed repeater fallback preserves older captured brief input pulse",total,passed);
  }
 }
 {
  Scene s;const glm::ivec3 p{30,10,12},d{1,0,0};s.line(p,d,5);s.step(4);
  s.w.loaded_chunks.erase(ck(p+d+d));bool ok=s.set(p-d,B::Copper_Cell)&&s.levels(p,d,5,false);
  s.w.loaded_chunks.insert(ck(p+d+d));s.step();ok&=s.levels(p,d,5,true);
  check(ok,"unloaded component boundary fails closed without partial power publication",total,passed);
 }
}

static void test_copper_commands(int& total,int& passed){
 test_copper_command_wire_shapes(total,passed);
 test_owner_input_repeater(total,passed);
 test_command_repeater_quiet(total,passed);
 test_command_front_feedback(total,passed);
 test_owner_wire_component(total,passed);
 using B=Block_Types;
 const auto parse=[](std::string_view text){
  return Copper_Block_State::parse(text,[](auto)->std::optional<B>{return {};});
 };
 for(auto invalid:{"observer[facing=left]","repeater[facing=up]","repeater[delay=0]",
     "repeater[delay=5]","observer[facing=north,facing=west]","comparator[delay=2]",
     "comparator[mode=side]","piston[facing=up,]","redstone_wire[power=15]","observer[]",
     "minecraft:unknown","stone[delay=1]","minecraft:observer[facing=south]xyz"})
  check(!parse(invalid),"unsupported command state fails closed",total,passed);
 const auto rep=parse("minecraft:repeater[delay=4,facing=west]");
 const auto cmp=parse("comparator[mode=subtract,facing=east]");
 const auto down=parse("observer[facing=down]");
 check(rep&&rep->type==B::Repeater&&rep->meta==13&&rep->mask==15,"command repeater rear facing and delay",total,passed);
 check(cmp&&cmp->type==B::Copper_Meter&&cmp->meta==7&&cmp->mask==7,"command comparator direction and mode",total,passed);
 check(down&&down->type==B::Observer&&down->meta==5,"command vertical observer",total,passed);
 struct Scene{
  World w;Logic_Manager l;Logic_Manager::World_Access a=w.access();
  Scene(){for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  bool set(glm::ivec3 p,B b,uint8_t m=0,bool fail=false){
   auto old=w.blocks[key(p)];
   return l.apply_command_edit(a,p,b,[&]{
    if(fail)return false;
    w.set(p,b,m);l.notify_block_changed(p,b,m,a,old);return true;
   });
  }
  bool reload(){std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;l=std::move(copy);return true;}
  void step(){l.step(a);}
  bool active(glm::ivec3 p){return (w.blocks[key(p)].second&Block_Meta::active_bit)!=0;}
 };
 for(int f=0;f<4;++f){
  const glm::ivec3 p{f==3?-32:31,10,f==0?-32:31},up{0,1,0};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  for(bool feedback:{false,true})for(int width=0;width<=4;++width){
   Scene s;
   s.w.set(p-up,B::Stone);s.set(p,B::Copper_Meter,f|(feedback?4:0));
   for(auto q:{p+d,p+d+side,p+side}){
    if(q!=p+d&&!feedback)continue;
    s.w.set(q-up,B::Stone);s.set(q,B::Copper_Wire);
   }
   for(int i=0;i<12;++i)s.step();
   bool ok=true;
   int end=width+(feedback?8:0);
   for(int t=0;t<18;++t){
    if(t==0)s.set(p-d,B::Copper_Cell);
    if(t==end){s.set(p-d,B::Air);ok&=s.reload();}
    s.step();
    int expected=feedback?(t<2||t>=end+2-end%2?0:(t%4>=2?15:2)):
        (width>=2&&t>=2&&t<end+2?15:0);
    ok&=s.l.wire_signal(p+d).value_or(0)==expected;
   }
   check(ok,feedback?"GameTest subtraction feedback cutoff at five phases":"GameTest comparator input widths zero through four",total,passed);
  }
  {
   Scene s;
   s.set(p,B::Observer,f);
   bool ok=s.reload();
   for(int t=0;t<12;++t){s.step();ok&=s.active(p)==(t==2||t==3);}
   ok&=!s.set(p+d,B::Observer,(f+2)%4,true);
   for(int i=0;i<6;++i){s.step();ok&=!s.active(p);}
   check(ok,"setblock observer pulses once and rejected edits stay quiet",total,passed);
   s.set(p+d,B::Observer,(f+2)%4);ok=s.reload();
   for(int t=0;t<64;++t){
    s.step();if(t==2||t==7)ok&=s.reload();
    ok&=s.active(p)==(t==2||t==3||(t>=6&&t%6<2));
    ok&=s.active(p+d)==(t>=2&&((t-2)%6<2));
   }
   check(ok,"GameTest observer pair command startup differs from hand placement",total,passed);
  }
 }
}
