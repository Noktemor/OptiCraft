#include "world/chunks/Chunk_Stream_Window.h"
#include "world/chunks/Visual_Render_Distance.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include "world/chunks/Gpu_World_Distances.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <algorithm>

int main() {
    using namespace Gpu_World_Streaming;
    static_assert(Visual_Render_Distance::clamp(48)==16);
    static_assert(Visual_Render_Distance::clamp(16)==16);
    static_assert(Visual_Render_Distance::clamp(1)==Config::render_distance_min);
    static_assert(Visual_Render_Distance::effective(48,48,true)==16);
    static_assert(Visual_Render_Distance::interactive(48,true)==8);
    static_assert(Visual_Render_Distance::interactive(48,false)==16);
    // At every render distance, the X/Z window is a full square. Y must not
    // contract as a function of the X/Z ring (the old large-radius bug).
    for (int radius : {2, 4, 15, 23, 24, 32, 35, 48}) {
        for (int half : {2, 4, 7, 12}) {
            for (int ring=0; ring<=radius; ++ring) {
                assert(Chunk_Stream_Window::vertical_half(radius,half,ring)==half);
                assert(Chunk_Stream_Window::wanted(radius,half,ring,half,ring));
                assert(Chunk_Stream_Window::wanted(radius,half,ring,half,0));
                assert(Chunk_Stream_Window::wanted(radius,half,0,half,ring));
                assert(!Chunk_Stream_Window::wanted(radius,half,ring,half+1,ring));
            }
            assert(!Chunk_Stream_Window::wanted(radius,half,radius+1,0,0));
            assert(!Chunk_Stream_Window::wanted(radius,half,0,0,radius+1));
        }
    }
    // Demand accounting must equal the exact number of slots in the square Y
    // prism, not the old falloff profile. Include the +/-Y world-bound clips.
    for (int radius : {2, 15, 24, 32, 48}) {
        for (int centerY : {Config::world_min_chunk_y, -1, 5, 14, 25, Config::world_max_chunk_y}) {
            const Window w{17,centerY,-23,radius,12,2};
            const auto lo=std::max(Config::world_min_chunk_y,centerY-12);
            const auto hi=std::min(Config::world_max_chunk_y,centerY+12);
            const uint64_t levels=uint64_t(hi-lo+1);
            const uint64_t side=uint64_t(radius*2+1);
            assert(requestedSlots(w)==side*side*levels);
            const uint64_t innerSide=uint64_t((std::min(w.cpu_radius+1,radius)*2+1));
            assert(requestedGpuSlots(w)==(side*side-innerSide*innerSide)*levels);
            for (int dx=-radius;dx<=radius;++dx) {
                for (int dz=-radius;dz<=radius;++dz) {
                    // Both corner and edge columns have exactly the same Y range.
                    assert(visible(w,w.x+dx,lo,w.z+dz));
                    assert(visible(w,w.x+dx,hi,w.z+dz));
                    const bool far=(std::max(std::abs(dx),std::abs(dz))>w.cpu_radius+1);
                    assert(candidate(w,w.x+dx,lo,w.z+dz)==far);
                    assert(candidate(w,w.x+dx,hi,w.z+dz)==far);
                }
            }
            assert(!visible(w,w.x+radius+1,centerY,w.z));
            assert(!candidate(w,w.x+radius+1,centerY,w.z));
            assert(!visible(w,w.x,Config::world_max_chunk_y+1,w.z));
        }
    }
    std::cout<<"[PASS] square XZ window, constant full configured Y at every ring, "
                "GPU/CPU ownership and exact slot counts\n";
}
