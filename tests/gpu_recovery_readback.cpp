// The admission slice is extracted verbatim from OwnedChunkPersistence::pump.
// GPU/claim operations are modeled; this is not a hardware readback test.
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <iostream>
#include <vector>
using std::size_t;
struct ChunkKey{int dimension=0,x=0;};
struct Manager { bool current=true; };
struct Stream {
 enum class OwnershipState{Queued,Resident,Promoting,Retiring};
 struct Owner {Stream* owner;ChunkKey key;};
 using PromotionToken=int;
 OwnershipState state=OwnershipState::Resident;
 bool canDiscard=true,canRead=true,canBegin=true;
 unsigned discards=0,readbacks=0,begins=0,cancels=0;
 std::optional<OwnershipState> ownershipState(Owner o){if(o.owner!=this)return {};return state;}
 std::optional<int> beginOwnedPromotion(Owner, uint64_t){++begins;if(!canBegin)return {};state=OwnershipState::Promoting;return 1;}
 bool recordOwnedReadback(int,int,int){++readbacks;return canRead;}
 bool cancelOwnedPromotion(int){++cancels;state=OwnershipState::Resident;return true;}
};
struct ClaimedGpuChunk{Stream::Owner token;bool durable;uint64_t claim()const{return 1;}auto owner()const{return token;}bool recoverySnapshotDurable()const{return durable;}};
bool claimedChunkCurrent(Manager& m,const ClaimedGpuChunk&){return m.current;}
bool discardClaimedGpuChunk(Manager& m,Stream& s,const ClaimedGpuChunk& c){if(!m.current||c.owner().owner!=&s||!s.canDiscard||s.state!=Stream::OwnershipState::Resident)return false;++s.discards;s.state=Stream::OwnershipState::Retiring;return true;}
struct Harness {
 Manager manager_;Stream stream_;size_t cursor_=0;
 enum class Phase{Reading,CancelOnly};
 struct Attempt{ClaimedGpuChunk chunk;int token;Phase phase=Phase::Reading;};
 std::array<std::optional<Attempt>,2> attempts_{};
 struct Result{bool recorded=false,blocked=false;unsigned retiredDurable=0;};
 Result pump(std::span<const ClaimedGpuChunk> candidates){Result out;int slot=0,cmd=0;if(candidates.empty())return out;
#include "readback_admission.inc"
 }
};
int main(){int n=0,bad=0;auto check=[&](bool ok,const char* msg){++n;bad+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';};
 for(bool durable:{false,true}){Harness h;ClaimedGpuChunk c{{&h.stream_,{}},durable};auto r=h.pump({&c,1});check(durable?!r.recorded&&h.stream_.readbacks==0:r.recorded&&h.stream_.readbacks==1,durable?"durable owner needs zero readbacks":"unproven owner uses readback");check(durable?h.stream_.discards==1&&!h.attempts_[0]:h.stream_.discards==0&&bool(h.attempts_[0]),"correct retirement or readback ownership");check(durable?h.stream_.begins==0:h.stream_.begins==1,"no promotion token for durable retirement");}
 for(auto state:{Stream::OwnershipState::Queued,Stream::OwnershipState::Promoting,Stream::OwnershipState::Retiring}){Harness h;h.stream_.state=state;ClaimedGpuChunk c{{&h.stream_,{}},true};h.pump({&c,1});check(h.stream_.discards==0&&h.stream_.readbacks==0,"non-resident state excluded");}
 {Harness h;h.manager_.current=false;ClaimedGpuChunk c{{&h.stream_,{}},true};h.pump({&c,1});check(h.stream_.discards==0&&h.stream_.readbacks==0,"stale claim excluded");}
 {Harness h;Stream foreign;ClaimedGpuChunk c{{&foreign,{}},true};h.pump({&c,1});check(h.stream_.discards==0&&h.stream_.readbacks==0,"foreign stream excluded");}
 {Harness h;ClaimedGpuChunk c{{&h.stream_,{-1,0}},true};h.pump({&c,1});check(h.stream_.discards==0&&h.stream_.readbacks==0,"invalid dimension excluded");}
 {Harness h;h.stream_.canDiscard=false;ClaimedGpuChunk c{{&h.stream_,{}},true};h.pump({&c,1});check(h.stream_.discards==0&&h.stream_.readbacks==0&&!h.attempts_[0],"failed retirement retains source without readback");h.stream_.canDiscard=true;h.pump({&c,1});check(h.stream_.discards==1&&h.stream_.readbacks==0,"failed durable retirement retried");}
 {Harness h;h.stream_.canRead=false;ClaimedGpuChunk c{{&h.stream_,{}},false};h.pump({&c,1});check(h.stream_.cancels==1&&!h.attempts_[0],"unproven readback failure cancels token");}
 {Harness h;ClaimedGpuChunk c{{&h.stream_,{}},true};h.pump({&c,1});h.pump({&c,1});check(h.stream_.discards==1,"no duplicate retirement");}
 unsigned reads=0,discards=0;for(int i=0;i<1024;++i){Harness h;ClaimedGpuChunk c{{&h.stream_,{}},true};h.pump({&c,1});reads+=h.stream_.readbacks;discards+=h.stream_.discards;}
 std::cout<<"1024 durable evictions: readbacks="<<reads<<" retirements="<<discards<<'\n';check(reads==0&&discards==1024,"all durable evictions avoid readback");std::cout<<n-bad<<'/'<<n<<'\n';return bad!=0;}
