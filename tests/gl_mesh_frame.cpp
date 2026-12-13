#include "world/generation/Dimensions_FP32.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "core/game/Game_World_Frame_Exchange.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#include <type_traits>

// Only world generation is stubbed: the chunk constructor, mesh publication,
// connectivity, dirty flags and frame exchange are production implementations.
static const Dimension_Info dimension{};
World_Generator::World_Generator(const std::string& folder,uint32_t seed,Dimension_Id)
    : m_generation_folder(folder),m_dimension(&dimension),m_seed(seed),m_water_level(63) {}
World_Generator::~World_Generator()=default;
Cave_Network::~Cave_Network()=default;
River_Network::~River_Network()=default;
Structure_Placement::~Structure_Placement()=default;
static thread_local bool fail_next=false;
void* operator new(std::size_t n) {
    if(fail_next){fail_next=false;throw std::bad_alloc();}
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
using Exchange=Game_World_Frame_Exchange<Renderable_Chunk,int>;
static_assert(std::is_same_v<decltype(Renderable_Chunk::meshes),std::shared_ptr<const Chunk_Meshes>>);
static_assert(!std::is_assignable_v<decltype((std::declval<const Chunk_Meshes&>().urgent_update)),bool>);
static int pass=0,total=0;
void check(bool ok,const char* text){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<text<<'\n';}
Chunk_Meshes mesh(uint32_t n){Chunk_Meshes m;m.geometry_version=n;m.gpu_kinds=1;m.gpu_upload_pending=true;m.urgent_update=true;m.gpu_words.assign(64,n);m.sections[0].has_geometry=true;return m;}
void publish(Exchange& x,const Chunk& c,uint64_t tick){
    auto list=std::make_shared<std::vector<Renderable_Chunk>>();
    list->push_back({{0,0,0},c.get_mesh_handle(),c.get_mesh_version()});
    x.publish(tick,0,std::move(list),{});
}
int main(){
    World_Generator generator;
    auto c=std::make_unique<Chunk>(0,0,0,generator);
    check(c->is_empty()&&!c->get_mesh_handle(),"unmeshed chunk has no per-chunk mesh allocation");
    auto m=mesh(1); const auto* words=m.gpu_words.data();
    check(c->apply_mesh(std::move(m)),"first mesh admitted");
    auto first=c->get_mesh_handle();auto first_version=c->get_mesh_version();
    check(first&&first->gpu_words.data()==words,"payload moved without deep copy");
    Exchange x;publish(x,*c,1);auto frame=x.acquire();
    check(frame->residents->front().meshes==first,"frame shares exact mesh allocation");
    check(!c->is_mesh_dirty()&&first->urgent_update,"successful admission clears dirty flag and preserves urgency");
    auto failed=mesh(2);fail_next=true;
    check(!c->apply_mesh(std::move(failed)),"allocation failure rejected");
    check(c->get_mesh_version()==first_version&&c->get_mesh_handle()==first,"allocation failure retains previous version");
    check(c->is_mesh_dirty()&&c->is_geometry_dirty(),"allocation failure schedules full retry");
    check(c->apply_mesh(mesh(2)),"retry succeeds");publish(x,*c,2);
    check(c->get_mesh_version()!=first_version&&x.acquire()->residents->front().meshes->geometry_version==2,"replacement has new version");
    check(frame->residents->front().meshes->gpu_words.front()==1&&first->urgent_update,"retained frame unchanged by remesh");
    c.reset();x.invalidate();
    check(!x.acquire()&&frame->residents->front().meshes->gpu_words.back()==1,"old frame survives unload and invalidation");
    std::weak_ptr<const Chunk_Meshes> weak=first;first.reset();frame.reset();
    check(weak.expired(),"retired mesh released after last reader");
    c=std::make_unique<Chunk>(0,0,0,generator);c->apply_mesh(mesh(1));publish(x,*c,1);
    std::atomic<bool> start=false,done=false,bad=false;std::atomic<unsigned> ready=0,observed=0;
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{++ready;while(!start.load())std::this_thread::yield();do{auto snap=x.acquire();if(!snap)continue;const auto& entry=snap->residents->front();const auto& data=*entry.meshes;const auto expected=snap->simulation_tick;if(data.geometry_version!=expected||data.gpu_words.size()!=64||!data.urgent_update||!data.gpu_upload_pending)bad=true;for(auto w:data.gpu_words)if(w!=expected)bad=true;++observed;}while(!done.load());});
    while(ready.load()!=4)std::this_thread::yield();start=true;
    for(uint32_t i=2;i<=20000;++i){if(i%1000==0){x.invalidate();c=std::make_unique<Chunk>(0,0,0,generator);}if(!c->apply_mesh(mesh(i)))bad=true;publish(x,*c,i);}
    done=true;for(auto& t:readers)t.join();
    check(!bad&&observed>=4,"four readers, 20000 publications, repeated destruction/recreation");
    check(x.acquire()->residents->front().meshes->geometry_version==20000,"latest version retained");
    std::cout<<"observations "<<observed<<"\nRESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
