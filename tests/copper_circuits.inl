// End-to-end circuits. Supply only player edits; all subsequent pulses
// come from the normal 20 Hz simulation, including across checkpoints.
static void test_circuits(int& total,int& passed){
 using B=Block_Types;
 struct Rig {
  World w;
  Logic_Manager l;
  Logic_Manager::World_Access a=w.access();
  Rig(){for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)w.loaded_chunks.insert({x,0,z});}
  void put(glm::ivec3 p,B t,uint8_t m=0){
   auto old=w.blocks[key(p)];w.set(p,t,m);l.notify_block_changed(p,t,m,a,old);
  }
  void floor(glm::ivec3 p,B t=B::Copper_Wire,uint8_t m=0){
   w.set(p+glm::ivec3(0,-1,0),B::Stone);put(p,t,m);
  }
  bool active(glm::ivec3 p){return (w.blocks[key(p)].second&Block_Meta::active_bit)!=0;}
  B type(glm::ivec3 p){return w.blocks[key(p)].first;}
  void step(){l.step(a);}
  bool restore(){
   std::stringstream s;l.save(s);Logic_Manager copy;if(!copy.load(s))return false;
   l=std::move(copy);return true;
  }
 };
 for(int f=0;f<4;++f){
  auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  glm::ivec3 p{f==3?-32:31,10,f==0?-32:31};
  for(bool immediate:{false,true}){
   Rig r;
   r.put(p-d,B::Memory_Lantern);
   r.put(p,B::Observer,f);
   if(!immediate)r.step();
   r.put(p+d,B::Observer,(f+2)%4);
   bool running=true,divide=true;
   int pulses=0;bool prev=false;
   for(int tick=0;tick<128;++tick){
    if(tick==0||tick==7||tick==52)running&=r.restore();
    r.step();
    bool on=r.active(p);
    if(on&&!prev)++pulses;
    prev=on;
    running&=on==(tick>=2&&((tick-2)%6<2));
    running&=r.active(p+d)==(tick>=4&&((tick-4)%6<2));
    divide&=(r.type(p-d)==B::Memory_Lantern_On)==bool(pulses%2);
   }
   check(running&&pulses==21,immediate?"observer pair starts within a single placement tick":"observer clock crosses a chunk seam and survives reload",total,passed);
   check(divide&&pulses==21,"memory lantern divides observer pulse count by two",total,passed);
  }
  {
   Rig r;r.floor(p,B::Copper_Meter,f|Copper_Meter::subtract_bit);
   r.floor(p+d);r.floor(p+d+side);r.floor(p+side);
   r.step();r.put(p-d,B::Copper_Cell);
   bool ok=true;
   for(int tick=0;tick<128;++tick){
    if(tick%17==7)ok&=r.restore();
    r.step();
    const int signal=Copper_Meter::output(r.w.blocks[key(p)].second);
    const int want=tick<2?0:tick%4>=2?15:2;
    ok&=signal==want&&r.l.wire_signal(p+side).value_or(0)==std::max(0,want-2);
   }
   r.put(p-d,B::Air);for(int i=0;i<8;++i)r.step();
   check(ok&&Copper_Meter::output(r.w.blocks[key(p)].second)==0,"subtraction clock cycles between 15 and 2, then stops",total,passed);
  }
  {
   // A three-game-tick sticky piston pulse retracts while the first
   // observer pulse is HIGH. In Java, landing then occurs after its fall:
   // the base and arriving payload create a second pulse, unlike the
   // source cell vacated at retract start. Check downstream memory too.
   const glm::ivec3 up{0,1,0};
   for(bool reload:{false,true}){
    Rig r;r.put(p,B::Sticky_Piston,f);r.put(p+d,B::Stone);
    const std::array<glm::ivec3,3> watched{p,p+d,p+d+d};
    for(auto q:watched){r.put(q+up,B::Observer,5);r.put(q+up+up,B::Memory_Lantern);}
    for(int t=0;t<12;++t)r.step();
    bool ok=true;
    for(int width:{16,3}){
     std::array<bool,3> previous{},initial{};
     std::array<int,3> rises{};
     for(size_t i=0;i<watched.size();++i)
      initial[i]=r.type(watched[i]+up+up)==B::Memory_Lantern_On;
     for(int t=0;t<width+16;++t){
      if(t==0)r.put(p-d,B::Copper_Cell);
      if(t==width)r.put(p-d,B::Air);
      r.step();
      if(reload&&t==width)ok&=r.restore();
      for(size_t i=0;i<watched.size();++i){
       const bool active=r.active(watched[i]+up);
       if(active&&!previous[i])++rises[i];
       previous[i]=active;
      }
     }
     ok&=rises[0]==2&&rises[1]==2&&rises[2]==(width==3?1:2);
     for(size_t i=0;i<watched.size();++i)
      ok&=!previous[i]&&((r.type(watched[i]+up+up)==B::Memory_Lantern_On)==
                       (initial[i]^(rises[i]%2!=0)));
     ok&=!r.active(p)&&r.type(p+d)==B::Stone&&r.type(p+d+d)==B::Air;
    }
    check(ok,reload?"piston landing restores second observer edge after save/reload":
                    "short piston retraction delivers both base and destination observer edges",total,passed);
   }
  }
  for(int delay=0;delay<4;++delay){
   Rig r;r.floor(p,B::Repeater,f|(delay<<2));r.put(p+d,B::Sticky_Piston,f);
   auto near=p+d+d,far=near+d;r.put(near,B::Stone);r.step();
   bool ok=true;
   for(int n=0;n<6;++n){
    r.put(p-d,B::Copper_Cell);r.put(p-d,B::Air);
    for(int t=0;t<24;++t){
     r.step();
     if(t==2+2*delay)ok&=r.restore();
     ok&=(r.type(p)==B::Repeater_On)==(t>=2+2*delay&&t<4+4*delay);
    }
    const bool spit=delay==0&&n%2==0;
    ok&=r.type(near)==(spit?B::Air:B::Stone)&&r.type(far)==(spit?B::Stone:B::Air)&&!r.active(p+d);
   }
   check(ok,delay?"long repeater pulse retrieves sticky piston payload":"short repeater pulses toggle a sticky piston payload",total,passed);
  }
  {
   // Two hopper inventories, two comparators, two opposed sticky pistons.
   // Only the inventory transport adapter is simulated here.
   Rig r;const glm::ivec3 up{0,1,0};
   auto left=p,right=p+d;
   auto a=Block_Entity::make(Block_Entity_Type::Hopper),b=Block_Entity::make(Block_Entity_Type::Hopper);
   a.slots[0]={B::Stone,4};
   r.put(left,B::Hopper,Hopper::direction(d));r.put(right,B::Hopper,Hopper::direction(-d));
   r.floor(left-d,B::Copper_Meter,(f+2)%4);r.floor(right+d,B::Copper_Meter,f);
   r.floor(left-d-d+up);r.floor(right+d+d+up);
   r.put(left-d+up,B::Sticky_Piston,f);r.put(right+d+up,B::Sticky_Piston,(f+2)%4);
   r.put(left+up,B::Copper_Cell);
   r.a.container_signal=[&](glm::ivec3 pos)->std::optional<int>{
    if(pos==left||pos==right)return Copper_Meter::fullness(pos==left?a:b);
    return {};
   };
   int tick=0,ready=0,turns=0,transfers=0;bool ok=true;
   r.a.update_hoppers=[&](auto powered,auto changed){
    if(tick<ready)return;
    for(bool from_left:{true,false}){
     auto& src=from_left?a:b;auto& dst=from_left?b:a;
     if(src.slots[0].is_empty()||powered(from_left?left:right))continue;
     if(Hopper::insert_one(src.slots[0],dst,0,dst.slots.size())){
      ++transfers;ready=tick+8;
      if(src.slots[0].is_empty())++turns;
      changed(left);changed(right);return;
     }
    }
   };
   for(;tick<384;++tick){
    r.step();
    if(tick%47==3)ok&=r.restore();
    ok&=a.slots[0].count+b.slots[0].count==4;
    ok&=(r.type(left+up)==B::Copper_Cell)+(r.type(right+up)==B::Copper_Cell)==1;
   }
   if(!ok||turns<10)std::cout<<"HOPPER "<<f<<" "<<transfers<<" "<<turns<<" "<<ok<<"\n";
   check(ok&&turns>=10&&transfers/4==turns,"two-hopper clock reverses on empty with one movable power cell",total,passed);
  }
  {
   Rig r;auto filter=Block_Entity::make(Block_Entity_Type::Hopper);
   filter.slots[0]={B::Stone,41};
   for(size_t i=1;i<5;++i)filter.slots[i]={B::Stone,1};
   r.put(p-d,B::Hopper);r.floor(p,B::Copper_Meter,f);
   r.floor(p+d);r.floor(p+d+d);r.floor(p+d+d+d);
   auto relay=p+d+d+d+d;r.floor(relay,B::Repeater,f);
   r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{
    if(q==p-d)return Copper_Meter::fullness(filter);
    return {};
   };
   bool ok=true;
   for(int count:{41,42,64,41,42,41}){
    filter.slots[0].count=count;
    for(int t=0;t<8;++t)r.step();
    ok&=(r.type(relay)==B::Repeater_On)==(count>41);
    ok&=Copper_Meter::output(r.w.blocks[key(p)].second)==(count>41?3:2);
   }
   check(ok,"41 plus four filler items trip the third dust at 42 and reset at 41",total,passed);
  }
  {
   Rig r;
   // Ripple counter: a meter reads each bulb. Each rising meter output
   // toggles the next bulb, so active-low bits count upward from zero.
   std::array<glm::ivec3,4> bits;auto q=p;
   for(auto& bit:bits){
    bit=q;r.put(q,B::Memory_Lantern);r.floor(q+d,B::Copper_Meter,f);q=q+d+d;
   }
   for(int i=0;i<10;++i)r.step();
   bool ok=true;
   for(int n=1;n<=32;++n){
    r.put(p-d,B::Copper_Cell);r.put(p-d,B::Air);
    for(int t=0;t<12;++t){r.step();if(t==3&&n%5==0)ok&=r.restore();}
    int value=0;
    for(int i=0;i<4;++i)if(r.type(bits[i])==B::Memory_Lantern_On)value|=1<<i;
    ok&=value==((-n)&15);
   }
   check(ok,"four-bit memory lantern ripple counter wraps twice across save and load",total,passed);
  }
  for(bool through:{false,true}){
   Rig r;
   const std::array<B,5> kinds{B::Hopper,B::Copper_Dropper,B::Copper_Dispenser,B::Copper_Assembler,B::Record_Player};
   std::array<glm::ivec3,5> devices,meters;
   for(int i=0;i<5;++i){
    auto q=p;for(int j=0;j<i*4;++j)q=q+side;
    devices[i]=q;r.put(q,kinds[i]);
    if(through){q=q+d;r.put(q,B::Stone);}
    meters[i]=q+d;r.floor(q+d,B::Copper_Meter,f);
   }
   int signal=0,tick=-1;bool ok=true;
   r.a.container_signal=[&](glm::ivec3 pos)->std::optional<int>{
    for(auto device:devices)if(device==pos)return signal;
    return {};
   };
   r.a.update_hoppers=[&](auto,auto changed){
    if(tick==0||tick==8){
     signal=tick==0?1:0;for(auto pos:devices)changed(pos);
    }
   };
   r.step();
   for(tick=0;tick<14;++tick){
    r.step();
    if(tick==1||tick==8)ok&=r.restore();
    for(auto meter:meters)ok&=Copper_Meter::output(r.w.blocks[key(meter)].second)==(tick>=2&&tick<10);
   }
   check(ok,through?"hopper phase starts two-tick comparator deadline through support":"hopper phase starts two-tick comparator deadline on all container types",total,passed);
  }
  for(auto device:{B::Copper_Dispenser,B::Copper_Dropper,B::Copper_Assembler}){
   Rig r;const auto out=p+d;
   r.put(p,device,f);r.put(out,B::Hopper);
   r.floor(p+side,B::Copper_Meter,(f+1)%4);
   r.floor(out+side,B::Copper_Meter,(f+1)%4);
   bool moved=false;
   r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{
    if(q==p)return moved?0:1;
    if(q==out)return moved?1:0;
    return {};
   };
   r.a.fire_actuator=[&](glm::ivec3 q,B,uint8_t){
    Logic_Manager::Actuator_Result result{true};
    if(q==p){moved=true;result.container=out;}
    return result;
   };
   for(int i=0;i<5;++i)r.step();
   r.put(p-d,B::Copper_Cell);r.put(p-d,B::Air);
   bool ok=true;
   for(int tick=0;tick<10;++tick){
    r.step();
    ok&=moved==(tick>=4);
    ok&=Copper_Meter::output(r.w.blocks[key(p+side)].second)==(tick<6);
    ok&=Copper_Meter::output(r.w.blocks[key(out+side)].second)==(tick>=6);
    if(tick==4)ok&=r.restore();
   }
   check(ok,"sender and recipient comparators reach the same deadline after a transfer",total,passed);
  }
  {
   Rig r;
   auto back=p+side+side;
   r.floor(p,B::Repeater_On,f|4);r.floor(back,B::Repeater,((f+2)%4)|4);
   for(auto v:{d,-d}){
    r.floor(p+v);r.floor(p+v+v);r.floor(p+v+v+side);
    r.floor(back+v+v);r.floor(back+v);
   }
   bool ok=true;
   for(int tick=0;tick<160;++tick){
    r.step();
    if(tick%19==5)ok&=r.restore();
    ok&=(r.type(p)==B::Repeater_On)==(tick%8<4);
    ok&=(r.type(back)==B::Repeater_On)==(tick%8>=4);
   }
   check(ok,"repeater loop keeps a four-tick pulse for twenty revolutions",total,passed);
  }
  {
   Rig r;const auto b=p+d+d;
   auto mount=[](glm::ivec3 v){return uint8_t(v.x==1?0:v.x==-1?1:v.z==1?4:5);};
   const auto qa=p+side,qb=b-side;
   r.put(p,B::Stone);r.put(b,B::Stone);
   r.put(qa,B::Signal_Clamp,mount(-side));r.put(qb,B::Signal_Clamp_Off,mount(side));
   for(auto z:{side,-side}){
    for(auto q:{p,p+d,b})r.floor(q+z+z);
   }
   r.floor(b+side);r.floor(p-side);
   bool ok=true;
   for(int cycle=0;cycle<12;++cycle){
    const bool set=cycle%2!=0;
    const auto button=set?b+d:p-d;
    r.put(button,B::Lever_On,mount(set?-d:d));
    for(int t=0;t<10;++t)r.step();
    r.put(button,B::Air);
    for(int t=0;t<16;++t){
     r.step();
     if(t==6)ok&=r.restore();
     ok&=(r.type(qa)==B::Signal_Clamp)==set;
     ok&=(r.type(qb)==B::Signal_Clamp)!=set;
    }
   }
   check(ok,"cross-coupled torch RS latch holds both states without its input",total,passed);
  }
  {
   Rig r;r.put(p,B::Observer,f);r.floor(p-d);
   for(auto q:{p-d,p,p+d})r.floor(q+side);
   r.step();r.floor(p+d);
   bool ok=true;
   for(int t=0;t<96;++t){
    r.step();
    if(t%9==1)ok&=r.restore();
    ok&=r.active(p)==(t%4>=2);
    ok&=r.l.wire_signal(p+d).value_or(0)==(t%4>=2?11:0);
   }
   r.put(p+side,B::Air);
   for(int i=0;i<12;++i)r.step();
   check(ok&&!r.active(p),"single observer feedback clock runs at four ticks and stops when cut",total,passed);
  }
  {
   Rig r;auto other=p+side;
   r.floor(p,B::Copper_Meter,f);r.floor(other,B::Copper_Meter,(f+2)%4);
   for(auto q:{p,other}){r.floor(q-d);r.floor(q+d);}
   r.step();r.put(p-d-d,B::Copper_Cell);
   for(int i=0;i<12;++i)r.step();
   auto level=[&](glm::ivec3 q){return Copper_Meter::output(r.w.blocks[key(q)].second);};
   bool ok=level(p)==15&&level(other)==14;
   r.put(p-d-d,B::Air);
   for(int t=0;t<40;++t){
    r.step();
    if(t==8||t==19)ok&=r.restore();
    ok&=level(p)==std::max(0,15-2*((t+2)/4));
    ok&=level(other)==std::max(0,14-2*(t/4));
   }
   check(ok,"two-comparator pulse extender decays to zero without a stuck loop",total,passed);
  }
  {
   Rig r;r.floor(p,B::Repeater,f);
   auto lock=p+side;
   r.floor(lock,B::Repeater,(f+3)%4);
   bool ok=true;
   for(int n=0;n<10;++n){
    r.put(lock+side,B::Copper_Cell);for(int t=0;t<5;++t)r.step();
    bool desired=n%2==0;r.put(p-d,desired?B::Copper_Cell:B::Air);
    for(int t=0;t<10;++t){
     if(t==2)ok&=r.restore();
     r.step();ok&=(r.type(p)==B::Repeater_On)!=desired;
    }
    r.put(lock+side,B::Air);
    for(int t=0;t<7;++t)r.step();
    ok&=(r.type(p)==B::Repeater_On)==desired;
   }
   check(ok,"side repeater locks both high and low data then accepts the new input",total,passed);
  }
  for(int id:{298,300,299,430})for(int mode=0;mode<6;++mode){
   Rig r;auto gate=static_cast<B>(id);const bool pair=id==299||id==430;
   auto up=glm::ivec3(0,1,0),feed=pair?p+up:p;
   r.put(p,gate,1);if(pair)r.put(p+up,gate,9);
   auto q=feed-d;
   if(mode==1||mode==2||mode==5){
    if(mode==2){r.put(q,B::Stone);q=q-d;}
    for(int i=0;i<4;++i){r.floor(q);q=q-d;}
   }
   int writes=0;bool valid=true;bool reject=mode==3;
   auto commit=[&](uint8_t m){
    if(reject&&writes==1)return false;
    valid&=m==(writes%2?1:21);++writes;return true;
   };
   auto regular=r.a.write;
   r.a.write=[&](int x,int y,int z,B t,uint8_t m){
    if(t==gate&&(!commit(m)||pair))return;
    regular(x,y,z,t,m);
   };
   r.a.write_pair=[&](glm::ivec3 lo,glm::ivec3 hi,B t,uint8_t a,uint8_t b){
    if(!commit(a))return false;
    valid&=pair&&lo==p&&hi==p+up&&b==(a|8);
    r.w.set(lo,t,a);r.w.set(hi,t,b);return true;
   };
   r.step();
   const auto extra=mode==5?q+d+up:feed+side;
   if(mode>=4)r.put(extra,B::Copper_Cell);
   for(int n=0;n<3;++n){
    r.put(q,B::Copper_Cell);r.put(q,B::Air);
    if(n==1)valid&=r.restore();
   }
   if(mode>=4)r.put(extra,B::Air);
   r.step();
   if(reject){valid&=writes==1&&r.restore();reject=false;r.step();}
   r.step();
   check(valid&&writes==(mode>=4?2:6),mode>=4?"held source masks repeated gate inputs":"three pulses in a tick reach a gate without duplicate writes",total,passed);
  }
  {
   Rig r;const glm::ivec3 up{0,1,0};
   r.put(p,B::Piston,f);r.step();
   r.put(p+up+up,B::Copper_Cell);
   for(int i=0;i<6;++i)r.step();
   bool ok=!r.active(p)&&r.restore();
   r.put(p+side,B::Stone);r.step();
   for(int i=0;i<5;++i)r.step();
   ok&=r.active(p)&&r.type(p+d)==B::Piston_Head;
   r.put(p+up+up,B::Air);
   for(int i=0;i<5;++i)r.step();
   ok&=r.active(p)&&r.restore();
   r.put(p+side,B::Air);
   for(int i=0;i<5;++i)r.step();
   check(ok&&!r.active(p)&&r.type(p+d)==B::Air,"quasi-connected piston BUD waits for adjacent edits on both edges",total,passed);
  }
  {
   Rig r;
   r.put(p,B::Observer,f);r.put(p+d,B::Stone);r.step();
   r.put(p,B::Air);r.put(p,B::Observer,f);
   bool quiet=r.restore();
   for(int i=0;i<10;++i){r.step();quiet&=!r.active(p);}
   check(quiet,"observer replacement discards old wake and pending pulse",total,passed);
  }
  {
   Rig r;const auto gate=static_cast<B>(300);
   r.put(p,gate,1);r.put(p-d,B::Copper_Cell);r.step();
   bool ok=r.w.blocks[key(p)].second==21;
   r.w.writes.clear();r.put(p-d,B::Air);r.put(p-d,B::Copper_Cell);
   ok&=r.restore();r.step();
   check(ok&&r.w.writes.size()==2&&r.w.blocks[key(p)].second==21,
         "already powered trapdoor closes and reopens after a brief interruption",total,passed);
  }
  // A transporting piston must not post a live electrical rising edge for
  // its payload until it lands. In Java 26.4.1 a side lock arriving three
  // ticks after the first stroke blocks the (four ticks later) read.
  for(bool hold:{false,true})for(bool checkpoint:{false,true}){
   Rig r;
   const auto src=p-d-d, input=p-d, home=p+d, far=home+d;
   const auto read=far+side, bulb=read+side, meter=bulb+side;
   const auto arm=meter+side, load=arm+side, moved=load+side;
   const auto lock=read+d, lock_input=lock+d;
   r.floor(input,B::Repeater,f);r.put(p,B::Sticky_Piston,f);r.put(home,B::Copper_Cell);
   r.floor(read,B::Repeater,(f+1)%4);r.put(bulb,B::Memory_Lantern);
   r.floor(meter,B::Copper_Meter,(f+1)%4);r.put(arm,B::Sticky_Piston,(f+1)%4);r.put(load,B::Stone);
   if(hold)r.floor(lock,B::Repeater,(f+2)%4);
   auto command=[&](glm::ivec3 q,B t){
    return r.l.apply_command_edit(r.a,q,t,[&]{r.put(q,t);return true;});
   };
   int stroke=-1,read_on=-1;bool ok=true;
   for(int t=-16;t<48;++t){
    if(t==0)ok&=command(src,B::Copper_Cell);
    if(hold&&t==3)ok&=command(lock_input,B::Copper_Cell);
    if(t==12)ok&=command(src,B::Air);
    if(hold&&t==23)ok&=command(lock_input,B::Air);
    r.step();
    if(stroke<0&&r.active(p))stroke=t;
    if(read_on<0&&r.type(read)==B::Repeater_On)read_on=t;
    if(checkpoint&&t==stroke&&t>=0)ok&=r.restore();
   }
   check(ok&&stroke>=0&&(hold?read_on==-1:read_on-stroke==4)&&
         r.type(home)==B::Copper_Cell&&r.type(far)==B::Air&&
         (r.type(bulb)==B::Memory_Lantern_On)==!hold&&r.active(arm)==!hold&&
         r.type(moved)==(hold?B::Air:B::Stone)&&r.type(load)==(hold?B::Stone:B::Piston_Head),
         "moving power only drives a diode on landing, including across checkpoint",total,passed);
  }
  // Two perpendicular sticky pistons contend for one load. Verified
  // against Java 26.4.1 world block events at all four rotations.
  for(int width:{1,2,3,4,5})for(bool reload:{false,true}){
   Rig r;
   const auto A=p-d-d,Bp=p-side,home=p-d,far=p+side;
   const auto input_a=A-d,input_b=Bp-side;
   r.put(A,B::Sticky_Piston,f);r.put(Bp,B::Sticky_Piston,(f+1)%4);r.put(home,B::Stone);
   r.step();
   auto edit=[&](glm::ivec3 q,B t){
    return r.l.apply_command_edit(r.a,q,t,[&]{r.put(q,t);return true;});
   };
   bool ok=edit(input_a,B::Copper_Cell)&&edit(input_b,B::Copper_Cell);
   int first_b=-1;
   for(int tick=0;tick<24;++tick){
    if(tick==width)ok&=edit(input_b,B::Air);
    if(tick==12)ok&=edit(input_a,B::Air);
    if(reload&&tick==1)ok&=r.restore();
    r.step();
    if(r.active(Bp)&&first_b<0)first_b=tick;
   }
   const bool pushed=width>=4;
   check(ok&&first_b==(pushed?3:-1)&&!r.active(A)&&!r.active(Bp)&&
         r.type(home)==(pushed?B::Air:B::Stone)&&r.type(far)==(pushed?B::Stone:B::Air)&&
         r.type(p)==B::Air&&r.type(p+d)==B::Air,
         "foreign piston waits for landing tick; contested pulse 1..5 preserves Java cargo",total,passed);
  }
  {
   Rig r;
   r.put(p,B::Hopper);r.put(p+side,B::Copper_Cell);
   r.put(p-d,B::Observer,f);
   bool ok=r.restore();
   for(int i=0;i<7;++i){r.step();ok&=!r.active(p-d);}
   r.put(p+side,B::Air);
   for(int i=0;i<7;++i){r.step();ok&=r.active(p-d)==(i==2||i==3);}
   check(ok,"observer placed at locked hopper ignores placement and sees unlock once",total,passed);
  }
 }
 // Owner-inventory callback with real piston retraction; not item transport.
 for(bool reload:{false,true}){
  Rig r;
  std::array<glm::ivec3,4> bases{},inputs{},inventories{},meters{};
  std::array<int,4> signals{};
  for(int f=0;f<4;++f){
   const glm::ivec3 p{8+16*(f%2),10,8+16*(f/2)};
   const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
   bases[f]=p;inputs[f]=p-d;inventories[f]=p+side+side+side;
   meters[f]=inventories[f]+side;
   r.put(p,B::Sticky_Piston,f);r.put(p+d,B::Copper_Cell);
   r.put(inventories[f],B::Hopper);r.floor(meters[f],B::Copper_Meter,(f+1)%4);
  }
  r.a.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   for(size_t i=0;i<inventories.size();++i)if(p==inventories[i])return signals[i];
   return {};
  };
  bool emit_transfer=false;
  r.a.update_hoppers=[&](auto,auto changed){
   if(!emit_transfer)return;
   emit_transfer=false;
   for(size_t i=0;i<inventories.size();++i){signals[i]=1;changed(inventories[i]);}
  };
  r.step();for(const auto q:inputs)r.put(q,B::Copper_Cell);
  for(int t=0;t<6;++t)r.step();
  bool ok=true;for(auto p:bases)ok&=r.active(p);
  for(const auto q:inputs)r.put(q,B::Air);
  emit_transfer=true;r.step();ok&=!emit_transfer;
  std::stringstream snapshot;r.l.save(snapshot);
  std::string row;int parked=0,active=0,motions=0;
  std::set<K> parked_meters;
  std::istringstream rows(snapshot.str());
  while(std::getline(rows,row)){
   std::istringstream in(row);char tag;int x,y,z;
   if(!(in>>tag>>x>>y>>z))continue;
   const glm::ivec3 q{x,y,z};
   if(tag=='K'||tag=='M')for(const auto meter:meters)if(q==meter){
    int left,target,priority;uint64_t seq;
    ok&=bool(in>>left>>target>>priority>>seq)&&left==2&&target==int(B::Copper_Meter);
    if(tag=='K'){++parked;ok&=parked_meters.insert(key(q)).second;}else ++active;
   }
   if(tag=='P')for(const auto p:bases)if(q==p){
    int dx,dy,dz,extending,left;ok&=bool(in>>dx>>dy>>dz>>extending>>left)&&extending==0&&left==2;
    ++motions;
   }
  }
  Logic_Manager restored;std::istringstream saved(snapshot.str());
  ok&=parked==4&&active==0&&motions==4&&restored.load(saved);
  if(reload)r.l=std::move(restored);
  for(const auto q:meters)ok&=Copper_Meter::output(r.w.blocks[key(q)].second)==0;
  r.step();for(const auto q:meters)ok&=Copper_Meter::output(r.w.blocks[key(q)].second)==0;
  r.step();for(const auto q:meters)ok&=Copper_Meter::output(r.w.blocks[key(q)].second)==1;
  check(ok,reload?"four retractions and transfer K-only checkpoint restores original due":
                  "four retractions and transfer K-only checkpoint keep original due without restart",total,passed);
 }
 {
  Rig r;int calls=0;r.a.update_hoppers=[&](auto,auto){++calls;};bool ok=true;
  for(int tick=0;tick<8;++tick){r.step();ok&=calls==tick+1;}
  ok&=r.restore();r.step();ok&=calls==9;
  check(ok,"no-piston tick invokes hopper owner exactly once after each step",total,passed);
 }
 for(int f=0;f<4;++f)for(bool failed_first_write:{false,true})for(bool reload:{false,true}){
  Rig r;const glm::ivec3 base{12,10,12},up{0,1,0};
  const auto d=Copper_Automation::direction(f),side=Copper_Automation::direction((f+1)%4);
  const auto home=base+d,dest=home+d,source=base-d;
  const auto left=home-up,right=dest-up,wire=home+side,wire_hopper=wire+side;
  r.put(base,B::Sticky_Piston,f);r.put(home,B::Copper_Cell);
  r.put(left,B::Hopper);r.put(right,B::Hopper);r.floor(wire);r.put(wire_hopper,B::Hopper);
  bool accept=!failed_first_write;
  r.a.write_batch=[&](const auto& edits){
   if(!accept)return false;for(const auto& e:edits)r.w.set(e.pos,e.type,e.meta);return true;
  };
  int calls=0;std::array<bool,3> locks{};
  r.a.update_hoppers=[&](auto power,auto){++calls;locks={power(left),power(right),power(wire_hopper)};};
  r.step();bool ok=calls==1&&locks[0]&&!locks[1]&&locks[2];
  r.put(source,B::Copper_Cell);r.step();ok&=calls==2;
  if(failed_first_write){
   ok&=r.type(home)==B::Copper_Cell&&locks[0]&&!locks[1]&&locks[2];
   accept=true;r.step();ok&=calls==3;
  }
  ok&=r.active(base)&&r.type(dest)==B::Copper_Cell&&!locks[0]&&!locks[1]&&!locks[2];
  if(reload)ok&=r.restore();
  int prior=calls;r.step();ok&=calls==prior+1&&!locks[0]&&!locks[1]&&!locks[2];
  r.step();ok&=calls==prior+2&&!locks[0]&&locks[1]&&!locks[2];
  for(int t=0;t<3;++t){prior=calls;r.step();ok&=calls==prior+1&&!locks[0]&&locks[1]&&!locks[2];}
  r.put(source,B::Air);prior=calls;r.step();
  ok&=calls==prior+1&&!locks[0]&&!locks[1]&&!locks[2];
  if(reload)ok&=r.restore();
  r.step();ok&=calls==prior+2&&!locks[0]&&!locks[1]&&!locks[2];
  r.step();ok&=calls==prior+3&&locks[0]&&!locks[1]&&locks[2]&&r.type(home)==B::Copper_Cell;
  check(ok,"hopper owner samples fresh direct and wire locks after FIFO motion, retry and reload",total,passed);
 }
 {
  Rig r;const glm::ivec3 base{30,10,12},home{31,10,12},dest{32,10,12},up{0,1,0};
  r.put(base,B::Sticky_Piston,1);r.put(home,B::Copper_Cell);r.put(home-up,B::Hopper);
  int calls=0;bool locked=false;r.a.update_hoppers=[&](auto power,auto){++calls;locked=power(home-up);};
  r.step();bool ok=calls==1&&locked;
  r.w.loaded_chunks.erase(ck(dest));r.put(base-glm::ivec3(1,0,0),B::Copper_Cell);
  r.step();ok&=calls==2&&locked&&r.type(home)==B::Copper_Cell;
  r.w.loaded_chunks.insert(ck(dest));r.step();
  ok&=calls==3&&!locked&&r.type(dest)==B::Copper_Cell;
  check(ok,"unloaded piston destination preserves hopper owner cadence and old lock until actual motion",total,passed);
 }
 // Literal timer rows from the actual signed historical sorter save.
 {
  const std::string header="OC_COPPER 25 15 102 102\nN 33 96 16\n";
  const std::string m="M 33 96 16 2 680 0 14\n",k="K 33 96 16 2 680 0 13\n";
  Logic_Manager legacy,canonical;
  std::istringstream a(header+m+k+"END\n"),b(header+k+"END\n");
  bool ok=legacy.load(a)&&canonical.load(b);
  std::stringstream actual,expected;legacy.save(actual);canonical.save(expected);
  ok&=actual.str()==expected.str()&&actual.str()==header+k+"END\n";
  check(ok,"recover exact historical sorter v25 duplicate without resetting tick or FIFO",total,passed);
 }
 // Literal timer and motion rows from the actual signed clock save.
 {
  const std::string header="OC_COPPER 25 236 81 81\n";
  const std::string nodes=
   "N 15 96 15\nN 15 96 16\nN 32 96 15\nN 33 96 15\n"
   "N 49 96 16\nN 49 96 17\nN 63 96 17\nN 64 96 17\n";
  const std::string m=
   "M 15 96 16 2 680 -1 232\nM 32 96 15 2 680 -1 233\n"
   "M 49 96 16 2 680 -1 234\nM 64 96 17 2 680 -1 235\n";
  const std::string k=
   "K 15 96 16 2 680 -1 228\nK 32 96 15 2 680 -1 229\n"
   "K 49 96 16 2 680 -1 230\nK 64 96 17 2 680 -1 231\n";
  const std::string p=
   "P 15 96 15 -1 0 0 0 2 2 17 96 15 965 0 16 96 15 514 1 3 16 96 15 17 96 15 15 96 15\n"
   "P 33 96 15 0 0 -1 0 2 2 33 96 17 965 0 33 96 16 514 2 3 33 96 16 33 96 17 33 96 15\n"
   "P 49 96 17 1 0 0 0 2 2 47 96 17 965 0 48 96 17 514 3 3 48 96 17 47 96 17 49 96 17\n"
   "P 63 96 17 0 0 1 0 2 2 63 96 15 965 0 63 96 16 514 0 3 63 96 16 63 96 15 63 96 17\n";
  Logic_Manager legacy,canonical;
  std::istringstream a(header+nodes+m+k+p+"END\n"),b(header+nodes+k+p+"END\n");
  bool ok=legacy.load(a)&&canonical.load(b);
  std::stringstream actual,expected;legacy.save(actual);canonical.save(expected);
  ok&=actual.str()==expected.str()&&actual.str()==header+nodes+k+p+"END\n";
  check(ok,"recover exact four in-flight clock duplicates preserving motion and clock",total,passed);
 }
 {
  const std::string m="M 1 10 1 2 680 0 2\n",k="K 1 10 1 2 680 0 1\n";
  const std::string h="OC_COPPER 25 10 7 7\nN 1 10 1\n";
  std::vector<std::string> bad{
   h+m+"K 1 10 1 1 680 0 1\n",h+m+"K 1 10 1 2 680 -1 1\n",
   h+m+"K 1 10 1 2 680 0 3\n",h+m+"K 1 10 1 2 680 0 2\n",
   h+m+k+"K 1 10 1 2 680 0 4\n",
   h+m+"M 1 10 1 2 680 0 4\n"+k,
   h+"M 1 10 1 1 680 0 2\nK 1 10 1 1 680 0 1\n",
   h+m+"K 1 10 1 2 965 0 1\n",
   h+"M 1 10 1 2 965 0 2\n"+k,
   h+m+k+"W 2 10 1 2\n",
   h+m+k+"E 1 10 1 2 10 1 1 -1 0 0\n",
   h+m+k+"E 1 10 1 2 10 1 2 -1 0 0\n",
   h+m+k+"H 1 10 1 15\n",
   "OC_COPPER 30 10 7 7\nN 1 10 1\nM 1 10 1 1 680 0 2\nK 1 10 1 1 680 0 1\nH 1 10 1 15\n"
  };
  for(int ver=26;ver<=30;++ver)bad.push_back("OC_COPPER "+std::to_string(ver)+" 10 7 7\nN 1 10 1\n"+m+k);
  for(const auto& input:bad){
   Logic_Manager l;std::istringstream seed(h+k+"END\n");
   bool ok=l.load(seed);std::stringstream before,after;l.save(before);
   std::istringstream invalid(input+"END\n");ok&=!l.load(invalid);l.save(after);
   check(ok&&before.str()==after.str(),"reject ambiguous legacy comparator pair transactionally",total,passed);
  }
 }
 // The between-tick UI admission is separate from the earlier in-tick
 // inventory owner. Actual UI/native and Java menu timing are tested
 // elsewhere; this fixture uses real fullness and the production scheduler.
 {
  const auto row_for=[](Rig& r,glm::ivec3 at,char kind){
   std::stringstream save;r.l.save(save);
   std::string row;
   while(std::getline(save,row)){
    std::istringstream in(row);char tag;int x,y,z;
    if(in>>tag>>x>>y>>z&&tag==kind&&glm::ivec3{x,y,z}==at)return row;
   }
   return std::string{};
  };
  const auto remaining=[](const std::string& row){
   std::istringstream in(row);char tag;int x,y,z,left=0;
   if(in>>tag>>x>>y>>z>>left)return left;return -1;
  };
  const auto output=[](Rig& r,glm::ivec3 p){return Copper_Meter::output(r.w.blocks[key(p)].second);};
  for(int f=0;f<4;++f)for(bool solid:{false,true})for(bool reload:{false,true}){
   Rig r;const glm::ivec3 p{16,10,16};const auto d=Copper_Automation::direction(f);
   const auto src=solid?p-d-d:p-d,wire=p+d;
   auto entity=Block_Entity::make(solid?Block_Entity_Type::Chest:Block_Entity_Type::Hopper);
   r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{if(q==src)return Copper_Meter::fullness(entity);return {};};
   r.put(src,solid?B::Chest:B::Hopper);if(solid)r.put(p-d,B::Stone);
   r.floor(p,B::Copper_Meter,f);r.floor(wire);
   for(int i=0;i<8;++i)r.step();
   entity.slots[0]={B::Cobblestone,1};r.l.notify_chest_signal_between_ticks(r.a,src);
   auto admitted=row_for(r,p,'K');bool ok=remaining(admitted)==2&&row_for(r,p,'M').empty();
   if(reload)ok&=r.restore()&&row_for(r,p,'K')==admitted;
   r.step();ok&=output(r,p)==0&&remaining(row_for(r,p,'M'))==1;
   r.step();ok&=output(r,p)==1&&r.l.wire_signal(wire).value_or(0)==1;
   entity.slots[0].count=2; // same quantized fullness, even if notified
   r.l.notify_chest_signal_between_ticks(r.a,src);ok&=row_for(r,p,'K').empty()&&row_for(r,p,'M').empty();
   for(auto& slot:entity.slots)slot={B::Cobblestone,64};
   r.l.notify_chest_signal_between_ticks(r.a,src);ok&=remaining(row_for(r,p,'K'))==2;
   r.step();ok&=output(r,p)==1;
   r.step();ok&=output(r,p)==15;
   for(auto& slot:entity.slots)slot={};
   r.l.notify_chest_signal_between_ticks(r.a,src);ok&=remaining(row_for(r,p,'K'))==2;
   if(reload)ok&=r.restore();
   r.step();ok&=output(r,p)==15;
   r.step();ok&=output(r,p)==0&&r.l.wire_signal(wire).value_or(0)==0;
   check(ok,"inter-tick comparator rise, quantized no-op, full then empty in two future passes incl save",total,passed);
  }
  for(bool canceled:{false,true})for(bool reload:{false,true}){
   Rig r;const glm::ivec3 p{16,10,16},src{15,10,16};
   int level=0;r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{if(q==src)return level;return {};};
   r.put(src,B::Chest);r.floor(p,B::Copper_Meter,1);r.step();
   level=1;r.l.notify_chest_signal_between_ticks(r.a,src);
   const auto first=row_for(r,p,'K');bool ok=remaining(first)==2;
   level=0;r.l.notify_chest_signal_between_ticks(r.a,src);
   if(!canceled){level=7;r.l.notify_chest_signal_between_ticks(r.a,src);}
   ok&=row_for(r,p,'K')==first;
   if(reload)ok&=r.restore()&&row_for(r,p,'K')==first;
   r.step();ok&=output(r,p)==0;
   r.step();ok&=output(r,p)==(canceled?0:7)&&row_for(r,p,'K').empty();
   check(ok,"multiple inter-tick edits coalesce first deadline and sample final fullness",total,passed);
  }
  for(bool parked:{false,true})for(bool reload:{false,true}){
   Rig r;const glm::ivec3 p{16,10,16},src{15,10,16};
   int level=0;r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{if(q==src)return level;return {};};
   r.put(src,B::Chest);r.floor(p,B::Copper_Meter,1);r.step();
   // Old owner is inside the current tick, before diode processing.
   level=1;r.l.notify_chest_signal(r.a,src);
   bool ok=remaining(row_for(r,p,'K'))==3;
   if(!parked)r.step();
   const char kind=parked?'K':'M';const auto prior=row_for(r,p,kind);
   ok&=remaining(prior)==(parked?3:2);
   level=9;r.l.notify_chest_signal_between_ticks(r.a,src);
   ok&=row_for(r,p,kind)==prior&&row_for(r,p,parked?'M':'K').empty();
   if(reload)ok&=r.restore()&&row_for(r,p,kind)==prior;
   const int passes=parked?3:2;
   for(int t=1;t<=passes;++t){r.step();ok&=output(r,p)==(t==passes?9:0);}
   check(ok,"older in-tick pending owns original deadline despite newer UI event and reload",total,passed);
  }
  for(bool reload:{false,true}){
   Rig r;const glm::ivec3 p{16,10,16},src{15,10,16};
   int level=0;r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{if(q==src)return level;return {};};
   r.put(src,B::Chest);r.floor(p,B::Copper_Meter,1);r.step();
   level=1;r.l.notify_chest_signal_between_ticks(r.a,src);
   const auto prior=row_for(r,p,'K');bool ok=remaining(prior)==2;
   r.put(p,B::Air);ok&=row_for(r,p,'K')==prior;
   if(reload)ok&=r.restore();
   r.step();ok&=remaining(row_for(r,p,'K'))==1;
   r.put(p,B::Copper_Meter,1);r.step();
   ok&=output(r,p)==1&&row_for(r,p,'K').empty();
   check(ok,"inter-tick deadline survives temporarily absent comparator and optional save",total,passed);
  }
  {
   Rig r;
   const glm::ivec3 a{15,10,15},b{15,10,16},pa{16,10,15},pb{16,10,16};
   auto left=Block_Entity::make(Block_Entity_Type::Chest),right=Block_Entity::make(Block_Entity_Type::Chest);
   r.a.container_signal=[&](glm::ivec3 q)->std::optional<int>{if(q==a||q==b)return Copper_Meter::fullness(left,&right);return {};};
   r.put(a,B::Chest);r.put(b,B::Chest);r.floor(pa,B::Copper_Meter,1);r.floor(pb,B::Copper_Meter,1);r.step();
   right.slots[0]={B::Cobblestone,1};
   r.l.notify_chest_signal_between_ticks(r.a,a);r.l.notify_chest_signal_between_ticks(r.a,b);
   bool ok=remaining(row_for(r,pa,'K'))==2&&remaining(row_for(r,pb,'K'))==2;
   r.step();ok&=output(r,pa)==0&&output(r,pb)==0;
   r.step();ok&=output(r,pa)==1&&output(r,pb)==1;
   check(ok,"paired chest analog notification schedules both outward comparators two future passes",total,passed);
  }
 }
 for(auto bad:{"OC_COPPER 29 0 0 0\ng 1 1 1\nEND\n","OC_COPPER 28 0 0 0\nG 1 1 1 300\ng 1 1 1\nEND\n"}){
  Logic_Manager logic;std::istringstream s(bad);
  check(!logic.load(s),"reject orphan gate transitions and incompatible saves",total,passed);
 }
}
