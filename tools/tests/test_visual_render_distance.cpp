#include "world/chunks/Visual_Render_Distance.h"
#include "world/chunks/Gpu_World_Distances.h"
#include "world/chunks/Gpu_Visual_Cpu_Retirement.h"
#include <cassert>
#include <climits>
#include <iostream>

int main() {
    using namespace Visual_Render_Distance;
    using namespace Gpu_World_Streaming;
    for (int near = -10; near < 70; ++near) {
        for (int far = -10; far < 70; ++far) {
            const int cpu = clamp(near);
            const int visualRadius = visual(near, far);
            assert(visualRadius >= cpu);
            assert(visualRadius <= Config::render_distance_max);
            assert(effective(near,far,true) == visualRadius);
            assert(effective(near,far,false) == cpu);
            Window vk{0,0,0,visualRadius,4,cpu};
            assert(validWindow(vk));
            assert(zone(vk,cpu,0,0) == Zone::Cpu);
            if (visualRadius > cpu) {
                assert(zone(vk,cpu+1,0,0) == Zone::Guard);
                if (visualRadius > cpu+1) {
                    assert(zone(vk,cpu+2,0,0) == Zone::Gpu);
                    assert(candidate(vk,cpu+2,0,0));
                }
            }
            assert(!candidate(vk,cpu,0,0));
        }
    }
    Distances d;
    d.setRender(48);d.setCpu(6);
    auto w = d.window(0,0,0);
    assert(zone(w,6,0,0)==Zone::Cpu);
    assert(zone(w,7,0,0)==Zone::Guard);
    assert(zone(w,8,0,0)==Zone::Gpu);
    // A visual distance equal to the CPU radius adds no GPU-only requests.
    d.setRender(6);
    w=d.window(0,0,0);
    assert(!candidate(w,8,0,0));
    assert(visual(48,2)==48 && visual(2,INT_MAX)==48);
    for (int radius = 2; radius <= 48; ++radius) {
        const float far = projection_far(radius);
        const float fog = fog_end(radius, far);
        assert(far >= Config::camera_far);
        assert(fog < far);
        assert(fog >= float(radius * Config::chunk_size));
    }
    assert(migrate_legacy_ordinary(48,true)==6);
    assert(migrate_legacy_ordinary(48,false)==48);
    assert(migrate_legacy_ordinary(3,true)==3);
    // Stage 208: shrinking the ordinary CPU radius must hand off only
    // reproducible, never-saved chunks in the Vulkan-only ring.
    for (int near = 2; near <= 24; ++near) {
        Window vk{0,0,0,48,6,near};
        for (int ring = 0; ring <= 48; ++ring) {
            const bool expected = candidate(vk,ring,0,0);
            assert(Gpu_Visual_Cpu_Retirement::eligible(vk,ring,0,0,true,false,false)==expected);
            assert(!Gpu_Visual_Cpu_Retirement::eligible(vk,ring,0,0,false,false,false));
            assert(!Gpu_Visual_Cpu_Retirement::eligible(vk,ring,0,0,true,true,false));
            assert(!Gpu_Visual_Cpu_Retirement::eligible(vk,ring,0,0,true,false,true));
        }
    }
    assert(!Gpu_Visual_Cpu_Retirement::eligible({INT32_MIN,0,0,48,6,6},
                                                INT32_MAX,0,0,true,false,false));
    assert(projection_far(48) > 2100.0f);
    assert(fog_end(48,projection_far(48)) > 2000.0f);
    std::cout << "Visual distance GPU window constraints: PASS\n";
}
