#include "world/chunks/Gpu_Persistence_Region_Inbox.h"
#include <cassert>
#include <compare>
#include <map>
#include <iostream>
namespace glm {struct ivec3 {int x,y,z;auto operator<=>(const ivec3&) const=default;};}
using Dimension_Id=uint16_t;
struct Region_File {int id;};
struct Generator {Dimension_Id id=1;Dimension_Id get_dimension_id()const{return id;}};
struct Chunk_Manager {
    Generator generator;Generator* m_world_generator=&generator;
    bool m_promotion_tracking_safe=true,m_promotion_storage_bound=true,reserved=false;
    struct Claim {uint64_t serial;bool bound;};std::map<glm::ivec3,Claim> m_gpu_chunk_claims;
    std::shared_ptr<Region_File> m_gpu_persistence_region=std::make_shared<Region_File>(Region_File{1});
    OptiCraft::Gpu_Persistence_Region_Inbox<Region_File> m_gpu_persistence_region_inbox;
    bool gpu_chunk_claim_current(glm::ivec3 p,uint64_t claim)const{auto it=m_gpu_chunk_claims.find(p);return it!=m_gpu_chunk_claims.end()&&it->second.serial==claim;}
    bool promotion_reserved(glm::ivec3)const{return reserved;}
    size_t drain_gpu_persistence_regions(bool closing=false);
};
#include "persistence_owner_extracted.inc"
int main(){
    using S=OptiCraft::Gpu_Persistence_Region_Inbox<Region_File>::Status;
    Chunk_Manager m;glm::ivec3 p{7,-2,9};m.m_gpu_chunk_claims[p]={101,true};unsigned passed=0;
    auto check=[&](bool b){assert(b);++passed;};
    auto request=[&](uint64_t claim=101,uint16_t dim=1){return m.m_gpu_persistence_region_inbox.submit({7,-2,9,dim,claim});};
    auto a=request();check(a.status()==S::Pending);m.drain_gpu_persistence_regions();check(a.region()==m.m_gpu_persistence_region);
    auto reject=[&](auto h){m.drain_gpu_persistence_regions();check(h.status()==S::Rejected&&!h.region());};
    reject(request(100));reject(request(101,2));
    auto stale=request();m.m_gpu_chunk_claims[p]={102,true};reject(stale);m.m_gpu_chunk_claims[p]={101,false};reject(request());
    m.m_gpu_chunk_claims[p].bound=true;m.reserved=true;reject(request());m.reserved=false;
    m.m_promotion_tracking_safe=false;reject(request());m.m_promotion_tracking_safe=true;
    m.m_promotion_storage_bound=false;reject(request());m.m_promotion_storage_bound=true;
    m.m_world_generator=nullptr;reject(request());m.m_world_generator=&m.generator;
    auto old=m.m_gpu_persistence_region;m.m_gpu_persistence_region.reset();reject(request());m.m_gpu_persistence_region=old;
    auto closing=request();check(m.drain_gpu_persistence_regions(true)==0);check(closing.status()==S::Rejected);
    auto again=request();m.drain_gpu_persistence_regions();check(again.region()==old);
    std::cout<<passed<<"/"<<passed<<" owner checks\n";
}
