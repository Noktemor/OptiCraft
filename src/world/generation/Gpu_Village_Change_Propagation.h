#pragma once
#include <cstdint>

// Stage187-189: compact, readback-only change footprint for a private village
// GPU preview. No authority transfer is implied by a valid footprint.
// Channel order x-, x+, y-, y+, z-, z+. Bit x- is 1, z+ is 32.
namespace Gpu_Village_Change_Propagation {
inline constexpr uint32_t x_minus=1u, x_plus=2u, y_minus=4u,
                          y_plus=8u, z_minus=16u, z_plus=32u, all_faces=63u;
struct Footprint {
    uint32_t changed_words=0,block_words=0,metadata_words=0;
    uint32_t changed_ids=0,changed_meta_bytes=0;
    uint32_t boundary_faces=0,light_halo_faces=0,changed_y_layers=0;
    constexpr bool coherent()const noexcept {
        if(changed_words>24576u || block_words>16384u || metadata_words>8192u ||
           changed_words!=block_words+metadata_words ||
           changed_ids>32768u || changed_meta_bytes>32768u ||
           (boundary_faces|light_halo_faces)&~all_faces)return false;
        if((boundary_faces&~light_halo_faces)!=0)return false;
        if((block_words==0)!=(changed_ids==0) ||
           (metadata_words==0)!=(changed_meta_bytes==0))return false;
        if(changed_ids<block_words || changed_ids>2u*block_words ||
           changed_meta_bytes<metadata_words || changed_meta_bytes>4u*metadata_words)return false;
        const bool edits=(changed_ids|changed_meta_bytes)!=0;
        if(!edits && (boundary_faces||light_halo_faces||changed_y_layers))return false;
        return edits==(changed_y_layers!=0);
    }
    constexpr bool changed()const noexcept{return changed_words!=0;}
    constexpr bool needs_skylight_recompute()const noexcept{
        // Types/metadata may affect opacity. No material table in this ABI:
        // conservatively invalidate skylight on *any* voxel/metadata edit.
        return changed_ids!=0 || changed_meta_bytes!=0;
    }
    // offsets in [-1,1]. A diagonal is conservatively selected when edits
    // touch each relevant face, even if those edits were different voxels.
    // This may over-invalidate but must not miss an actual boundary crossing.
    constexpr bool affects_geometry_neighbor(int dx,int dy,int dz)const noexcept{
        if(!coherent()||!changed()||dx<-1||dx>1||dy<-1||dy>1||dz<-1||dz>1)return false;
        const auto m=boundary_faces;
        return (!dx || bool(m&(dx<0?x_minus:x_plus))) &&
               (!dy || bool(m&(dy<0?y_minus:y_plus))) &&
               (!dz || bool(m&(dz<0?z_minus:z_plus)));
    }
    constexpr bool affects_blocklight_neighbor(int dx,int dy,int dz)const noexcept{
        if(!coherent()||!changed()||dx<-1||dx>1||dy<-1||dy>1||dz<-1||dz>1)return false;
        const auto m=light_halo_faces;
        return (!dx || bool(m&(dx<0?x_minus:x_plus))) &&
               (!dy || bool(m&(dy<0?y_minus:y_plus))) &&
               (!dz || bool(m&(dz<0?z_minus:z_plus)));
    }
    // Skylight can be affected below the changed chunk by the vertical
    // column, not only at the adjacent y- face. A caller must also consider
    // nearby horizontal columns when flood-lit sky can cross a boundary.
    constexpr bool affects_sky_neighbor(int dx,int dy,int dz)const noexcept{
        if(!coherent()||!needs_skylight_recompute()||dx<-1||dx>1||dz<-1||dz>1||dy>1)return false;
        const auto m=light_halo_faces;
        return (!dx || bool(m&(dx<0?x_minus:x_plus))) &&
               (!dz || bool(m&(dz<0?z_minus:z_plus))) &&
               (dy<=0 || bool(m&y_plus));
    }
};
// Explicitly separated from CPU/GPU parity. Successful byte equality is
// necessary but not sufficient for publication, mesh/light or persistence.
enum class PublishBlocker : uint8_t {
    None, UncertifiedParity, StaleClaim, UnverifiedLighting,
    UnverifiedNeighbors, UnresolvedPersistence
};
struct PublicationEvidence {
    bool cpu_parity=false,claim_current=false;
    bool lighting_current=false,neighbors_current=false,persistence_prepared=false;
    constexpr PublishBlocker evaluate()const noexcept{
        if(!cpu_parity)return PublishBlocker::UncertifiedParity;
        if(!claim_current)return PublishBlocker::StaleClaim;
        if(!lighting_current)return PublishBlocker::UnverifiedLighting;
        if(!neighbors_current)return PublishBlocker::UnverifiedNeighbors;
        if(!persistence_prepared)return PublishBlocker::UnresolvedPersistence;
        return PublishBlocker::None;
    }
};
} // namespace Gpu_Village_Change_Propagation
