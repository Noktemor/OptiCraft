#include "entities/items/Dropped_Item.h"
#ifndef OLD_LIMIT
#include "world/storage/Coffer_Payload.h"
#endif
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <new>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstring>
#include <cerrno>
#ifndef OLD_LIMIT
#include "entities/items/Dropped_Item_Merge.h"
#endif
static thread_local long fail=-1;
void* operator new(std::size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
using B=Block_Types;
static std::FILE* test_scratch=nullptr;
static std::FILE* capture_scratch(){return test_scratch=std::tmpfile();}
static std::FILE* no_scratch(){return nullptr;}
static std::atomic<bool> gate_entered=false,gate_release=false,gate_timeout=false;
static std::FILE* gated_scratch(){
 gate_entered=true;
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(!gate_release.load()){
  if(std::chrono::steady_clock::now()>deadline){gate_timeout=true;return nullptr;}
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }
 return std::tmpfile();
}
static std::atomic<int> rotation_opens=0;
static std::atomic<bool> rotation_reject=false,rotation_gate=false;
static std::FILE* rotation_factory(){
 if(rotation_opens.fetch_add(1)==0)return std::tmpfile();
 if(rotation_reject.load())return nullptr;
 if(rotation_gate.load())return gated_scratch();
 return std::tmpfile();
}
static bool until(auto&& predicate){
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 do{if(predicate())return true;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(std::chrono::steady_clock::now()<deadline);
 return false;
}
struct Fault_Codec : Dropped_Item_Codec {
 static inline std::atomic<bool> reject=false,reject_read=false;
 static bool write(std::ostream& out,const Dropped_Item& item){if(reject.load())throw std::bad_alloc{};return Dropped_Item_Codec::write(out,item);}
 static bool read(std::istream& in,Dropped_Item& item){if(reject_read.load())throw std::bad_alloc{};return Dropped_Item_Codec::read(in,item);}
};
#ifdef __linux__
static std::FILE* full_scratch(){return std::fopen("/dev/full","wb+");}
#if defined(__GLIBC__)
// Test-only stream: block a write after an earlier extent was published.
// All cursor/data accesses run under Store's scratch mutex.
struct Gated_Cookie {
 char data[65536]{};size_t length=0,offset=0;
 std::atomic<bool> block=false,entered=false,release=false,timeout=false;
 std::atomic<bool> read_block=false,read_entered=false,read_release=false,read_timeout=false;
};
static Gated_Cookie cookie;
static ssize_t cookie_read(void* ptr,char* out,size_t n){
 auto& c=*static_cast<Gated_Cookie*>(ptr);
 if(c.read_block.load()){
  c.read_entered=true;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!c.read_release.load()){
   if(std::chrono::steady_clock::now()>deadline){c.read_timeout=true;errno=EIO;return -1;}
   std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
 }
 n=std::min(n,c.length-std::min(c.length,c.offset));
 if(n)std::memcpy(out,c.data+c.offset,n);c.offset+=n;return static_cast<ssize_t>(n);
}
static ssize_t cookie_write(void* ptr,const char* in,size_t n){
 auto& c=*static_cast<Gated_Cookie*>(ptr);
 if(c.block.load()){
  c.entered=true;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!c.release.load()){
   if(std::chrono::steady_clock::now()>deadline){c.timeout=true;errno=EIO;return -1;}
   std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
 }
 if(n>sizeof(c.data)-c.offset){errno=ENOSPC;return -1;}
 std::memcpy(c.data+c.offset,in,n);c.offset+=n;c.length=std::max(c.length,c.offset);return static_cast<ssize_t>(n);
}
static int cookie_seek(void* ptr,off64_t* offset,int whence){
 auto& c=*static_cast<Gated_Cookie*>(ptr);off64_t base=whence==SEEK_SET?0:whence==SEEK_CUR?c.offset:c.length;
 if(*offset < -base||*offset>off64_t(sizeof(c.data))-base){errno=EINVAL;return -1;}
 c.offset=static_cast<size_t>(base+*offset);*offset=c.offset;return 0;
}
static std::FILE* cookie_scratch(){
 cookie.offset=cookie.length=0;
 cookie_io_functions_t io{};io.read=cookie_read;io.write=cookie_write;io.seek=cookie_seek;
 auto* f=fopencookie(&cookie,"w+",io);if(f)setvbuf(f,nullptr,_IONBF,0);return f;
}
#endif
#endif
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[302].shape=Block_Shape::Button;m_properties[unsigned(B::Bow)].max_durability=1024;for(auto t:{B::Stone,B::Chest,B::Experience_Orb,B::Arrow,B::Rift_Coffer,B::Bow,static_cast<B>(302)}){auto& p=m_properties[static_cast<unsigned>(t)];p.name="registered";p.drop_id=-1;p.drop_count=1;p.drop_count_max=1;p.drop_chance=1.f;}}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
bool Block_Registry::is_reserved(Block_ID) const{return false;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
int main(){int passed=0,total=0;auto check=[&](bool b,const char* name){++total;passed+=b;if(!b)std::cout<<"FAIL "<<name<<'\n';};

#ifndef OLD_LIMIT
 {
  Dropped_Item arrow;arrow.stack={B::Arrow,1};arrow.position={4.5f,8.375f,7.3f};
  arrow.button_anchor=Arrow_Button_Anchor{{4,8,7},static_cast<B>(302),5};
  std::stringstream out;Dropped_Item reload;
  check(Dropped_Item_Codec::write(out,arrow)&&Dropped_Item_Codec::read(out,reload)&&
        Dropped_Item_Codec::equal(arrow,reload),"stuck button arrow reopens with its exact anchor");
  std::vector<Dropped_Item> arrows{arrow,reload};
  Dropped_Item_Merge::merge(arrows,[](auto){return true;});
  check(arrows.size()==2,"anchored arrows cannot merge and lose button state");
 }
#endif

#ifndef OLD_LIMIT
 {
  std::array<Item_Stack,Coffer_Payload::slots> contents{};
  contents[25]={B::Stone,37};Item_Stack packed;
  check(Coffer_Payload::pack(contents,packed)&&packed.coffer,"coffer item encodes");
  Dropped_Item_Manager staged;staged.spawn(packed,{10.f,80.f,-45.f},{});
  std::stringstream saved;staged.save(saved);Dropped_Item_Manager loaded;
  check(loaded.load(saved)&&loaded.size()==1&&Coffer_Payload::equal(packed,loaded.get_items()[0].stack),
        "packed coffer survives drop reload");
  std::stringstream dormant_file;staged.save(dormant_file);Dropped_Item_Manager dormant;
  check(dormant.load_streaming(dormant_file)&&dormant.size()==1,"packed coffer loads through dormant store");
  std::stringstream dormant_snapshot;dormant.save(dormant_snapshot);Dropped_Item_Manager retrieved;
  check(retrieved.load(dormant_snapshot)&&retrieved.size()==1&&Coffer_Payload::equal(packed,retrieved.get_items()[0].stack),
        "dormant coffer round trip retains contents");
 }
#endif
 Dropped_Item_Manager m;
 for(int i=0;i<1024;++i)m.spawn({B::Stone,1},{float(i),0,0},{});
 check(m.size()==1024,"1024 resources retained");
 check(m.get_items().front().position.x==0,"oldest preserved");
 std::function<void()> op;
 bool prepared=m.prepare_player_drops({0,0,0},B::Chest,true,0,{},op);
 check(prepared,"mining after 1024 drops");if(prepared)op();
 check(m.size()==1025,"mining keeps earlier items");
 prepared=m.prepare_piston_drops({{{5,0,0},B::Stone}},op);check(prepared,"piston after 1024 drops");if(prepared)op();
 check(m.size()==1026,"piston keeps previous drops");
 prepared=m.prepare_blast_drops({{{2000,0,0},B::Stone,{}}},{2000,0,0},1.f,op);check(prepared,"blast after 1024 drops");if(prepared)op();
 check(m.size()==1027,"blast keeps distant items");
 check(m.spawn_thrown({B::Arrow,1},{0,1,0},{1,0,0}),"loot does not block projectile");
#ifndef OLD_LIMIT
 for(int i=1;i<300;++i)check(m.spawn_thrown({B::Arrow,1},{0,1,0},{1,0,0}),"projectile admission");
 check(!m.spawn_thrown({B::Arrow,1},{0,1,0},{1,0,0}),"projectile-only cap");
 check(m.size()==1327,"no eviction at projectile cap");
 Item_Stack named{B::Bow,1,7,1};named.custom_name="special \"quoted\" name \\ path";
 named.enchant_mending=1;named.enchant_bow_force=5;
 m.spawn(named,{-12.123456f,55.25f,400.33f},{.125f,-3.25f,1.75f},.712345f);
 m.spawn_experience({2,4,6},11);
 auto snapshot=[](const Dropped_Item_Manager& d){std::ostringstream out;d.save(out);return out.str();};
 auto text=snapshot(m);check(text.starts_with("OC_DROPS 1 1030\n"),"only loot and XP saved");
 Dropped_Item_Manager loaded;std::istringstream in(text);check(loaded.load(in),"load snapshot");
 check(loaded.size()==1030,"projectiles not re-created");check(snapshot(loaded)==text,"exact serialized roundtrip");
 const auto& n=loaded.get_items()[1027];check(n.stack.custom_name==named.custom_name&&n.stack.damage==7&&n.stack.count==1&&n.stack.enchant_durability==1&&n.stack.enchant_mending==1&&n.stack.enchant_bow_force==5,"complete metadata");
 check(n.position==m.get_items()[1327].position&&n.velocity==m.get_items()[1327].velocity&&n.pickup_delay==m.get_items()[1327].pickup_delay&&n.phase==m.get_items()[1327].phase,"float state exact");
 check(loaded.get_items()[1028].experience+loaded.get_items()[1029].experience==11,"XP roundtrip");
 // Rest proofs describe live chunk instances, never persistent game state.
 auto proof=n;proof.rest_instance=123;proof.rest_blocks_version=456;
 std::ostringstream plain,with_proof;
 check(Dropped_Item_Codec::write(plain,n)&&Dropped_Item_Codec::write(with_proof,proof)&&plain.str()==with_proof.str(),"rest proof not serialized");
 std::istringstream proof_input(with_proof.str());
 check(Dropped_Item_Codec::read(proof_input,proof)&&proof.rest_instance==0&&proof.rest_blocks_version==0&&Dropped_Item_Codec::equal(n,proof),"decode discards stale rest proof");
 for(auto bad:{std::string("OC_DROPS 9 0\n"),std::string("OC_DROPS 1 1\n"),text.substr(0,text.size()-12),text+"junk",std::string("OC_DROPS 1 18446744073709551615\n"),std::string("OC_DROPS 1 1\n65536 1 0 0 0 0 0 0 0 0 \"\" 0 0 0 0 0 0 0 0 0 0 0\n")}){std::istringstream b(bad);check(!loaded.load(b)&&snapshot(loaded)==text,"bad snapshot preserves live items");}
 for(int i=0;i<64;++i){std::istringstream b(text);fail=i;bool ok=loaded.load(b);fail=-1;check(snapshot(loaded)==text,"allocation fault never partially replaces data");(void)ok;}
 // Real spatial merge, with a modeled loaded-chunk predicate.
 auto drop=[](Item_Stack stack,glm::vec3 pos){Dropped_Item d;d.stack=std::move(stack);d.position=pos;return d;};
 Item_Stack a{B::Stone,50},b{B::Stone,20},c{B::Stone,3};c.custom_name="separate name";
 Item_Stack enchanted{B::Stone,4};enchanted.enchant_fortune=1;
 std::vector<Dropped_Item> cells{drop(a,{-.1f,0,0}),drop(b,{.1f,0,0}),drop(c,{.2f,0,0}),drop(enchanted,{.3f,0,0}),drop({B::Stone,8},{100,0,0}),drop({B::Stone,9},{100.1f,0,0})};
 auto resident=[](glm::vec3 p){return p.x<50.f;};
 Dropped_Item_Merge::merge(cells,resident);
 check(cells.size()==6&&cells[0].stack.count==64&&cells[1].stack.count==6,"partial merge across negative cell boundary");
 check(cells[2].stack.custom_name==c.custom_name&&cells[2].stack.count==3&&cells[3].stack.enchant_fortune==1&&cells[3].stack.count==4,"no metadata loss in merge");
 check(cells[4].stack.count==8&&cells[5].stack.count==9,"unloaded items not merged");
 const std::vector<Dropped_Item> original{drop({B::Stone,1},{.1f,0,0}),drop({B::Stone,2},{.2f,0,0})};
 for(int i=0;i<8;++i){auto copy=original;fail=i;Dropped_Item_Merge::merge(copy,resident);fail=-1;int sum=0;for(const auto& d:copy)sum+=d.stack.count;check(sum==3&&(copy.size()==1||copy.size()==2),"merge allocation fault retains items");}
 std::vector<Dropped_Item> distant;for(int i=0;i<10000;++i)distant.push_back(drop({B::Stone,1},{float(i*4),0,0}));
 Dropped_Item_Merge::merge(distant,[](glm::vec3){return true;});check(distant.size()==10000,"10000 dispersed items no spurious merge");
 std::istringstream empty("OC_DROPS 1 0\n");check(loaded.load(empty)&&loaded.size()==0,"empty snapshot replaces state");
#ifndef BASELINE_RESIDENCY
 // Actual manager residency, persistence and explosion routes with a model chunk set.
 using K=Dropped_Item_Residency::Key;
 std::vector<K> resident_keys{{0,0,0}};size_t probes=0,enumerated=0;
 auto has=[&](const K& k){++probes;return std::find(resident_keys.begin(),resident_keys.end(),k)!=resident_keys.end();};
 auto enumerate=[&](auto&& visit){for(const auto& k:resident_keys){++enumerated;visit(k);}};
 auto refresh=[&](Dropped_Item_Manager& d){return d.refresh_residency(resident_keys.size(),has,enumerate);};
 Dropped_Item_Manager sleeping;
 for(int i=0;i<10000;++i)sleeping.spawn({B::Stone,1},{float(32+32*(i%100)),1,0},{});
 sleeping.spawn(named,{-.125f,1,0},{});sleeping.spawn({B::Stone,1},{1,1,1},{});
 check(refresh(sleeping)&&sleeping.size()==10002&&sleeping.get_items().size()==1&&sleeping.dormant_size()==10001,"separate dormant and active owners");
 probes=enumerated=0;
 for(int t=0;t<20;++t)check(refresh(sleeping),"quiet residency pass");
 check(probes==20&&enumerated==20,"quiet passes inspect one active item and one loaded chunk, not 10001 dormant items");
 std::cout<<"QUIET_ACTIVE_PROBES "<<probes<<" LOADED_KEYS "<<enumerated<<" OLD_ACTIVE_VISITS_LOWER_BOUND "<<20*sleeping.size()<<'\n';
 resident_keys.push_back({-1,0,0});resident_keys.push_back({1,0,0});
 check(refresh(sleeping)&&sleeping.get_items().size()==102&&sleeping.dormant_size()==9900,"wake two chunks including negative coordinate");
 bool exact=false;for(const auto& item:sleeping.get_items())if(item.stack.custom_name==named.custom_name)exact=item.stack.count==named.count&&item.stack.damage==7&&item.stack.enchant_bow_force==5&&item.position.x==-.125f;
 check(exact,"wake retains exact metadata and position");
 resident_keys={{0,0,0}};check(refresh(sleeping)&&sleeping.get_items().size()==1,"park again without duplication");
 const auto stored=snapshot(sleeping);Dropped_Item_Manager reload;std::istringstream saved(stored);
 check(reload.load(saved)&&reload.size()==10002&&snapshot(reload)==stored,"save includes all dormant items in legacy format");
 check(refresh(reload)&&reload.dormant_size()==10001,"rebuild dormant index after load");
 std::istringstream broken(stored.substr(0,stored.size()-10));check(!reload.load(broken)&&reload.size()==10002&&reload.dormant_size()==10001,"failed load preserves dormant items");
 check(sleeping.prepare_blast_drops({{{32,1,0},B::Stone,{}}},{32,1,0},2.f,op),"prepare blast intersecting dormant chunk");op();
 check(sleeping.size()==9903&&sleeping.dormant_size()==9901,"blast removes 100 old dormant items but retains new drop");
 op();check(sleeping.size()==9903,"repeat commit does not duplicate fresh loot");
 sleeping.clear();check(sleeping.size()==0&&sleeping.dormant_size()==0,"clear removes both owners");
 // Preparation failure must not lose an item or create a second owner.
 for(int n=0;n<16;++n){Dropped_Item_Manager fault;fault.spawn(named,{-1,1,0},{});fault.spawn(named,{-33,1,0},{});
  fail=n;refresh(fault);fail=-1;check(fault.size()==2&&fault.get_items().size()+fault.dormant_size()==2,"park allocation fault conserves objects");
  refresh(fault);check(fault.dormant_size()==2,"park retry completes");
  resident_keys={{-1,0,0},{-2,0,0}};fail=n;refresh(fault);fail=-1;check(fault.size()==2,"wake allocation fault conserves objects");
  check(refresh(fault)&&fault.get_items().size()==2&&fault.dormant_size()==0,"wake retry completes");resident_keys={{0,0,0}};
 }
 // Force a wake allocation rather than reusing the capacity of parked items.
 Dropped_Item_Manager grow;for(int i=0;i<64;++i)grow.spawn({B::Stone,1},{32,1,0},{});
 refresh(grow);for(int i=0;i<64;++i)grow.spawn({B::Stone,1},{1,1,0},{});
 resident_keys={{0,0,0},{1,0,0}};fail=0;bool ready=refresh(grow);fail=-1;
 check(!ready&&grow.size()==128&&grow.dormant_size()==64,"failed wake explicitly reports not ready");
 check(refresh(grow)&&grow.get_items().size()==128&&grow.dormant_size()==0,"failed wake recovers without loss");
 // Disk-backed dormant ownership: real manager, real codec, real scratch I/O.
 resident_keys={{0,0,0}};
 Dropped_Item_Manager spilled;
 for(int i=0;i<10000;++i)spilled.spawn(named,{float(32+32*(i%100)),1,0},{});
 spilled.spawn({B::Stone,1},{1,1,1},{});
 check(refresh(spilled)&&spilled.dormant_ram_size()==10000,"all 10000 dormant items initially in RAM");
 const auto unspilled=snapshot(spilled);
 for(int i=0;i<100;++i)check(spilled.spill_dormant_batch(),"one scratch batch per bucket");
 check(spilled.dormant_ram_size()==0&&spilled.dormant_disk_size()==10000&&spilled.size()==10001,"all 10000 transferred to disk owner");
 std::cout<<"DORMANT_RAM_RECORDS_BEFORE 10000 AFTER "<<spilled.dormant_ram_size()<<" DISK "<<spilled.dormant_disk_size()<<'\n';
 check(snapshot(spilled)==unspilled,"checkpoint output byte-identical to RAM-only snapshot");
 resident_keys.push_back({1,0,0});check(refresh(spilled)&&spilled.dormant_disk_size()==9900&&spilled.get_items().size()==101,"read only returning chunk");
 check(spilled.get_items().back().stack.custom_name==named.custom_name,"scratch exact named stack");
 resident_keys={{0,0,0}};refresh(spilled);
 for(int i=0;i<100;++i)spilled.spill_dormant_batch();
 check(spilled.dormant_disk_size()==10000,"repeat park and spill no duplicate");
 check(until([&]{return spilled.prepare_blast_drops({{{32,1,0},B::Stone,{}}},{32,1,0},2.f,op);}),"blast prepares intersecting scratch bucket");
 check(spilled.dormant_disk_size()==9900,"blast does not materialize distant buckets");op();
 check(spilled.size()==9902&&spilled.dormant_disk_size()==9900,"blast destroys old spilled drops, retains fresh loot");
 op();check(spilled.size()==9902,"scratch blast idempotent");
 Dropped_Item_Manager restored;std::istringstream checkpoint(snapshot(spilled));
 check(restored.load(checkpoint)&&restored.size()==9902,"canonical checkpoint restores without scratch file");
 spilled.clear();check(spilled.size()==0&&spilled.dormant_disk_size()==0,"clear releases disk ownership");
 // A dense bucket spans multiple extents, with a RAM tail until the next pass.
 Dropped_Item_Manager dense;for(int i=0;i<600;++i)dense.spawn(named,{32,1,0},{});refresh(dense);
 const auto dense_text=snapshot(dense);
 check(dense.spill_dormant_batch()&&dense.dormant_disk_size()==256&&dense.dormant_ram_size()==344,"batch budget 256");
 check(dense.spill_dormant_batch()&&dense.dormant_disk_size()==512&&dense.dormant_ram_size()==88,"multiple extents");
 check(snapshot(dense)==dense_text,"mixed disk and RAM checkpoint exact");
 check(dense.spill_dormant_batch()&&dense.dormant_disk_size()==600&&dense.dormant_ram_size()==0,"last partial extent");
 resident_keys={{0,0,0},{1,0,0}};check(refresh(dense)&&dense.get_items().size()==600&&dense.dormant_disk_size()==0&&snapshot(dense)==dense_text,"wake all extents in order");
 resident_keys={{0,0,0}};
 for(int n=0;n<40;++n){Dropped_Item_Manager f;f.spawn(named,{32,1,0},{});refresh(f);const auto expected=snapshot(f);
  fail=n;f.spill_dormant_batch();fail=-1;
  if(f.size()!=1||snapshot(f)!=expected)std::cout<<"SPILL N "<<n<<" ram "<<f.dormant_ram_size()<<" disk "<<f.dormant_disk_size()<<" expected "<<expected<<" got "<<snapshot(f)<<"\n";check(f.size()==1&&snapshot(f)==expected,"spill allocation fault preserves owner and metadata");
  for(int i=0;i<2;++i)f.spill_dormant_batch();check(f.dormant_disk_size()==1,"spill retry");
  resident_keys={{0,0,0},{1,0,0}};fail=n;refresh(f);fail=-1;
  if(f.size()!=1||snapshot(f)!=expected)std::cout<<"WAKE N "<<n<<" ram "<<f.dormant_ram_size()<<" disk "<<f.dormant_disk_size()<<" got "<<snapshot(f)<<"\n";check(f.size()==1&&snapshot(f)==expected,"wake allocation fault preserves owner and metadata");
  check(refresh(f)&&f.dormant_disk_size()==0&&f.get_items().size()==1,"wake retry");resident_keys={{0,0,0}};
 }
 using Scratch_Store=Dropped_Item_Residency::Store<Dropped_Item,Dropped_Item_Codec>;
 auto park_one=[&](Scratch_Store& store){std::vector<Dropped_Item> active{drop(named,{32,1,0})};store.park(active,[](const K&){return false;},[](const Dropped_Item&){return true;});};
 Scratch_Store unavailable(no_scratch);park_one(unavailable);
 check(!unavailable.spill_one()&&unavailable.ram_size()==1&&unavailable.disk_size()==0,"scratch open failure retains RAM owner");
#ifdef __linux__
 Scratch_Store full(full_scratch);park_one(full);
 check(!full.spill_one()&&full.ram_size()==1&&full.disk_size()==0,"scratch write or flush failure retains RAM owner");
#endif
 Scratch_Store corrupt(capture_scratch);park_one(corrupt);check(corrupt.spill_one()&&test_scratch,"scratch file prepared");
 if(test_scratch){std::fseek(test_scratch,0,SEEK_SET);std::fputc('!',test_scratch);std::fflush(test_scratch);}
 int visited=0;check(!corrupt.for_each([&](const Dropped_Item&){++visited;})&&visited==0,"checksum rejects corrupted extent during snapshot");
 check(!corrupt.prepare_edit([](const K&){return true;})&&corrupt.disk_size()==1,"corrupt extent blocks destructive preflight");
 std::vector<Dropped_Item> failed_wake;
 check(!corrupt.wake(failed_wake,1,[](const K&){return true;},[](auto&& v){v(K{1,0,0});})&&failed_wake.empty()&&corrupt.disk_size()==1,"corrupt extent blocks wake without deleting reference");

 // Asynchronous runtime path: deterministic gates, not speed assumptions.
 using Status=Scratch_Store::Spill_Status;
 auto finish=[&](auto& store,auto expected){
  bool correct=false;const bool done=until([&]{auto s=store.poll_spill();if(s==decltype(s)::Pending)return false;correct=s==expected;return true;});return done&&correct;
 };
 auto all_loaded=[](const K&){return true;};auto enum_one=[](auto&& v){v(K{1,0,0});};
 Scratch_Store async(gated_scratch);park_one(async);
 check(async.service_spill()==Status::Pending,"enqueue async spill");
 check(until([]{return gate_entered.load();}),"worker entered blocked scratch open");
 check(async.poll_spill()==Status::Pending&&async.ram_size()==1&&async.disk_size()==0,"blocked worker leaves owner in RAM");
 int count=0;check(async.for_each([&](const Dropped_Item& i){count+=i.stack.count;})&&count==named.count,"snapshot sees pending RAM owner without waiting for open");
 std::vector<Dropped_Item> returned;
 check(async.wake(returned,1,all_loaded,enum_one)&&returned.size()==1&&async.size()==0,"wake cancels pending publication");
 park_one(async); // same key, new incarnation while old write remains in flight
 check(async.service_spill()==Status::Pending&&async.ram_size()==1,"no second in-flight job");
 gate_release=true;
 check(finish(async,Status::Discarded)&&!gate_timeout&&async.ram_size()==1&&async.disk_size()==0,"stale same-key completion discarded");
 check(async.service_spill()==Status::Pending&&finish(async,Status::Published)&&async.disk_size()==1&&async.ram_size()==0,"retry publishes exactly one owner");
 count=0;check(async.for_each([&](const Dropped_Item& i){count+=i.stack.count;})&&count==named.count,"published disk snapshot exact");
 returned.clear();check(async.wake(returned,1,all_loaded,enum_one)&&returned.size()==1&&async.size()==0,"disk wake exact");
 // Append while a prefix is in flight, and ensure later arrivals remain in RAM.
 park_one(async);check(async.service_spill()==Status::Pending,"prefix queued");park_one(async);
 check(finish(async,Status::Published)&&async.disk_size()==1&&async.ram_size()==1,"append preserves staged prefix and RAM tail");
 check(async.service_spill()==Status::Pending&&finish(async,Status::Published)&&async.disk_size()==2,"second prefix commits");
 async.clear();check(async.size()==0&&async.poll_spill()==Status::Idle,"clear joins and resets worker");
 // Snapshot and destructive edit while a job is uncommitted.
 gate_entered=false;gate_release=false;gate_timeout=false;
 Scratch_Store blast(gated_scratch);park_one(blast);check(blast.service_spill()==Status::Pending&&until([]{return gate_entered.load();}),"blast job blocked");
 check(blast.prepare_edit(all_loaded),"prepare edit of pending RAM bucket");blast.erase_prepared(all_loaded,[](const auto&){return true;});
 gate_release=true;check(finish(blast,Status::Discarded)&&blast.size()==0&&!gate_timeout,"blast cannot resurrect erased items");
 Scratch_Store failed(no_scratch);park_one(failed);
 check(failed.service_spill()==Status::Pending&&finish(failed,Status::Failed)&&failed.ram_size()==1&&failed.disk_size()==0,"async open failure preserves RAM owner");
#ifdef __linux__
 Scratch_Store failed_write(full_scratch);park_one(failed_write);
 check(failed_write.service_spill()==Status::Pending&&finish(failed_write,Status::Failed)&&failed_write.ram_size()==1,"async write failure preserves RAM owner");
#endif
 using Fault_Store=Dropped_Item_Residency::Store<Dropped_Item,Fault_Codec>;
 Fault_Store worker_fault;std::vector<Dropped_Item> fault_active{drop(named,{32,1,0})};worker_fault.park(fault_active,[](const K&){return false;},[](const auto&){return true;});
 Fault_Codec::reject=true;check(worker_fault.service_spill()==Fault_Store::Spill_Status::Pending&&finish(worker_fault,Fault_Store::Spill_Status::Failed)&&worker_fault.ram_size()==1,"worker allocation failure preserves owner");
 Fault_Codec::reject=false;check(worker_fault.service_spill()==Fault_Store::Spill_Status::Pending&&finish(worker_fault,Fault_Store::Spill_Status::Published)&&worker_fault.disk_size()==1,"worker survives failure and retries");
 for(int n=0;n<12;++n){Scratch_Store f;park_one(f);fail=n;auto status=f.service_spill();fail=-1;
  if(status==Status::Pending)check(finish(f,Status::Published),"prepared job completes");else check(status==Status::Failed,"owner allocation failure reported");
  check(f.size()==1,"owner allocation failure or publication preserves count");
  if(f.disk_size()==0)check(f.service_spill()==Status::Pending&&finish(f,Status::Published),"owner failure retries");else check(true,"already published");
  count=0;check(f.for_each([&](const auto& i){count+=i.stack.count;})&&count==named.count,"exact metadata after owner failure or publication");
 }
 // Completed but unpolled job is joined/discarded by clear, then a new world uses a new file.
 Scratch_Store lifecycle;park_one(lifecycle);check(lifecycle.service_spill()==Status::Pending,"lifecycle job queued");lifecycle.clear();
 check(lifecycle.size()==0&&lifecycle.poll_spill()==Status::Idle,"lifecycle drains without publication");park_one(lifecycle);
 check(lifecycle.service_spill()==Status::Pending&&finish(lifecycle,Status::Published)&&lifecycle.size()==1,"new lifecycle starts independent worker");
 // Compare the retained synchronous route against the same blocked factory.
 gate_entered=false;gate_release=false;gate_timeout=false;
 Scratch_Store synchronous(gated_scratch);park_one(synchronous);std::atomic<bool> sync_done=false;bool sync_ok=false;
 std::thread old_caller([&]{sync_ok=synchronous.spill_one();sync_done=true;});
 check(until([]{return gate_entered.load();})&&!sync_done.load(),"synchronous route cannot return during blocked open");
 gate_release=true;old_caller.join();check(sync_ok&&sync_done.load()&&!gate_timeout&&synchronous.disk_size()==1,"synchronous comparison completes after release");
#if defined(__linux__) && defined(__GLIBC__)
 Scratch_Store contention(cookie_scratch);park_one(contention);
 check(contention.service_spill()==Status::Pending&&finish(contention,Status::Published),"first extent published before contention");
 std::vector<Dropped_Item> second{drop(named,{64,1,0})};contention.park(second,[](const K&){return false;},[](const auto&){return true;});
 cookie.block=true;cookie.entered=false;cookie.release=false;cookie.timeout=false;
 check(contention.service_spill()==Status::Pending&&until([]{return cookie.entered.load();}),"second write holds scratch lock");
 returned.clear();auto one_loaded=[](const K& k){return k==K{1,0,0};};
 check(!contention.wake(returned,1,one_loaded,enum_one)&&returned.empty()&&contention.size()==2&&!cookie.timeout,"wake does not wait on writer or discard extent");
 check(!contention.prepare_edit(one_loaded)&&contention.size()==2&&!cookie.timeout,"destructive edit does not wait on writer");
 cookie.release=true;check(finish(contention,Status::Published)&&contention.disk_size()==2&&!cookie.timeout,"both extents remain valid after writer release");
 check(contention.wake(returned,1,one_loaded,enum_one)&&returned.size()==1&&contention.disk_size()==1&&contention.size()==1,"wake retry after writer release");
#endif
 std::cout<<"ASYNC_WRITE_GATE 1 CANCEL_WAKE 1 CANCEL_BLAST 1\n";
 // Actual tick route: bounded reads from the last extent, canonical order
 // preserved across partial publication and append to the RAM tail.
 Scratch_Store reader;std::vector<Dropped_Item> many;
 for(int i=0;i<600;++i){auto item=drop(named,{32,1,0});item.age=float(i);many.push_back(std::move(item));}
 reader.park(many,[](const K&){return false;},[](const auto&){return true;});
 auto ordered=[&](Scratch_Store& store){std::vector<float> ages;bool ok=store.for_each([&](const auto& i){ages.push_back(i.age);});return std::pair{ok,std::move(ages)};};
 const auto expected=ordered(reader);
 check(reader.spill_one()&&reader.spill_one()&&reader.spill_one()&&reader.disk_size()==600,"three read extents prepared");
 check(!reader.wake_async(many,1,all_loaded,enum_one)&&many.empty()&&reader.disk_size()==600,"wake enqueues without synchronous publication");
 check(finish(reader,Status::Published)&&reader.disk_size()==512&&reader.ram_size()==88&&ordered(reader)==expected,"one tail extent and order preserved");
 check(!reader.wake_async(many,1,all_loaded,enum_one)&&finish(reader,Status::Published)&&reader.disk_size()==256&&ordered(reader)==expected,"second extent preserves order");
 check(!reader.wake_async(many,1,all_loaded,enum_one)&&finish(reader,Status::Published)&&reader.disk_size()==0&&ordered(reader)==expected,"third extent preserves order");
 check(!reader.wake_async(many,1,all_loaded,enum_one)&&many.size()==256&&reader.size()==344,"first bounded active publication");
 check(!reader.wake_async(many,1,all_loaded,enum_one)&&many.size()==512&&reader.size()==88,"second bounded active publication");
 check(reader.wake_async(many,1,all_loaded,enum_one)&&many.size()==600&&reader.size()==0,"last bounded active publication");
 for(size_t i=0;i<many.size();++i)check(many[i].age==float(i),"ordered active item");
 Scratch_Store ahead;park_one(ahead);check(ahead.spill_one(),"prefetch extent");
 check(!ahead.prefetch_one([](const K&){return false;})&&ahead.disk_size()==1,"no speculative read outside requested keys");
 check(ahead.prefetch_one(all_loaded)&&finish(ahead,Status::Published)&&ahead.ram_size()==1&&ahead.disk_size()==0,"requested prefetch materializes dormant only");
 check(ahead.service_spill(all_loaded)==Status::Idle&&ahead.ram_size()==1,"requested bucket not immediately spilled again");
 returned.clear();check(ahead.wake_async(returned,1,all_loaded,enum_one)&&returned.size()==1&&ahead.size()==0,"prefetched object wakes immediately");
 Scratch_Store edit;park_one(edit);check(edit.spill_one(),"edit extent");
 check(!edit.prepare_edit_async(all_loaded)&&edit.disk_size()==1,"edit cannot commit before read");
 check(finish(edit,Status::Published)&&edit.service_spill()==Status::Idle&&edit.ram_size()==1,"edit hold prevents immediate respill");
 check(edit.prepare_edit_async(all_loaded),"edit retry ready");edit.erase_prepared(all_loaded,[](const auto&){return true;});check(edit.size()==0,"edit does not resurrect resources");
 Scratch_Store broken_read(capture_scratch);park_one(broken_read);check(broken_read.spill_one(),"corrupt async extent prepared");
 std::fseek(test_scratch,0,SEEK_SET);std::fputc('!',test_scratch);std::fflush(test_scratch);returned.clear();
 check(!broken_read.wake_async(returned,1,all_loaded,enum_one)&&finish(broken_read,Status::Failed)&&broken_read.disk_size()==1&&returned.empty(),"corrupt read retains disk owner");
 for(int n=0;n<4;++n){Scratch_Store f;park_one(f);check(f.spill_one(),"allocation test extent");returned.clear();
  fail=n;bool ready=f.wake_async(returned,1,all_loaded,enum_one);fail=-1;check(!ready&&f.size()==1,"enqueue failure preserves owner");
  check(until([&]{return f.wake_async(returned,1,all_loaded,enum_one);})&&returned.size()==1&&f.size()==0,"read enqueue retry");
 }
 // Force allocation failure at completion publication, not on the worker.
 Scratch_Store publish_fault;park_one(publish_fault);check(publish_fault.spill_one()&&publish_fault.prefetch_one(all_loaded),"publication fault extent");
 bool failed_publish=false;check(until([&]{fail=0;auto st=publish_fault.poll_spill();fail=-1;if(st==Status::Pending)return false;failed_publish=st==Status::Failed;return true;})&&failed_publish&&publish_fault.disk_size()==1&&publish_fault.ram_size()==0,"read publication allocation failure preserves disk owner");
 check(publish_fault.prefetch_one(all_loaded)&&finish(publish_fault,Status::Published)&&publish_fault.size()==1,"read publication retry");
#if defined(__linux__) && defined(__GLIBC__)
 Scratch_Store gated_read(cookie_scratch);park_one(gated_read);check(gated_read.spill_one(),"blocked read extent");
 cookie.read_block=true;cookie.read_entered=false;cookie.read_release=false;cookie.read_timeout=false;
 returned.clear();check(!gated_read.wake_async(returned,1,all_loaded,enum_one)&&until([]{return cookie.read_entered.load();}),"read executes on background thread");
 check(!gated_read.wake_async(returned,1,all_loaded,enum_one)&&returned.empty()&&gated_read.disk_size()==1&&!cookie.read_timeout,"tick returns while actual read blocked");
 check(!gated_read.prepare_edit_async(all_loaded)&&!cookie.read_timeout,"edit preflight returns during blocked read");
 cookie.read_release=true;check(until([&]{return gated_read.wake_async(returned,1,all_loaded,enum_one);})&&returned.size()==1&&!cookie.read_timeout,"blocked read retry exact");cookie.read_block=false;
 // Same gated I/O through the retained previous synchronous path.
 Scratch_Store old_read(cookie_scratch);park_one(old_read);check(old_read.spill_one(),"comparison extent");
 cookie.read_block=true;cookie.read_entered=false;cookie.read_release=false;cookie.read_timeout=false;std::atomic<bool> read_done=false;bool read_success=false;returned.clear();
 std::thread old_reader([&]{read_success=old_read.wake(returned,1,all_loaded,enum_one);read_done=true;});
 check(until([]{return cookie.read_entered.load();})&&!read_done.load(),"old wake waits on blocked fread");cookie.read_release=true;old_reader.join();
 check(read_success&&read_done&&returned.size()==1&&!cookie.read_timeout,"old wake returns only after release");cookie.read_block=false;
#endif
 // Failure of one extent must not starve a healthy loaded bucket.
 Scratch_Store fair(capture_scratch);park_one(fair);std::vector<Dropped_Item> far{drop(named,{64,1,0})};fair.park(far,[](const K&){return false;},[](const auto&){return true;});
 check(fair.spill_one()&&fair.spill_one(),"two fair read extents");
 std::fseek(test_scratch,0,SEEK_SET);std::fputc('!',test_scratch);std::fflush(test_scratch);returned.clear();
 auto enum_two=[](auto&& v){v(K{1,0,0});v(K{2,0,0});};
 check(!fair.wake_async(returned,2,all_loaded,enum_two)&&finish(fair,Status::Failed),"first corrupted bucket rejected");
 check(!fair.wake_async(returned,2,all_loaded,enum_two)&&finish(fair,Status::Published),"healthy key serviced despite corrupt neighbor");
 check(!fair.wake_async(returned,2,all_loaded,enum_two)&&returned.size()==1&&returned.front().position.x==64&&fair.disk_size()==1,"healthy bucket wakes while corrupt one remains owned");
 Fault_Store faulty_reader;std::vector<Dropped_Item> ra{drop(named,{32,1,0})};faulty_reader.park(ra,[](const K&){return false;},[](const auto&){return true;});
 check(faulty_reader.spill_one(),"worker read fault extent");Fault_Codec::reject_read=true;
 check(faulty_reader.prefetch_one(all_loaded)&&finish(faulty_reader,Fault_Store::Spill_Status::Failed)&&faulty_reader.disk_size()==1,"worker allocation failure leaves disk owner");
 Fault_Codec::reject_read=false;check(faulty_reader.prefetch_one(all_loaded)&&finish(faulty_reader,Fault_Store::Spill_Status::Published)&&faulty_reader.ram_size()==1,"worker read retries successfully");
 Dropped_Item_Manager actual;for(int i=0;i<600;++i)actual.spawn(named,{32,1,0},{});
 resident_keys={{0,0,0}};check(refresh(actual)&&actual.spill_dormant_batch()&&actual.spill_dormant_batch()&&actual.spill_dormant_batch(),"actual manager async wake setup");
 const auto actual_before=snapshot(actual);resident_keys={{0,0,0},{1,0,0}};
 check(!actual.refresh_residency_async(resident_keys.size(),has,enumerate)&&actual.dormant_disk_size()==600&&actual.get_items().empty(),"actual tick route schedules instead of synchronously reading");
 check(until([&]{return actual.refresh_residency_async(resident_keys.size(),has,enumerate);})&&actual.get_items().size()==600&&snapshot(actual)==actual_before,"actual manager preserves canonical state");
 // Compaction: a permanently sleeping bucket prevents the old whole-file
 // reset, while a second bucket repeatedly wakes and spills.
 auto park_at=[&](Scratch_Store& st,float x,int n){
  std::vector<Dropped_Item> v;for(int i=0;i<n;++i){auto item=drop(named,{x,1,0});item.age=float(i);v.push_back(std::move(item));}
  st.park(v,[](const K&){return false;},[](const auto&){return true;});
 };
 auto churn=[&](Scratch_Store& st,int cycles){
  park_at(st,32,600);for(int i=0;i<3;++i)if(!st.spill_one())return false;
  for(int i=0;i<cycles;++i){
   park_at(st,64,100);for(int j=0;j<2;++j)if(!st.spill_one())return false;
   std::vector<Dropped_Item> v;
   if(!st.wake(v,1,[](const K& k){return k==K{2,0,0};},[](auto&& visit){visit(K{2,0,0});})||v.size()!=100)return false;
  }
  return st.disk_size()==600&&st.ram_size()==0;
 };
 auto enqueue_compaction=[&](Scratch_Store& st){
  for(int i=0;i<100;++i)if(st.service_spill()==Status::Pending)return true;
  return false;
 };
 auto drain_compaction=[&](Scratch_Store& st){
  return until([&]{st.service_spill();return !st.compacting()&&st.scratch_bytes()==st.live_disk_bytes();});
 };
 Scratch_Store compact(std::tmpfile,1),append_only(std::tmpfile,std::numeric_limits<size_t>::max());
 check(churn(compact,100)&&churn(append_only,100),"100 repeated wake/spill cycles with stable anchor");
 const auto before_compact=compact.scratch_bytes();const auto compact_expected=ordered(compact);
 check(before_compact==append_only.scratch_bytes()&&before_compact>compact.live_disk_bytes()*2,"append-only growth reproduced");
 check(enqueue_compaction(compact)&&compact.compacting(),"rotation queues bounded extent");
 check(finish(compact,Status::Published)&&compact.disk_size()==600&&ordered(compact)==compact_expected,"mixed-file checkpoint exact after first extent");
 check(drain_compaction(compact)&&ordered(compact)==compact_expected,"old file reclaimed after final live reference");
 check(compact.scratch_bytes()==compact.live_disk_bytes()&&compact.scratch_bytes()<before_compact,"physical file high water reclaimed");
 std::cout<<"COMPACT_BYTES_BEFORE "<<before_compact<<" AFTER "<<compact.scratch_bytes()<<" LIVE "<<compact.live_disk_bytes()<<'\n';
 for(int cycle=0;cycle<4;++cycle){
  for(int i=0;i<12;++i){park_at(compact,64,100);compact.spill_one();compact.spill_one();std::vector<Dropped_Item> v;check(compact.wake(v,1,[](const K& k){return k==K{2,0,0};},[](auto&& visit){visit(K{2,0,0});})&&v.size()==100,"subsequent churn");}
  check(drain_compaction(compact)&&ordered(compact)==compact_expected,"repeated slot rotation preserves records");
 }
 // Destination open failure cannot remove or retarget a live source extent.
 rotation_opens=0;rotation_reject=false;rotation_gate=false;
 Scratch_Store retry(rotation_factory,1);check(churn(retry,12),"failure scene");const auto retry_expected=ordered(retry);
 rotation_reject=true;check(enqueue_compaction(retry)&&finish(retry,Status::Failed)&&retry.disk_size()==600&&ordered(retry)==retry_expected,"failed destination open retains source");
 rotation_reject=false;check(drain_compaction(retry)&&ordered(retry)==retry_expected,"retry completes rotation");
 // Old source corruption must never become a newly published extent.
 Scratch_Store corrupt_rotation(capture_scratch,1);check(churn(corrupt_rotation,12),"corrupt rotation scene");
 auto* original_file=test_scratch;std::fseek(original_file,0,SEEK_SET);int original_char=std::fgetc(original_file);
 std::fseek(original_file,0,SEEK_SET);std::fputc('!',original_file);std::fflush(original_file);
 check(enqueue_compaction(corrupt_rotation)&&finish(corrupt_rotation,Status::Failed)&&corrupt_rotation.disk_size()==600&&corrupt_rotation.compacting(),"source checksum failure retains live extent");
 std::fseek(original_file,0,SEEK_SET);std::fputc(original_char,original_file);std::fflush(original_file);
 check(drain_compaction(corrupt_rotation)&&ordered(corrupt_rotation)==compact_expected,"repaired source can be relocated");
 // New spills can coexist with old references during rotation.
 Scratch_Store mixed(std::tmpfile,1);check(churn(mixed,12),"mixed rotation scene");
 check(enqueue_compaction(mixed)&&finish(mixed,Status::Published)&&mixed.compacting(),"first relocation in mixed scene");
 park_at(mixed,96,40);check(mixed.spill_one()&&mixed.spill_one()&&mixed.disk_size()==640,"new spill into active file during rotation");
 const auto mixed_expected=ordered(mixed);check(drain_compaction(mixed)&&ordered(mixed)==mixed_expected,"mixed rotation includes newer writes");
 // Gate destination open during relocation; normal tick paths do not wait.
 rotation_opens=0;gate_entered=false;gate_release=false;gate_timeout=false;
 Scratch_Store blocked(rotation_factory,1);check(churn(blocked,12),"blocked relocation scene");const auto blocked_expected=ordered(blocked);
 rotation_gate=true;check(enqueue_compaction(blocked)&&until([]{return gate_entered.load();}),"relocation runs on worker");
 returned.clear();check(!blocked.wake_async(returned,1,all_loaded,enum_one)&&returned.empty()&&blocked.disk_size()==600&&!gate_timeout,"tick returns while compaction blocked");
 check(!blocked.prepare_edit_async(all_loaded)&&!gate_timeout,"edit returns while compaction blocked");
 // A maintenance wake invalidates the pending relocation before its try-lock fails.
 check(!blocked.wake(returned,1,all_loaded,enum_one)&&blocked.disk_size()==600,"cancel relocation on synchronous wake attempt");
 gate_release=true;rotation_gate=false;check(finish(blocked,Status::Discarded)&&ordered(blocked)==blocked_expected,"stale relocation does not change owner");
 check(until([&]{blocked.service_spill();return !blocked.compacting();})&&ordered(blocked)==blocked_expected&&blocked.scratch_bytes()<blocked.live_disk_bytes()*2,"cancelled relocation leaves only bounded stale bytes in new file");
 returned.clear();check(until([&]{return blocked.wake_async(returned,1,all_loaded,enum_one);})&&returned.size()==600&&blocked.size()==0,"read after rotation exact");
 check(drain_compaction(blocked)&&blocked.scratch_bytes()==0,"empty cache reclaimed asynchronously");
 blocked.clear();check(blocked.scratch_bytes()==0&&blocked.live_disk_bytes()==0&&!blocked.compacting(),"clear resets both slots");
 // Lifecycle import: bounded batches, per-chunk ordering and transactional replace.
 auto group_snapshot=[&](const std::string& data){
  std::map<K,std::vector<Dropped_Item>> groups;
  Dropped_Item_Manager flat;std::istringstream input(data);
  if(!flat.load(input))throw std::runtime_error("invalid test snapshot");
  for(const auto& d:flat.get_items())groups[*Dropped_Item_Residency::key(d.position)].push_back(d);
  return groups;
 };
 auto equal_groups=[&](const std::string& a,const std::string& b){
  const auto x=group_snapshot(a),y=group_snapshot(b);if(x.size()!=y.size())return false;
  auto j=y.begin();for(const auto& [k,v]:x){if(k!=j->first||v.size()!=j->second.size())return false;
   for(size_t i=0;i<v.size();++i)if(!Dropped_Item_Codec::equal(v[i],j->second[i]))return false;++j;}
  return true;
 };
 Dropped_Item_Manager stream;std::istringstream large_input(stored);
 check(stream.load_streaming(large_input),"streaming import 10002 records");
 check(stream.size()==10002&&stream.get_items().empty()&&stream.dormant_ram_size()==0&&stream.dormant_disk_size()==10002,"streaming import keeps all records in disk extents");
 auto streamed=snapshot(stream);check(equal_groups(stored,streamed),"streaming import preserves per-chunk order and all fields");
 std::cout<<"IMPORT_TOTAL 10002 LEGACY_ACTIVE 10002 STREAM_ACTIVE "<<stream.get_items().size()<<" STREAM_RAM "<<stream.dormant_ram_size()<<" STREAM_DISK "<<stream.dormant_disk_size()<<'\n';
 std::istringstream again(streamed);check(stream.load_streaming(again)&&snapshot(stream)==streamed,"canonical streamed snapshot stable");
 resident_keys={{0,0,0},{-1,0,0},{1,0,0}};
 check(until([&]{return stream.refresh_residency_async(resident_keys.size(),has,enumerate);})&&stream.get_items().size()==102&&stream.dormant_disk_size()==9900,"streamed records wake only loaded chunks");
 check(equal_groups(stored,snapshot(stream)),"wake after import conserves records");
 Dropped_Item_Manager interleaved;
 for(int i=0;i<600;++i){auto d=named;d.count=1;d.damage=i;interleaved.spawn(d,{32,1,0},{});if(i%100==0)interleaved.spawn(d,{-33,1,0},{});}
 interleaved.spawn_experience({32,1,0},11);
 const auto mixed_input=snapshot(interleaved);std::istringstream mix_stream(mixed_input);
 check(stream.load_streaming(mix_stream)&&stream.dormant_disk_size()==interleaved.size()&&equal_groups(mixed_input,snapshot(stream)),"mixed keys and XP across batches");
 const auto prior=snapshot(stream);
 for(auto bad:{std::string("OC_DROPS 2 0\n"),mixed_input.substr(0,mixed_input.size()-15),mixed_input+"junk",std::string("OC_DROPS 1 18446744073709551615\n")}){
  std::istringstream input(bad);check(!stream.load_streaming(input)&&snapshot(stream)==prior,"invalid import retains old disk owner");}
 std::istringstream no_file(mixed_input);check(!stream.load_streaming(no_file,no_scratch)&&snapshot(stream)==prior,"scratch open failure retains old disk owner");
#ifdef __linux__
 std::istringstream full_file(mixed_input);check(!stream.load_streaming(full_file,full_scratch)&&snapshot(stream)==prior,"scratch write failure retains old disk owner");
#endif
 Dropped_Item_Manager small;small.spawn(named,{32,1,0},{});small.spawn(named,{-1,1,0},{});small.spawn(named,{32,2,0},{});
 auto small_text=snapshot(small);std::istringstream small_input(small_text);check(stream.load_streaming(small_input),"small streaming import");auto expected_small=snapshot(stream);
 for(int n=0;n<120;++n){std::istringstream input(small_text);fail=n;bool ok=stream.load_streaming(input);fail=-1;
  check(snapshot(stream)==expected_small&&stream.size()==3&&stream.dormant_disk_size()==3,"import allocation failure preserves prior state or publishes complete state");(void)ok;}
 // Use different source and destination so a false-success/no-op cannot pass.
 Dropped_Item_Manager replacement;replacement.spawn({B::Stone,5},{64,1,0},{});auto replacement_text=snapshot(replacement);
 for(int n=0;n<80;++n){std::istringstream original_input(small_text);check(stream.load_streaming(original_input),"restore old owner before failure injection");
  std::istringstream input(replacement_text);fail=n;bool ok=stream.load_streaming(input);fail=-1;
  check(snapshot(stream)==(ok?replacement_text:expected_small)&&stream.size()==(ok?1u:3u),"different import publishes complete new state or retains old state");}
 std::istringstream restore_small(small_text);check(stream.load_streaming(restore_small),"restore small owner");
 auto too_long=small_text;auto start=too_long.find('"');too_long.insert(start+1,4097,'x');std::istringstream oversized(too_long);
 check(!stream.load_streaming(oversized)&&snapshot(stream)==expected_small,"oversized quoted name rejected");
 auto expired=drop(named,{32,1,0});expired.age=Config::dropped_item_lifetime;
 auto void_item=drop(named,{32,float(Config::world_min_y)-9.f,0});
 std::ostringstream obsolete;obsolete<<"OC_DROPS 1 2\n";Dropped_Item_Codec::write(obsolete,expired);Dropped_Item_Codec::write(obsolete,void_item);
 std::istringstream obsolete_input(obsolete.str());check(stream.load_streaming(obsolete_input)&&stream.size()==0,"already expired or void records not parked forever");
 std::istringstream empty_import("OC_DROPS 1 0\n");check(stream.load_streaming(empty_import,no_scratch)&&stream.size()==0,"empty import does not require scratch");
 // Dense RAM bucket and fair rotation, compared with the old unlimited route.
 Scratch_Store dense_wake,legacy;
 park_at(dense_wake,32,10000);park_at(dense_wake,64,1);
 park_at(legacy,32,10000);park_at(legacy,64,1);
 std::vector<Dropped_Item> old_active,new_active;
 check(legacy.wake(old_active,2,all_loaded,enum_two)&&old_active.size()==10001,"legacy all-at-once wake");
 size_t calls=0,peak=0;bool done=false;
 while(!done&&calls<100){const auto before=new_active.size();done=dense_wake.wake_async(new_active,2,all_loaded,enum_two);++calls;
  const auto moved=new_active.size()-before;peak=std::max(peak,moved);
  check(moved<=256&&new_active.size()+dense_wake.size()==10001,"bounded wake conserves ownership");
  if(calls==2)check(new_active[256].position.x==64,"small bucket is not starved by dense_wake bucket");
 }
 check(done&&new_active.size()==10001&&dense_wake.size()==0&&calls==40&&peak==256,"dense_wake wake eventually complete");
 size_t age_index=0;for(const auto& item:new_active)if(item.position.x==32)check(item.age==float(age_index++),"dense_wake key order preserved");
 std::cout<<"WAKE_LEGACY_PEAK "<<old_active.size()<<" WAKE_ASYNC_PEAK "<<peak<<" WAKE_CALLS "<<calls<<'\n';
 // Many tiny buckets must share the same global budget, not one tick each.
 Scratch_Store tiny;std::vector<Dropped_Item> tiny_active;
 for(int i=0;i<600;++i)park_at(tiny,float(32*i),1);
 auto enum_tiny=[](auto&& visit){for(int i=599;i>=0;--i)visit(K{i,0,0});};
 check(!tiny.wake_async(tiny_active,600,all_loaded,enum_tiny)&&tiny_active.size()==256&&tiny.size()==344,"global budget across tiny buckets");
 check(!tiny.wake_async(tiny_active,600,all_loaded,enum_tiny)&&tiny_active.size()==512&&tiny.size()==88,"second tiny-bucket batch");
 check(tiny.wake_async(tiny_active,600,all_loaded,enum_tiny)&&tiny_active.size()==600&&tiny.size()==0,"all tiny buckets wake in three calls");
 for(int i=0;i<600;++i)check(tiny_active[i].position.x==float(32*i),"circular selection stable across many keys");
 Scratch_Store wake_fault;park_at(wake_fault,32,600);std::vector<Dropped_Item> target;
 fail=0;bool woke=wake_fault.wake_async(target,1,all_loaded,enum_one);fail=-1;
 check(!woke&&target.empty()&&wake_fault.size()==600,"active reserve failure retains all records");
 check(!wake_fault.wake_async(target,1,all_loaded,enum_one)&&target.size()==256&&wake_fault.size()==344,"active reserve retries");
 wake_fault.park(target,[](const K&){return false;},[](const auto&){return true;});
 check(target.empty()&&wake_fault.size()==600,"unload mid-wake preserves records");
 check(until([&]{return wake_fault.wake_async(target,1,all_loaded,enum_one);})&&target.size()==600&&wake_fault.size()==0,"reload after partial wake");
 std::vector<int> ages;for(const auto& item:target)ages.push_back(int(item.age));std::sort(ages.begin(),ages.end());
 for(int i=0;i<600;++i)check(ages[i]==i,"partial unload retains each original record exactly once");
 std::cout<<"ASYNC_READ_GATE 1 BATCH_LIMIT 256 PREFETCH 1\n";

#endif
#endif
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
