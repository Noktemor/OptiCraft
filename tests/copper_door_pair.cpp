#define OPTICRAFT_FIXTURE_WOOD_DOOR
#include "fixtures/Copper_Boundary_Fixture.h"


// The pair adapter fixture owns notifications, just like Chunk_Manager's
// journal. Compile against the previous header too, where the adapter is absent.
template<class Access,class F> bool install_pair(Access& a,F f){
 if constexpr(requires{a.write_pair=f;}){a.write_pair=f;return true;}else return false;
}
int main(){
 int total=0,passed=0;
 auto test=[&](bool v,const char* n){check(v,n,total,passed);};
 constexpr auto door=static_cast<Block_Types>(267);
 for(bool cross:{false,true}) for(bool upper_source:{false,true}) {
  World w; Logic_Manager logic;
  const glm::ivec3 a{8,cross?31:12,8},b=a+glm::ivec3(0,1,0),lever=(upper_source?b:a)+glm::ivec3(1,0,0);
  w.loaded_chunks.insert(ck(a));w.loaded_chunks.insert(ck(b));w.loaded_chunks.insert(ck(lever));
  // Bits 0..1 must match. Bit 4 records power on both halves.
  // Use unrelated bits 5 and 6 to check preservation on each half.
  w.set(a,door,0x21);w.set(b,door,0x49);w.set(lever,Block_Types::Lever_On,0);logic.track(lever);
  auto access=w.access();int pair_calls=0, singles=0,notifications=0;bool reject=true,throw_failure=false,coherent=true;
  auto is_open=[&](glm::ivec3 p){return (w.blocks.at(key(p)).second&4)!=0;};
  auto both=[&](bool state){return is_open(a)==state&&is_open(b)==state;};
  access.write=[&](int x,int y,int z,Block_Types t,uint8_t m){glm::ivec3 p{x,y,z};if(p==a||p==b){++singles;if(reject&&p==b)return;}w.set(p,t,m);};
  auto callback=[&](glm::ivec3 x,glm::ivec3 y,Block_Types t,uint8_t mx,uint8_t my){
   ++pair_calls;if(throw_failure)throw std::bad_alloc();if(reject)return false;
   const bool cx=w.blocks.at(key(x)).second!=mx,cy=w.blocks.at(key(y)).second!=my;
   w.set(x,t,mx);w.set(y,t,my);
   coherent&=is_open(a)==is_open(b);
   if(cx){++notifications;logic.notify_block_changed(x,t,mx);}if(cy){++notifications;logic.notify_block_changed(y,t,my);}return true;
  };
  install_pair(access,callback);
  auto step=[&](){logic.step(access);return logic.take_changed();};
  auto latched=[&](){std::ostringstream s;logic.save(s);return s.str().find("C "+std::to_string(a.x)+" "+std::to_string(a.y)+" "+std::to_string(a.z)+"\n")!=std::string::npos;};
  auto power=[&](bool on){auto t=on?Block_Types::Lever_On:Block_Types::Lever;w.set(lever,t);logic.notify_block_changed(lever,t,0);};
  auto edits=step();test(both(false),"rejected opening leaves both closed");test(!latched(),"rejected opening does not latch");test(edits.empty(),"rejected opening not reported");
  reject=false;throw_failure=true;edits=step();test(both(false)&&!latched()&&edits.empty(),"allocation failure leaves door and latch intact");
  throw_failure=false;edits=step();test(both(true)&&latched(),"opening retried on next tick");test(edits.size()==2,"both changed cells reported");
  test(w.blocks.at(key(a)).second==0x35&&w.blocks.at(key(b)).second==0x5d,"unrelated metadata preserved");
  const int calls=pair_calls;edits=step();test(pair_calls==calls&&edits.empty(),"stable power does not rewrite door");
  power(false);reject=true;edits=step();test(both(true)&&latched(),"rejected closing retains latch");test(edits.empty(),"rejected closing not reported");
  // Remove the source completely. Only the latch can discover the door now.
  w.set(lever,Block_Types::Air);logic.notify_block_changed(lever,Block_Types::Air,0);
  reject=false;edits=step();test(both(false)&&!latched(),"closing retries without a source");
  test(edits.size()==2,"both closing edits reported");
  test(w.blocks.at(key(a)).second==0x21&&w.blocks.at(key(b)).second==0x49,"power bits cleared and other flags intact");test(singles==0&&notifications==4&&coherent,"pair-only coherent notifications");
  w.set(a,door,0x25);w.set(b,door,0x4d);edits=step();test(both(true)&&!latched()&&edits.empty(),"manual open remains unchanged");
  // Reload latch state while a powered door is open, then lose the source.
  power(true);logic.track(lever);step();test(latched(),"already open powered door latches");
  std::ostringstream saved;logic.save(saved);Logic_Manager restored;std::istringstream in(saved.str());test(restored.load(in),"latch reloads");
  w.set(lever,Block_Types::Air);restored.step(access);test(both(false),"restored latch closes without source");
 }
 // Missing adapter must not take the unsafe legacy sequential route.
 {World w;Logic_Manager logic;glm::ivec3 a{8,12,8},b{8,13,8},l{9,12,8};w.loaded_chunks.insert(ck(a));w.set(a,door,1);w.set(b,door,9);w.set(l,Block_Types::Lever_On);logic.track(l);auto access=w.access();logic.step(access);test(w.blocks[key(a)].second==1&&w.blocks[key(b)].second==9,"missing pair adapter fails closed");}
 std::cout<<"RESULT_DOOR "<<passed<<"/"<<total<<"\n";return passed==total?0:1;
}
