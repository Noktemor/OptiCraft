#include "world/blocks/Lily_Pad.h"
#include "world/blocks/Torch_Mount.h"
#include "world/blocks/Block_Shapes.h"
#include "world/blocks/Door_Profile.h"
#include "world/blocks/Banner_Rules.h"
#include "world/blocks/Cake_Rules.h"
#include <algorithm>
#include "world/logic/Copper_Wire_Topology.h"
#include "world/blocks/Copper_Wire_Shape.h"

uint8_t stairs_high_side(uint8_t meta) {
    return static_cast<uint8_t>(meta & 3u);
}

uint8_t opposite_facing(uint8_t meta) {
    return static_cast<uint8_t>((meta + 2u) & 3u);
}

uint8_t stairs_effective_meta(uint8_t meta, bool front_is_stairs, uint8_t front_meta,
                              bool back_is_stairs, uint8_t back_meta) {
    const uint8_t facing = static_cast<uint8_t>(meta & 3u);
    const uint8_t left = static_cast<uint8_t>((facing + 3u) & 3u);
    const uint8_t right = static_cast<uint8_t>((facing + 1u) & 3u);

    // A perpendicular stair in front makes an outer corner. A perpendicular stair behind
    // makes an inner corner. Front takes precedence in a compact 2x2 stair junction.
    uint8_t corner = 0u;
    uint8_t side = 0u; // 0 = left, 1 = right
    if (front_is_stairs && Half_Block::upper(meta) == Half_Block::upper(front_meta)) {
        const uint8_t neighbor_facing = static_cast<uint8_t>(front_meta & 3u);
        if (neighbor_facing == left) { corner = 1u; side = 0u; }
        else if (neighbor_facing == right) { corner = 1u; side = 1u; }
    }
    if (corner == 0u && back_is_stairs && Half_Block::upper(meta) == Half_Block::upper(back_meta)) {
        const uint8_t neighbor_facing = static_cast<uint8_t>(back_meta & 3u);
        if (neighbor_facing == left) { corner = 2u; side = 0u; }
        else if (neighbor_facing == right) { corner = 2u; side = 1u; }
    }
    return static_cast<uint8_t>((meta & Half_Block::upper_bit) | facing | (corner << 2u) | (side << 4u));
}

bool shapes_connect(Block_Shape own, Block_Shape neighbor, bool full_cube) {
    if (full_cube) return true;
    if (own == Block_Shape::Fence) return neighbor == Block_Shape::Fence || neighbor == Block_Shape::FenceGate;
    if (own == Block_Shape::Wall) return neighbor == Block_Shape::Wall;
    if (own == Block_Shape::Pane) return neighbor == Block_Shape::Pane;
    return false;
}

uint8_t shape_connection_meta(Block_Shape, bool north, bool east, bool south, bool west) {
    return static_cast<uint8_t>((north ? 1u : 0u) | (east ? 2u : 0u) |
                                (south ? 4u : 0u) | (west ? 8u : 0u));
}

int shape_boxes(Block_Shape shape, uint8_t meta, Shape_Box out[16]) {
    if(shape>=Block_Shape::CocoaFirst&&shape<=Block_Shape::CocoaLast){
        const int variant=int(shape)-int(Block_Shape::CocoaFirst);
        const unsigned side=unsigned(variant)&3u;
        const float r=float(2+variant/4)/16.f,depth=2.f*r;
        const float lo=.5f-r,hi=.5f+r,y=.75f-depth;
        if(side==0)out[0]={{lo,y,1.f-depth},{hi,.75f,1.f}};
        if(side==1)out[0]={{0.f,y,lo},{depth,.75f,hi}};
        if(side==2)out[0]={{lo,y,0.f},{hi,.75f,depth}};
        if(side==3)out[0]={{1.f-depth,y,lo},{1.f,.75f,hi}};
        return 1;
    }
    switch (shape) {
        case Block_Shape::TampedPath:
            out[0] = {glm::vec3(0.f),glm::vec3(1.f,15.f/16.f,1.f)};
            return 1;
        case Block_Shape::Slab: {
            const float y = Half_Block::upper(meta) ? .5f : 0.f;
            out[0] = {glm::vec3(0.f,y,0.f), glm::vec3(1.f,y+.5f,1.f)};
            return 1;
        }
        case Block_Shape::Stairs: {
            // Four lower quarter-columns cover the bottom half. The upper footprint is a
            // two-quarter strip (straight), one quarter (outer corner), or three quarters
            // (inner corner). Keeping quarters separate lets the mesh shader cull every
            // shared internal face generically; it avoids coplanar overlap/z-fighting.
            constexpr float half = 0.5f;
            for (int qz = 0; qz < 2; ++qz) {
                for (int qx = 0; qx < 2; ++qx) {
                    out[qz * 2 + qx] = {
                        glm::vec3(qx * half, 0.0f, qz * half),
                        glm::vec3((qx + 1) * half, half, (qz + 1) * half)
                    };
                }
            }

            const uint8_t facing = static_cast<uint8_t>(meta & 3u);
            const uint8_t corner = static_cast<uint8_t>((meta >> 2u) & 3u);
            const bool right_side = (meta & 16u) != 0u;
            uint8_t facing_mask = 0u;
            uint8_t side_mask = 0u;
            // Quadrant bits: 0=NW, 1=NE, 2=SW, 3=SE.
            switch (facing) {
                case Block_Meta::facing_north: facing_mask = 0x3u; break;
                case Block_Meta::facing_east:  facing_mask = 0xAu; break;
                case Block_Meta::facing_south: facing_mask = 0xCu; break;
                default:                       facing_mask = 0x5u; break;
            }
            const uint8_t side_direction = right_side
                ? static_cast<uint8_t>((facing + 1u) & 3u)
                : static_cast<uint8_t>((facing + 3u) & 3u);
            switch (side_direction) {
                case Block_Meta::facing_north: side_mask = 0x3u; break;
                case Block_Meta::facing_east:  side_mask = 0xAu; break;
                case Block_Meta::facing_south: side_mask = 0xCu; break;
                default:                       side_mask = 0x5u; break;
            }

            uint8_t upper_mask = facing_mask;
            if (corner == 1u) upper_mask = static_cast<uint8_t>(facing_mask & side_mask); // outer L-turn tip
            else if (corner == 2u) upper_mask = static_cast<uint8_t>(facing_mask | side_mask); // inner L-fill
            // Compact upper boxes so the mesh shader never scans holes in the output array.
            int count = 4;
            for (int quadrant = 0; quadrant < 4; ++quadrant) {
                if ((upper_mask & (1u << quadrant)) == 0u) continue;
                const int qx = quadrant & 1;
                const int qz = quadrant >> 1;
                out[count++] = {glm::vec3(qx * half, half, qz * half),
                                glm::vec3((qx + 1) * half, 1.0f, (qz + 1) * half)};
            }
            if (Half_Block::upper(meta)) {
                for (int i=0; i<count; ++i) {
                    const float low = out[i].lo.y;
                    out[i].lo.y = 1.f - out[i].hi.y;
                    out[i].hi.y = 1.f - low;
                }
            }
            return count;
        }

        case Block_Shape::Plate:
            // Пластинка 1/16 толщиной у пола (медный провод).
            out[0] = {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(1.0f, 1.0f / 16.0f, 1.0f)};
            return 1;
        case Block_Shape::Wire: {
            // Декодируем плотный индекс: 81 напольная форма и 128 настенных.
            // Для пола каждый из четырёх подъёмов независим от остальных.
            constexpr float p = 1.0f / 16.0f;
            const auto state = Copper_Wire_Shape::decode(meta);
            const uint8_t mount = state.mount;
            const uint8_t arms = state.arms;
            auto add = [&](float x0,float y0,float z0,float x1,float y1,float z1,int& n) {
                Shape_Box b{glm::vec3(x0*p,y0*p,z0*p),glm::vec3(x1*p,y1*p,z1*p)};
                if (mount == 1u || mount == 2u) { // Поворачиваем геометрию на стену ±X
                    b.lo = mount == 1u ? glm::vec3(1.0f-b.hi.y,b.lo.x,b.lo.z)
                                         : glm::vec3(b.lo.y,b.lo.x,b.lo.z);
                    b.hi = mount == 1u ? glm::vec3(1.0f-y0*p,x1*p,z1*p)
                                         : glm::vec3(y1*p,x1*p,z1*p);
                } else if (mount == 3u || mount == 4u) { // Поворачиваем геометрию на стену ±Z
                    b.lo = mount == 3u ? glm::vec3(b.lo.x,b.lo.z,1.0f-b.hi.y)
                                         : glm::vec3(b.lo.x,b.lo.z,b.lo.y);
                    b.hi = mount == 3u ? glm::vec3(x1*p,z1*p,1.0f-y0*p)
                                         : glm::vec3(x1*p,z1*p,y1*p);
                }
                out[n++] = b;
            };
            int n=0;
            if (arms == 5u && state.rises==0u && !state.floor_bridge) { add(6,0,0,10,2,16,n); return n; } // Линия север–юг
            if (arms == 10u && state.rises==0u && !state.floor_bridge){ add(0,0,6,16,2,10,n); return n; } // Линия восток–запад
            add(6,0,6,10,2,10,n); // Центральный узел, в том числе у одиночного провода
            if (arms & 1u) add(6,0,0,10,2,6,n);   // Север
            if (arms & 2u) add(10,0,6,16,2,10,n); // Восток
            if (arms & 4u) add(6,0,10,10,2,16,n); // Юг
            if (arms & 8u) add(0,0,6,6,2,10,n);   // Запад
            // Полные вертикальные участки: до четырёх одновременно.
            // Направления строго N,E,S,W, как в CPU- и GPU-расчётах формы.
            if (mount==0u) {
                if(state.rises&1u)out[n++]={glm::vec3(6*p,0,0),glm::vec3(10*p,1,2*p)};
                if(state.rises&2u)out[n++]={glm::vec3(14*p,0,6*p),glm::vec3(1,1,10*p)};
                if(state.rises&4u)out[n++]={glm::vec3(6*p,0,14*p),glm::vec3(10*p,1,1)};
                if(state.rises&8u)out[n++]={glm::vec3(0,0,6*p),glm::vec3(2*p,1,10*p)};
            }
            // Напольный переход к настенному проводу сохраняет отдельное состояние.
            if (state.floor_bridge && mount!=0u) {
                if (mount==1u) {
                    out[n++]={glm::vec3(0,0,6*p),glm::vec3(14*p,2*p,10*p)};
                    out[n++]={glm::vec3(14*p,0,6*p),glm::vec3(1,8*p,10*p)};
                } else if (mount==2u) {
                    out[n++]={glm::vec3(2*p,0,6*p),glm::vec3(1,2*p,10*p)};
                    out[n++]={glm::vec3(0,0,6*p),glm::vec3(2*p,8*p,10*p)};
                } else if (mount==3u) {
                    out[n++]={glm::vec3(6*p,0,0),glm::vec3(10*p,2*p,14*p)};
                    out[n++]={glm::vec3(6*p,0,14*p),glm::vec3(10*p,8*p,1)};
                } else if (mount==4u) {
                    out[n++]={glm::vec3(6*p,0,2*p),glm::vec3(10*p,2*p,1)};
                    out[n++]={glm::vec3(6*p,0,0),glm::vec3(10*p,8*p,2*p)};
                }
            }
            return n;
        }
        case Block_Shape::Button: {
            // Button is a 6x4-pixel plate mounted on one of six supporting faces.
            // The same box is used for GPU mesh generation, ray-picking and UI previews.
            // Bits 0..2: mount (+X,-X,+Y,-Y,+Z,-Z); bit 3: pressed (depth 1 vs 2px).
            constexpr float p = 1.0f / 16.0f;
            constexpr float width0 = 5.0f * p, width1 = 11.0f * p;
            constexpr float height0 = 6.0f * p, height1 = 10.0f * p;
            const float thickness = ((meta & Block_Meta::active_bit) != 0u ? 1.0f : 2.0f) * p;
            switch (meta & 7u) {
                case 0:  out[0] = {glm::vec3(1.0f - thickness, height0, width0), glm::vec3(1.0f, height1, width1)}; break;
                case 1:  out[0] = {glm::vec3(0.0f, height0, width0), glm::vec3(thickness, height1, width1)}; break;
                case 2:  out[0] = {glm::vec3(width0, 1.0f - thickness, height0), glm::vec3(width1, 1.0f, height1)}; break;
                case 3:  out[0] = {glm::vec3(width0, 0.0f, height0), glm::vec3(width1, thickness, height1)}; break;
                case 4:  out[0] = {glm::vec3(width0, height0, 1.0f - thickness), glm::vec3(width1, height1, 1.0f)}; break;
                default: out[0] = {glm::vec3(width0, height0, 0.0f), glm::vec3(width1, height1, thickness)}; break;
            }
            return 1;
        }
        // All dimensions below are multiples of 1/16 (vanilla pixel coordinates). The GPU
        // stores them as 1/64, so the same boxes drive rendering, collision and ray selection.
        case Block_Shape::Fence:
        case Block_Shape::Wall:
        case Block_Shape::Pane: {
            constexpr float p = 1.0f / 16.0f;
            int n = 0;
            const bool wall = shape == Block_Shape::Wall;
            const bool pane = shape == Block_Shape::Pane;
            const float center = pane ? 7.0f : wall ? 4.0f : 6.0f;
            const float end = 16.0f - center;
            out[n++] = {glm::vec3(center*p, 0.0f, center*p),
                        glm::vec3(end*p, (pane ? 16.0f : 16.0f)*p, end*p)};
            for (int dir = 0; dir < 4; ++dir) {
                if ((meta & (1u << dir)) == 0u) continue;
                const float x0 = dir == 1 ? end : dir == 3 ? 0.0f : center;
                const float x1 = dir == 1 ? 16.0f : dir == 3 ? center : end;
                const float z0 = dir == 2 ? end : dir == 0 ? 0.0f : center;
                const float z1 = dir == 2 ? 16.0f : dir == 0 ? center : end;
                if (pane || wall) {
                    out[n++] = {glm::vec3(x0*p, 0.0f, z0*p),
                                glm::vec3(x1*p, (wall ? 13.0f : 16.0f)*p, z1*p)};
                } else {
                    out[n++] = {glm::vec3(x0*p, 6*p, z0*p), glm::vec3(x1*p, 9*p, z1*p)};
                    out[n++] = {glm::vec3(x0*p, 12*p, z0*p), glm::vec3(x1*p, 15*p, z1*p)};
                }
            }
            return n;
        }
        case Block_Shape::FenceGate: {
            constexpr float p = 1.0f / 16.0f;
            // Closed gate has two posts and horizontal bars. Open gate folds both leaves
            // against their posts; meta bit 2 is open and bits 0..1 are facing.
            const bool open = (meta & 4u) != 0u;
            int n = 0;
            auto add = [&](float x0,float y0,float z0,float x1,float y1,float z1) {
                Shape_Box b{glm::vec3(x0*p,y0*p,z0*p),glm::vec3(x1*p,y1*p,z1*p)};
                for (int k=0; k<(meta&3u); ++k) {
                    const float a=b.lo.x, c=b.hi.x;
                    b.lo.x=b.lo.z; b.hi.x=b.hi.z;
                    b.lo.z=1.0f-c; b.hi.z=1.0f-a;
                }
                out[n++]=b;
            };
            add(0,0,6,2,16,10); add(14,0,6,16,16,10);
            if (open) {
                add(0,5,10,2,8,16); add(14,5,10,16,8,16);
                add(0,11,10,2,14,16); add(14,11,10,16,14,16);
            } else {
                add(2,5,7,14,8,9); add(2,11,7,14,14,9);
            }
            return n;
        }
        case Block_Shape::Door: {
            // Extrude the opaque portions of the cutout. The four component
            // boxes are private to collision and ray traversal, not the outline.
            int count=0;
            auto add=[&](Door_Profile::Rect r) {
                const auto a=Door_Profile::rotate({r.x0,r.y0,0.f},meta);
                const auto b=Door_Profile::rotate({r.x1,r.y1,Door_Profile::thickness},meta);
                out[count++]={glm::min(a,b),glm::max(a,b)};
            };
            if(Door_Profile::upper(meta)){
                for(auto r:Door_Profile::frame)add(r);
            }else add(Door_Profile::solid_face);
            return count;
        }
        case Block_Shape::Trapdoor: {
            const bool open = (meta & 4u) != 0u;
            Shape_Box b = open
                ? Shape_Box{glm::vec3(0,0,0),glm::vec3(1,1,3.0f/16.0f)}
                : ((meta & 8u) != 0u
                    ? Shape_Box{glm::vec3(0,13.0f/16.0f,0),glm::vec3(1,1,1)}
                    : Shape_Box{glm::vec3(0,0,0),glm::vec3(1,3.0f/16.0f,1)});
            if (open) for(int k=0;k<(meta&3u);++k) {
                const float a=b.lo.x,c=b.hi.x;
                b.lo.x=b.lo.z;b.hi.x=b.hi.z;b.lo.z=1.0f-c;b.hi.z=1.0f-a;
            }
            out[0]=b;return 1;
        }
        case Block_Shape::TensionHook: {
            constexpr float px=1.f/16.f;
            out[0]={glm::vec3(5*px,2*px,14*px),glm::vec3(11*px,9*px,1.f)};
            out[1]={glm::vec3(7*px,3*px,9*px), glm::vec3(9*px,5*px,14*px)};
            for(int i=0;i<2;++i)for(unsigned k=0;k<(meta&3u);++k){
                auto& b=out[i];
                const auto lx=b.lo.x,hx=b.hi.x;
                b.lo.x=1.f-b.hi.z;b.hi.x=1.f-b.lo.z;b.lo.z=lx;b.hi.z=hx;
            }
            return 2;
        }
        case Block_Shape::TensionThread: {
            const float low=(meta&16u)?3.f/64.f:1.f/64.f;
            const float high=low+1.f/64.f;
            const unsigned axes=meta&3u;
            int n=0;
            if(axes!=2u)out[n++]={glm::vec3(0,low,31.f/64.f),glm::vec3(1,high,33.f/64.f)};
            if(axes!=1u)out[n++]={glm::vec3(31.f/64.f,low,0),glm::vec3(33.f/64.f,high,1)};
            return n;
        }
        case Block_Shape::PressurePlate:
            out[0] = {glm::vec3(1.0f/16,0,1.0f/16),glm::vec3(15.0f/16,(meta&4u)?0.5f/16:1.0f/16,15.0f/16)};
            return 1;
        case Block_Shape::Ladder: {
            // Meta points from the plate toward its supporting wall.
            constexpr float t=1.f/16.f;
            switch(meta&3u){
                case 1:out[0]={{1.f-t,0,0},{1,1,1}};break; // +X
                case 2:out[0]={{0,0,1.f-t},{1,1,1}};break; // +Z
                case 3:out[0]={{0,0,0},{t,1,1}};break;     // -X
                default:out[0]={{0,0,0},{1,1,t}};break;    // -Z
            }
            return 1;
        }
        case Block_Shape::LilyPad:
            out[0]={glm::vec3(1.f/16,Lily_Pad::bottom,1.f/16),
                    glm::vec3(15.f/16,Lily_Pad::top,15.f/16)};return 1;
        case Block_Shape::Carpet:
            out[0] = {glm::vec3(0),glm::vec3(1,1.0f/16,1)};return 1;
        case Block_Shape::Cake: {
            const auto left=1u+2u*std::min(unsigned(meta),unsigned(Cake_Rules::slices-1));
            out[0]={glm::vec3(float(left)/16.f,0,1.0f/16),glm::vec3(15.0f/16,0.5f,15.0f/16)};
            return 1;
        }
        case Block_Shape::SnowLayer:
            out[0] = {glm::vec3(0),glm::vec3(1,static_cast<float>(((meta&7u)+1u))/8.0f,1)};return 1;
        case Block_Shape::Sign:
        case Block_Shape::HangingSign: {
            const bool hanging = shape == Block_Shape::HangingSign;
            int n=0;
            // Rotate sign board, and place pole/chain under or above it.
            Shape_Box board = hanging
                ? Shape_Box{glm::vec3(0,4.0f/16,7.0f/16),glm::vec3(1,12.0f/16,9.0f/16)}
                : Shape_Box{glm::vec3(0,7.0f/16,7.0f/16),glm::vec3(1,15.0f/16,9.0f/16)};
            for (int k=0;k<(meta&3u);++k) {
                const float a=board.lo.x,c=board.hi.x;
                board.lo.x=board.lo.z;board.hi.x=board.hi.z;
                board.lo.z=1.0f-c;board.hi.z=1.0f-a;
            }
            out[n++]=board;
            if (hanging) {
                out[n++]={glm::vec3(3.0f/16,12.0f/16,7.0f/16),glm::vec3(4.0f/16,1,9.0f/16)};
                out[n++]={glm::vec3(12.0f/16,12.0f/16,7.0f/16),glm::vec3(13.0f/16,1,9.0f/16)};
            } else out[n++]={glm::vec3(7.0f/16,0,7.0f/16),glm::vec3(9.0f/16,7.0f/16,9.0f/16)};
            return n;
        }
        case Block_Shape::Rail:
            out[0]={glm::vec3(0,0,0),glm::vec3(1,1.0f/16,1)};return 1;
        case Block_Shape::Chain:
            out[0]={glm::vec3(7.0f/16,0,7.0f/16),glm::vec3(9.0f/16,1,9.0f/16)};return 1;
        case Block_Shape::Lantern:
            out[0]={glm::vec3(5.0f/16,2.0f/16,5.0f/16),glm::vec3(11.0f/16,11.0f/16,11.0f/16)};
            out[1]={glm::vec3(7.0f/16,11.0f/16,7.0f/16),glm::vec3(9.0f/16,15.0f/16,9.0f/16)};
            out[2]={glm::vec3(4.0f/16,1.0f/16,4.0f/16),glm::vec3(12.0f/16,2.0f/16,12.0f/16)};
            return 3;
        case Block_Shape::Cauldron: {
            constexpr float p=1.0f/16;
            out[0]={glm::vec3(0,0,0),glm::vec3(1,3*p,1)};
            out[1]={glm::vec3(0,3*p,0),glm::vec3(2*p,1,1)};
            out[2]={glm::vec3(14*p,3*p,0),glm::vec3(1,1,1)};
            out[3]={glm::vec3(2*p,3*p,0),glm::vec3(14*p,1,2*p)};
            out[4]={glm::vec3(2*p,3*p,14*p),glm::vec3(14*p,1,1)};
            return 5;
        }
        case Block_Shape::Hopper: {
            constexpr float p=1.0f/16;
            out[0]={glm::vec3(2*p,0,2*p),glm::vec3(14*p,10*p,14*p)};
            out[1]={glm::vec3(0,10*p,0),glm::vec3(2*p,1,1)};
            out[2]={glm::vec3(14*p,10*p,0),glm::vec3(1,1,1)};
            out[3]={glm::vec3(2*p,10*p,0),glm::vec3(14*p,1,2*p)};
            out[4]={glm::vec3(2*p,10*p,14*p),glm::vec3(14*p,1,1)};
            out[5]={glm::vec3(6*p,0,6*p),glm::vec3(10*p,2*p,10*p)};
            return 6;
        }
        case Block_Shape::Bed: {
            constexpr float p=1.f/16.f;
            out[0]={glm::vec3(0,3*p,0),glm::vec3(1,9*p,1)};
            const bool head=(meta&8u)!=0u;
            const auto direction=meta&3u; // foot -> head
            const auto edge=head?direction:(direction^2u);
            const auto leg=[](int x,int z){return Shape_Box{{x*p,0,z*p},{(x+2)*p,3*p,(z+2)*p}};};
            if((edge&1u)==0u){
                const int z=edge==0u?1:13;
                out[1]=leg(1,z);out[2]=leg(13,z);
            }else{
                const int x=edge==1u?13:1;
                out[1]=leg(x,1);out[2]=leg(x,13);
            }
            // Material order is shared by the renderers: cloth, two legs, optional pillow.
            if(!head)return 3;
            switch(direction){
                case 0: out[3]={{2*p,9*p,0},{14*p,11*p,5*p}};break;
                case 1: out[3]={{11*p,9*p,2*p},{1,11*p,14*p}};break;
                case 2: out[3]={{2*p,9*p,11*p},{14*p,11*p,1}};break;
                default:out[3]={{0,9*p,2*p},{5*p,11*p,14*p}};break;
            }
            return 4;
        }
        case Block_Shape::Candle:
            out[0]={glm::vec3(7.0f/16,0,7.0f/16),glm::vec3(9.0f/16,7.0f/16,9.0f/16)};return 1;
        case Block_Shape::Rod:
            if((meta&16u)&&(meta&7u)<6u){
                const unsigned mount=meta&7u,axis=mount/2;
                const bool positive=(mount&1u)!=0;
                glm::vec3 lo(7.f/16),hi(9.f/16);
                lo[axis]=0;hi[axis]=1;out[0]={lo,hi};
                lo=glm::vec3(6.f/16);hi=glm::vec3(10.f/16);
                lo[axis]=positive?.75f:0.f;hi[axis]=positive?1.f:.25f;out[1]={lo,hi};
                return 2;
            }
            out[0]={glm::vec3(7.0f/16,0,7.0f/16),glm::vec3(9.0f/16,1,9.0f/16)};return 1;
        case Block_Shape::FlowerPot:
            out[0]={glm::vec3(5.0f/16,0,5.0f/16),glm::vec3(11.0f/16,1.0f/16,11.0f/16)};
            out[1]={glm::vec3(5.0f/16,1.0f/16,5.0f/16),glm::vec3(6.0f/16,6.0f/16,11.0f/16)};
            out[2]={glm::vec3(10.0f/16,1.0f/16,5.0f/16),glm::vec3(11.0f/16,6.0f/16,11.0f/16)};
            out[3]={glm::vec3(6.0f/16,1.0f/16,5.0f/16),glm::vec3(10.0f/16,6.0f/16,6.0f/16)};
            out[4]={glm::vec3(6.0f/16,1.0f/16,10.0f/16),glm::vec3(10.0f/16,6.0f/16,11.0f/16)};
            return 5;
        case Block_Shape::Bell:
            out[0]={glm::vec3(5.0f/16,2.0f/16,5.0f/16),glm::vec3(11.0f/16,11.0f/16,11.0f/16)};
            out[1]={glm::vec3(7.0f/16,11.0f/16,7.0f/16),glm::vec3(9.0f/16,1,9.0f/16)};return 2;
        case Block_Shape::Grindstone:
            out[0]={glm::vec3(2.0f/16,0,5.0f/16),glm::vec3(4.0f/16,12.0f/16,11.0f/16)};
            out[1]={glm::vec3(12.0f/16,0,5.0f/16),glm::vec3(14.0f/16,12.0f/16,11.0f/16)};
            out[2]={glm::vec3(4.0f/16,4.0f/16,3.0f/16),glm::vec3(12.0f/16,14.0f/16,13.0f/16)};return 3;
        case Block_Shape::Lectern:
            out[0]={glm::vec3(6.0f/16,0,6.0f/16),glm::vec3(10.0f/16,12.0f/16,10.0f/16)};
            out[1]={glm::vec3(2.0f/16,12.0f/16,2.0f/16),glm::vec3(14.0f/16,15.0f/16,14.0f/16)};
            out[2]={glm::vec3(4.0f/16,0,4.0f/16),glm::vec3(12.0f/16,2.0f/16,12.0f/16)};
            if(!(meta&60u))return 3;
            out[3]={glm::vec3(3.f/16,15.f/16,4.f/16),glm::vec3(13.f/16,1,12.f/16)};
            return 4;
        case Block_Shape::PistonHead: {
            // Head plate (4 px) + central shaft (4 px), rotated towards facing direction.
            // The base occupies the previous cell; shaft ends at this cell's rear boundary.
            constexpr float p=1.0f/16.0f;
            out[0]={glm::vec3(0,0,0),glm::vec3(1,1,4*p)};
            out[1]={glm::vec3(6*p,6*p,4*p),glm::vec3(10*p,10*p,1)};
            if((meta&7u)==4u||(meta&7u)==5u){
                for(int b=0;b<2;++b){
                    const auto lo=out[b].lo,hi=out[b].hi;
                    const bool up=(meta&7u)==4u;
                    out[b].lo=glm::vec3(lo.x,up?1.f-hi.z:lo.z,lo.y);
                    out[b].hi=glm::vec3(hi.x,up?1.f-lo.z:hi.z,hi.y);
                }
                return 2;
            }
            const int steps=(4-static_cast<int>(meta&3u))&3;
            for (int b=0;b<2;++b)for (int n=0;n<steps;++n) {
                const float lo_x=out[b].lo.x,hi_x=out[b].hi.x;
                out[b].lo.x=out[b].lo.z;out[b].hi.x=out[b].hi.z;
                out[b].lo.z=1.0f-hi_x;out[b].hi.z=1.0f-lo_x;
            }
            return 2;
        }
        case Block_Shape::TorchPost:
        case Block_Shape::CopperTorchPost: {
            const auto on=Torch_Mount::support(meta,shape==Block_Shape::CopperTorchPost);
            constexpr float u=1.f/64.f;
            if(on.y!=0){
                const bool floor=on.y<0;
                out[0]={{28*u,floor?0.f:1.f-Torch_Mount::cap_low,28*u},
                        {36*u,floor?Torch_Mount::cap_low:1.f,36*u}};
                out[1]={{24*u,floor?Torch_Mount::cap_low:1.f-Torch_Mount::cap_high,24*u},
                        {40*u,floor?Torch_Mount::cap_high:1.f-Torch_Mount::cap_low,40*u}};
                return 2;
            }
            // Connected, stepped voxels lean away from the support. Bounds
            // are exact 1/64 cells so picking and both GPU tables agree.
            const auto wall_box=[&](int near,int far,int low,int high,int half_width){
                if(on.x>0)return Shape_Box{{(64-far)*u,low*u,(32-half_width)*u},{(64-near)*u,high*u,(32+half_width)*u}};
                if(on.x<0)return Shape_Box{{near*u,low*u,(32-half_width)*u},{far*u,high*u,(32+half_width)*u}};
                if(on.z>0)return Shape_Box{{(32-half_width)*u,low*u,(64-far)*u},{(32+half_width)*u,high*u,(64-near)*u}};
                return Shape_Box{{(32-half_width)*u,low*u,near*u},{(32+half_width)*u,high*u,far*u}};
            };
            for(int i=0;i<5;++i)out[i]=wall_box(4*i,4*i+9,10+6*i,16+6*i,4);
            out[5]=wall_box(16,32,40,52,8);
            return 6;
        }
        case Block_Shape::LeverPost:
            // Stone mounting plate + three connected, square wood/metal handle sections.
            // Adjacent cuboids meet without overlaps (internal faces are culled by the mesh shader).
            out[0]={glm::vec3(1.0f/16,0,1.0f/16),glm::vec3(15.0f/16,3.0f/16,15.0f/16)};
            out[1]={glm::vec3(7.0f/16,3.0f/16,7.0f/16),glm::vec3(9.0f/16,7.0f/16,9.0f/16)};
            out[2]={glm::vec3(8.0f/16,7.0f/16,7.0f/16),glm::vec3(10.0f/16,11.0f/16,9.0f/16)};
            out[3]={glm::vec3(7.0f/16,11.0f/16,6.0f/16),glm::vec3(11.0f/16,14.0f/16,10.0f/16)};
            return 4;
        case Block_Shape::TrophyHead: {
            const bool wall=(meta&4u)!=0;
            if(!wall){out[0]={{.25f,0.f,.25f},{.75f,.5f,.75f}};return 1;}
            // Local north front, rear attached to the positive-Z wall.
            out[0]={{.25f,.25f,.5f},{.75f,.75f,1.f}};
            for(unsigned turn=0;turn<(meta&3u);++turn){
                auto& b=out[0];const float lx=b.lo.x,hx=b.hi.x;
                b.lo.x=1.f-b.hi.z;b.hi.x=1.f-b.lo.z;b.lo.z=lx;b.hi.z=hx;
            }
            return 1;
        }
        case Block_Shape::Banner: {
            // All bounds are exact multiples of one texel in the 1/64 mesh table.
            constexpr float u=1.f/64.f;
            const bool wall=(meta&Banner_Rules::wall_bit)!=0;
            const float depth=wall?56.f*u:.5f;
            out[0]={{8*u,12*u,depth-u},{56*u,56*u,depth+u}}; // cloth: first component
            out[1]={{4*u,56*u,depth-4*u},{60*u,60*u,depth+4*u}};
            out[2]=wall?Shape_Box{{28*u,56*u,depth+4*u},{36*u,60*u,1.f}}:
                        Shape_Box{{29*u,0,depth-3*u},{35*u,12*u,depth+3*u}};
            for(int i=0;i<3;++i)for(int k=0;k<(meta&3u);++k){
                auto& b=out[i];const float lx=b.lo.x,hx=b.hi.x;
                b.lo.x=1.f-b.hi.z;b.hi.x=1.f-b.lo.z;b.lo.z=lx;b.hi.z=hx;
            }
            return 3;
        }
        case Block_Shape::None:
        case Block_Shape::Count:
        default:
            return 0;
    }
}

// Coordinates of the four arms in the mounting plane. These offsets must match mesh_misc.comp.
uint8_t wire_shape_meta(uint8_t mount, const glm::ivec3& pos,
                        const std::function<Block_Types(glm::ivec3)>& type,
                        const std::function<uint8_t(glm::ivec3)>& meta) {
    const uint8_t block_meta=mount;
    mount &= 7u;
    if (mount > 4u) mount = 0u;
    const glm::ivec3 floor_dirs[4]={{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
    const glm::ivec3 x_wall[4]={{0,0,-1},{0,1,0},{0,0,1},{0,-1,0}};
    const glm::ivec3 z_wall[4]={{0,-1,0},{1,0,0},{0,1,0},{-1,0,0}};
    const auto* dirs=(mount==1u || mount==2u) ? x_wall : (mount==3u || mount==4u) ? z_wall : floor_dirs;
    uint8_t connected=0u;
    uint8_t rising=0u;
    const auto wire_connected=[&](glm::ivec3 n){
        return type(n)==Block_Types::Copper_Wire &&
            Copper_Wire_Topology::connected(pos,mount,n,meta(n),type);
    };
    for (int i=0;i<4;++i) {
        const glm::ivec3 step=dirs[i];
        const glm::ivec3 n=pos+step;
        const Block_Types t=type(n);
        const bool wire=wire_connected(n);
        const uint8_t wall_for_dir[4]={4u,1u,3u,2u};
        const bool direct=wire && ((meta(n)&7u)==mount ||
            (mount==0u && (meta(n)&7u)==wall_for_dir[i]));
        const bool up=mount==0u && wire_connected(n+glm::ivec3(0,1,0));
        const bool down=mount==0u && wire_connected(n+glm::ivec3(0,-1,0));
        const bool diode=t==Block_Types::Repeater||t==Block_Types::Repeater_On||t==Block_Types::Copper_Meter;
        bool component=t==Block_Types::Lever||t==Block_Types::Lever_On||
            t==Block_Types::Button||t==Block_Types::Button_Pressed||
            t==Block_Types::Signal_Clamp||t==Block_Types::Signal_Clamp_Off||diode||
            t==Block_Types::Copper_Cell||t==Block_Types::Detector_Rail||t==Block_Types::Detector_Rail_On||
            get_block_props(t).shape==Block_Shape::Button||get_block_props(t).shape==Block_Shape::PressurePlate;
        if(!mount){
            if(diode){
                const auto d=floor_dirs[meta(n)&3u];component=step==d||step==-d;
            }else if(t==Block_Types::Observer){
                const unsigned m=meta(n)&7u;component=m<4u&&step==floor_dirs[m];
            }else component=Copper_Wire_Topology::floor_source(t);
        }
        if (direct || up || down || component) connected|=static_cast<uint8_t>(1u<<i);
        if(up) rising|=static_cast<uint8_t>(1u<<i);
    }
    if (mount!=0u) {
        const glm::ivec3 away=mount==1u ? glm::ivec3(-1,0,0) :
                              mount==2u ? glm::ivec3(1,0,0) :
                              mount==3u ? glm::ivec3(0,0,-1) : glm::ivec3(0,0,1);
        const glm::ivec3 n=pos+away;
        const bool bridge=type(n)==Block_Types::Copper_Wire && (meta(n)&7u)==0u;
        return Copper_Wire_Shape::encode_wall(mount,connected,bridge);
    }
    return Copper_Wire_Shape::encode_floor(Copper_Wire_Topology::floor_arms(connected,block_meta),rising);
}
