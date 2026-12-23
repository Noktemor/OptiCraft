#pragma once
#include <algorithm>
#include <cstdint>

namespace Chunk_Residency {
// Explicit reasons for CPU retention, not a single lifecycle state. A dirty
// chunk outside the demand window can retire only after durable ownership of
// the pending snapshot transfers to the writer. Visual copies never own edits.
enum class Retention : uint8_t {
    Retire, Window, VerticalGrace, GuardGrace, Authored, CheckStorage,
    ModernSaved, LegacySaved, StorageUnknown, Arrival, PairEdit,
    SaveBackpressure, AllocationFailure, Removed, Absent, Count
};
constexpr Retention retention_policy(bool within,int64_t dy,int desiredVertical,
    bool gpuCandidate,bool modified,int64_t distance,int cpuRadius,bool grace) noexcept {
    if(!within)return Retention::Retire;
    if(dy>desiredVertical)return Retention::VerticalGrace;
    if(!gpuCandidate)return Retention::Window;
    if(modified)return Retention::Authored;
    // Existing CPU authority may survive one outer guard ring at low memory
    // pressure. Never expand the configured total render window or allocate
    // new CPU chunks for this reason; only retain already allocated chunks.
    if(grace&&int64_t(distance)<=int64_t(cpuRadius)+2)return Retention::GuardGrace;
    return Retention::CheckStorage;
}
constexpr Retention storage_retention(bool regionKnown,bool modernSaved,
    bool legacyKnown,bool legacySaved) noexcept {
    if(!regionKnown)return Retention::StorageUnknown;
    if(modernSaved)return Retention::ModernSaved;
    if(!legacyKnown)return Retention::StorageUnknown;
    if(legacySaved)return Retention::LegacySaved;
    return Retention::Retire;
}
}
