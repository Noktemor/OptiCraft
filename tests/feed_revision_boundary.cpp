#include "rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h"
#include "core/game/Game_World_Frame_Exchange.h"
#include "core/game/Frontend_Panel_State.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <stdexcept>
#include <memory>
using namespace OptiCraft::Vulkan;
namespace OptiCraft::Vulkan {size_t ChunkKeyHash::operator()(const ChunkKey& k)const noexcept{return size_t(uint32_t(k.x));}}
struct Feed {
    bool resident=true, fail=false;
    VulkanFeedLifecycleInbox* post=nullptr;
    void clear(){resident=false;}
    void chunkUnloaded(ChunkKey){if(fail)throw std::runtime_error("eviction failure");resident=false;if(post){auto* p=post;post=nullptr;p->chunkUnloaded({0,2,0,0});}}
};
int main(){int pass=0,total=0;auto check=[&](bool b,const char* n){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<n<<'\n';};
    VulkanFeedLifecycleInbox inbox;Feed feed;
    using Exchange=Game_World_Frame_Exchange<int,int>;Exchange frames;
    auto membership=std::make_shared<const std::vector<int>>(1,1);
    frames.publish(0,0,membership,{},0,inbox.revision());auto old=frames.acquire();
    inbox.chunkUnloaded({0,1,0,0});const auto accepted=drainVulkanFeedLifecycle(inbox,feed);
    if(old->vk_feed_revision==accepted)feed.resident=true;
    check(!feed.resident,"old same-world snapshot cannot resurrect evicted chunk");
    frames.publish(0,1,membership,{},0,inbox.revision());auto fresh=frames.acquire();
    check(fresh->vk_feed_revision==drainVulkanFeedLifecycle(inbox,feed),"fresh snapshot accepted even without new ticks");
    check(old->vk_feed_revision!=fresh->vk_feed_revision,"retained snapshot revision immutable");
    inbox.chunkUnloaded({0,1,0,0});auto r=inbox.revision();inbox.chunkUnloaded({0,1,0,0});check(inbox.pending()==1&&inbox.revision()>r,"duplicate invalidations still fence snapshots");
    feed.post=&inbox;r=inbox.revision();auto drained=drainVulkanFeedLifecycle(inbox,feed);
    check(drained==r&&inbox.revision()>drained,"concurrent post during drain not falsely acknowledged");
    check(drainVulkanFeedLifecycle(inbox,feed)==inbox.revision(),"next drain acknowledges concurrent post");
    inbox.chunkUnloaded({0,1,0,0});feed.fail=true;bool failed=false;try{drainVulkanFeedLifecycle(inbox,feed);}catch(...){failed=true;}
    check(failed&&inbox.pending()==1,"failed GPU callback remains pending");feed.fail=false;check(drainVulkanFeedLifecycle(inbox,feed)==inbox.revision(),"successful retry acknowledges same revision");
    const auto gen=inbox.generation();inbox.resetWorld();r=inbox.revision();check(!inbox.chunkUnloaded({0,1,0,0},gen)&&inbox.revision()==r,"old-world notification cannot fence new world");
    check(drainVulkanFeedLifecycle(inbox,feed)==r,"reset revision acknowledged");
    for(int i=0;i<5000;++i)inbox.chunkUnloaded({0,i,0,0});r=inbox.revision();feed.resident=true;
    check(drainVulkanFeedLifecycle(inbox,feed)==r&&!feed.resident,"overflow rebuild fences all old frames");
    Frontend_Panel_State panels;check(!panels.read().inventory&&!panels.read().container&&!panels.read().minimap,"initial panel state closed");
    std::atomic<bool> done=false,bad=false;std::thread producer([&]{for(int i=0;i<20000;++i){panels.publish({true,false,true});panels.publish({false,true,false});}done.store(true);});
    std::vector<std::thread> readers;for(int j=0;j<4;++j)readers.emplace_back([&]{while(!done.load()){auto s=panels.read();if(s.inventory!=s.minimap || (s.inventory&&s.container))bad=true;}});producer.join();for(auto& t:readers)t.join();
    check(!bad,"40k coherent panel publications with four readers");panels.publish({});auto s=panels.read();check(!s.inventory&&!s.container&&!s.minimap,"world teardown clears panel publication");
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
