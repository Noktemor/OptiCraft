#pragma once

#include "world/generation/Gpu_Village_Change_Plan.h"
#include "world/generation/Gpu_Village_Change_Propagation.h"
#include <cstdint>
#include <array>
#include <optional>
#include <utility>

// Stage 192-194. Owner-thread-only publication preflight for a GPU-built
// village. This is deliberately NOT a chunk writer: the actual owner must
// perform a single atomic authority/persistence transition, or return false.
// No light, neighbour, or save gate is implicitly satisfied by GPU parity.
namespace Gpu_Village_Publication_Transaction {
using Gpu_Village_Parity_Reference::ChunkKey;
using Gpu_Village_Change_Propagation::Footprint;
using Gpu_Village_Change_Propagation::PublicationEvidence;
using Gpu_Village_Change_Propagation::PublishBlocker;

struct Identity {
    ChunkKey chunk{};
    uint64_t claim=0;                 // live Chunk_Manager exclusive claim
    uint64_t sourceTicket=0;          // unmodified, leased GPU source
    uint64_t worldEpoch=0;            // seed/dimension/generation identity
    uint64_t overlayEpoch=0;          // fence-certified GPU overlay batch
    uint64_t targetTicket=0;          // exact private GPU buffer, never the source
    bool operator==(const Identity&) const = default;
    constexpr bool sourceValid() const noexcept {
        return claim!=0 && sourceTicket!=0 && worldEpoch!=0 && overlayEpoch!=0;
    }
    constexpr bool valid() const noexcept {
        return sourceValid() && targetTicket!=0 && targetTicket!=sourceTicket;
    }
};

enum class State : uint8_t {Idle, AwaitingDependencies, Ready, Committed, Aborted};
enum class Dependency : uint8_t {Lighting, NeighbourMeshes, Persistence};

// An external subsystem must explicitly certify work performed for the
// private TARGET, not the old resident SOURCE. Fence/revision values are
// nonzero identifiers supplied only after that subsystem's completion.
// A receipt is not proof of atomic disk publication: persistence must still
// be staged and committed by the authoritative owner in commitAtomic.
struct DependencyReceipt {
    Dependency gate=Dependency::Lighting;
    Identity identity{};
    uint64_t completedFenceOrJob=0;
    uint64_t outputRevision=0;
    // Exact immutable input snapshot revision; use the verified target ticket,
    // NOT the original pre-village source or a frame-global serial.
    uint64_t targetInputRevision=0;
    bool succeeded=false;
};

class Transaction {
public:
    // The caller must have independently checked the CPU reference against
    // the source, and read the GPU parity certificate AFTER its exact fence.
    // The candidate target must still be private (not visible to the stream).
    bool stage(Identity identity, const Footprint& footprint, bool gpuCertificateValid,
               bool cpuReferenceMatches, bool ownerResident,
               int32_t minChunkY, int32_t maxChunkY) noexcept {
        reset();
        if (!identity.valid() || !gpuCertificateValid || !cpuReferenceMatches ||
            !ownerResident || !footprint.changed()) return false;
        const auto plan=Gpu_Village_Change_Plan::make(identity.chunk,footprint,minChunkY,maxChunkY);
        if (!plan) return false;
        identity_=identity; footprint_=footprint; plan_=*plan;
        state_=State::AwaitingDependencies;
        return true;
    }

    // Any provenance mismatch invalidates all previously acknowledged gates.
    // The owner must call this again immediately before the final transition.
    bool current(const Identity& observed, bool ownerResident) noexcept {
        if (state_!=State::AwaitingDependencies && state_!=State::Ready) return false;
        if (!ownerResident || observed!=identity_) {abort();return false;}
        return true;
    }

    // Each receipt belongs to the *same* captured source/claim/overlay epoch.
    // A receipt from another asynchronous job cannot unlock publication.
    // No bool-only acknowledgements: a caller must identify the exact
    // completed output and its matching target ticket.  This is an owner-
    // thread contract, not a replacement for checking real Vulkan fences.
    bool acknowledge(const DependencyReceipt& receipt,const Identity& observed,
                     bool ownerResident) noexcept {
        if (!current(observed,ownerResident)) return false;
        if(receipt.identity!=identity_ || !receipt.succeeded ||
           !receipt.completedFenceOrJob || !receipt.outputRevision ||
           receipt.targetInputRevision!=identity_.targetTicket){abort();return false;}
        switch(receipt.gate){
            case Dependency::Lighting:
                if(lighting_ || neighbours_ || persistence_){abort();return false;}
                lighting_=true;break;
            case Dependency::NeighbourMeshes:
                if(!lighting_ || neighbours_ || persistence_){abort();return false;}
                neighbours_=true;break;
            case Dependency::Persistence:
                if(!lighting_ || !neighbours_ || persistence_){abort();return false;}
                persistence_=true;break;
            default: abort();return false;
        }
        if (lighting_ && neighbours_ && persistence_) state_=State::Ready;
        return true;
    }
    PublishBlocker blocker() const noexcept {
        return PublicationEvidence{
            state_==State::AwaitingDependencies || state_==State::Ready,
            state_==State::AwaitingDependencies || state_==State::Ready,
            lighting_,neighbours_,persistence_}.evaluate();
    }
    // commitAtomic must perform all external effects atomically. It MUST NOT
    // partially mutate CPU/GPU ownership or disk and then return false.
    // Failed callbacks invalidate this receipt; no implicit retry/replay.
    template<class CommitAtomic>
    bool commit(const Identity& observed, bool ownerResident, CommitAtomic&& commitAtomic) {
        if (!current(observed,ownerResident) || state_!=State::Ready) return false;
        bool success=false;
        try {success=bool(std::forward<CommitAtomic>(commitAtomic)(*plan_));}
        catch (...) {abort();return false;}
        state_=success?State::Committed:State::Aborted;
        return success;
    }
    void abort() noexcept {
        if (state_!=State::Committed) state_=State::Aborted;
        lighting_=neighbours_=persistence_=false;
    }
    void reset() noexcept {
        identity_={};footprint_={};plan_.reset();
        lighting_=neighbours_=persistence_=false;state_=State::Idle;
    }
    State state() const noexcept{return state_;}
    const std::optional<Gpu_Village_Change_Plan::Plan>& plan() const noexcept{return plan_;}
    Identity identity() const noexcept{return identity_;}
private:
    Identity identity_{};
    Footprint footprint_{};
    std::optional<Gpu_Village_Change_Plan::Plan> plan_;
    State state_=State::Idle;
    bool lighting_=false,neighbours_=false,persistence_=false;
};
} // namespace Gpu_Village_Publication_Transaction
