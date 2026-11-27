#include "world/generation/Gpu_Village_Change_Propagation.h"
#include <cassert>
#include <cstdint>
#include <iostream>
using namespace Gpu_Village_Change_Propagation;
int main(){
    Footprint untouched{};
    assert(untouched.coherent()&&!untouched.changed());
    assert(!untouched.affects_geometry_neighbor(0,0,0));
    assert(!untouched.affects_sky_neighbor(0,-1,0));
    // One ID edited on the x-/z+ intersection at y=0.
    Footprint corner{1,1,0,1,0,x_minus|y_minus|z_plus,
                      x_minus|y_minus|z_plus,1u};
    assert(corner.coherent()&&corner.changed());
    assert(corner.affects_geometry_neighbor(0,0,0));
    assert(corner.affects_geometry_neighbor(-1,-1,1));
    assert(!corner.affects_geometry_neighbor(1,0,0));
    assert(!corner.affects_geometry_neighbor(-2,0,0));
    assert(corner.affects_blocklight_neighbor(-1,0,0));
    assert(corner.affects_sky_neighbor(-1,-50,1));
    assert(!corner.affects_sky_neighbor(0,1,0));
    assert(corner.needs_skylight_recompute());
    // A near-border edit is within light spread but doesn't touch a mesh face.
    Footprint haloOnly{1,1,0,1,0,0,x_minus,1u<<7};
    assert(haloOnly.coherent());
    assert(!haloOnly.affects_geometry_neighbor(-1,0,0));
    assert(haloOnly.affects_blocklight_neighbor(-1,0,0));
    // Orientation-only changes can affect visibility and skylight.
    Footprint metadataOnly{1,0,1,0,1,y_plus,y_plus,1u<<31};
    assert(metadataOnly.coherent()&&metadataOnly.needs_skylight_recompute());
    assert(metadataOnly.affects_geometry_neighbor(0,1,0));
    for(uint32_t wrong=0;wrong<10;wrong++){
        auto corrupt=corner;
        switch(wrong){
            case 0:corrupt.changed_words=2;break;
            case 1:corrupt.block_words=2;break;
            case 2:corrupt.changed_ids=0;break;
            case 3:corrupt.changed_ids=3;break;
            case 4:corrupt.changed_meta_bytes=1;break;
            case 5:corrupt.changed_y_layers=0;break;
            case 6:corrupt.boundary_faces=64;break;
            case 7:corrupt.light_halo_faces=0;break;
            case 8:corrupt.metadata_words=8193;break;
            case 9:corrupt.changed_words=24577;break;
        }
        assert(!corrupt.coherent());
    }
    auto phantom=untouched;phantom.boundary_faces=x_plus;
    phantom.light_halo_faces=x_plus;
    assert(!phantom.coherent());
    PublicationEvidence gate{};
    assert(gate.evaluate()==PublishBlocker::UncertifiedParity);
    gate.cpu_parity=true;
    assert(gate.evaluate()==PublishBlocker::StaleClaim);
    gate.claim_current=true;
    assert(gate.evaluate()==PublishBlocker::UnverifiedLighting);
    gate.lighting_current=true;
    assert(gate.evaluate()==PublishBlocker::UnverifiedNeighbors);
    gate.neighbors_current=true;
    assert(gate.evaluate()==PublishBlocker::UnresolvedPersistence);
    gate.persistence_prepared=true;
    assert(gate.evaluate()==PublishBlocker::None);
    gate.claim_current=false;
    assert(gate.evaluate()==PublishBlocker::StaleClaim);
    std::cout<<"Stage187: GPU dirty footprint, conservative neighbors, and fail-closed publication gates PASS\n";
}
