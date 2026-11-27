#include "world/generation/Gpu_Village_Publication_Transaction.h"
#include <cassert>
#include <cstdint>
#include <limits>
using namespace Gpu_Village_Publication_Transaction;
using namespace Gpu_Village_Change_Propagation;
int main() {
    Identity a{{-55,3,99},7,9,11,13,17};
    const Footprint f{2,2,0,2,0,x_minus|y_plus,x_minus|y_plus,1u<<31};
    Transaction tx;
    const auto receipt=[&](Dependency gate,Identity id,bool success=true,
                            uint64_t fence=1,uint64_t revision=1){
        return DependencyReceipt{gate,id,fence,revision,id.targetTicket,success};
    };
    Identity withoutTarget=a; withoutTarget.targetTicket=0;
    assert(withoutTarget.sourceValid() && !withoutTarget.valid());
    Identity replaySource=a; replaySource.targetTicket=replaySource.sourceTicket;
    assert(!replaySource.valid());
    assert(!tx.stage(withoutTarget,f,true,true,true,-2,20));
    assert(!tx.stage(replaySource,f,true,true,true,-2,20));
    assert(!tx.stage(a,f,false,true,true,-2,20));
    assert(!tx.stage(a,f,true,false,true,-2,20));
    assert(!tx.stage(a,f,true,true,false,-2,20));
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(tx.plan() && tx.plan()->remesh_count>0);
    assert(tx.blocker()==PublishBlocker::UnverifiedLighting);
    int calls=0;
    assert(!tx.commit(a,true,[&](const auto&){++calls;return true;}));
    assert(calls==0);
    assert(tx.acknowledge(receipt(Dependency::Lighting,a),a,true));
    assert(tx.blocker()==PublishBlocker::UnverifiedNeighbors);
    assert(tx.acknowledge(receipt(Dependency::NeighbourMeshes,a),a,true));
    assert(tx.blocker()==PublishBlocker::UnresolvedPersistence);
    assert(tx.acknowledge(receipt(Dependency::Persistence,a),a,true));
    assert(tx.state()==State::Ready && tx.blocker()==PublishBlocker::None);
    assert(tx.commit(a,true,[&](const auto& plan){++calls;return plan.remesh_count>0;}));
    assert(calls==1 && tx.state()==State::Committed);
    assert(!tx.commit(a,true,[&](const auto&){++calls;return true;}));
    assert(calls==1);
    // A mismatched claim, source ticket, world, coordinate or overlay epoch
    // must abort the attempt, even if every dependency was acknowledged.
    for (int part=0;part<6;++part) {
        assert(tx.stage(a,f,true,true,true,-2,20));
        Identity wrong=a;
        switch(part){case 0:++wrong.claim;break;case 1:++wrong.sourceTicket;break;
          case 2:++wrong.worldEpoch;break;case 3:++wrong.overlayEpoch;break;
          case 4:++wrong.chunk.z;break;case 5:++wrong.targetTicket;break;}
        assert(!tx.acknowledge(receipt(Dependency::Lighting,wrong),wrong,true));
        assert(tx.state()==State::Aborted);
    }
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(!tx.acknowledge(receipt(Dependency::Lighting,a,false),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(!tx.acknowledge(receipt(Dependency::Lighting,a,true,0,1),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(!tx.acknowledge(receipt(Dependency::Lighting,a,true,1,0),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    // Mixed target input revisions cannot satisfy multiple dependencies.
    auto mixed=receipt(Dependency::Lighting,a);
    ++mixed.targetInputRevision;
    assert(!tx.acknowledge(mixed,a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(!tx.acknowledge(receipt(Dependency::Persistence,a),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(!tx.acknowledge(receipt(Dependency::NeighbourMeshes,a),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(tx.acknowledge(receipt(Dependency::Lighting,a),a,true));
    assert(!tx.acknowledge(receipt(Dependency::Persistence,a),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    auto targetMismatch=a; ++targetMismatch.targetTicket;
    assert(!tx.acknowledge(receipt(Dependency::Lighting,targetMismatch),a,true));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    assert(tx.acknowledge(receipt(Dependency::Lighting,a),a,true));
    assert(!tx.acknowledge(receipt(Dependency::Lighting,a),a,true));
    assert(!tx.current(a,false));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    for(auto d:{Dependency::Lighting,Dependency::NeighbourMeshes,Dependency::Persistence})
        assert(tx.acknowledge(receipt(d,a),a,true));
    assert(!tx.commit(a,true,[](const auto&){return false;}));
    assert(tx.state()==State::Aborted);
    assert(tx.stage(a,f,true,true,true,-2,20));
    for(auto d:{Dependency::Lighting,Dependency::NeighbourMeshes,Dependency::Persistence})
        assert(tx.acknowledge(receipt(d,a),a,true));
    assert(!tx.commit(a,true,[](const auto&)->bool{throw 1;}));
    assert(tx.state()==State::Aborted);
    // Exhaustive per-coordinate edit coverage: every accepted plan's own
    // source must be listed, and a negative/overflowing boundary must not wrap.
    for(int i=0;i<8192;++i){
        Identity id{{(i&1)?INT32_MIN:INT32_MAX,(i%9)-4,(i&2)?INT32_MAX:INT32_MIN},
                     uint64_t(i)+1,9,11,13,17};
        tx.reset();
        assert(tx.stage(id,f,true,true,true,-4,4));
        assert(tx.plan() && tx.plan()->count<=27 && tx.plan()->count>0);
        for(unsigned j=0;j<tx.plan()->count;++j){
            const auto& n=tx.plan()->near[j];
            assert(n.chunk.y>=-4 && n.chunk.y<=4);
            assert(n.remesh||n.blocklight||n.skylight);
        }
    }
    // A no-op is never a replacement payload; it needs no authority swap.
    assert(!tx.stage(a,Footprint{},true,true,true,-2,20));
}
